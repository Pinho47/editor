// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "GpuPreviewRenderer.h"
#include "D3D11DeviceLock.h"
#include "media/ColorMatrix.h"
#include "media/FrameGeometry.h"
#include "TimelineCompositor.h"
#include <QPainter>
#include <QFontMetricsF>
#include <QTransform>
#include <QCryptographicHash>
#include <algorithm>
#include <map>
#include <set>
#include <cstring>
#include <cmath>
#include <array>
#ifdef _WIN32
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d11va.h>
}
using Microsoft::WRL::ComPtr;
#endif
namespace editor::app {
#ifdef _WIN32
namespace {
const char shader[] = R"HLSL(
cbuffer Params : register(b0) { float4 colorSettings; float4 visual; float4 bounds; };
Texture2D image : register(t0); SamplerState imageSampler : register(s0);
struct V { float2 position : POSITION; float2 uv : TEXCOORD0; };
struct P { float4 position : SV_Position; float2 uv : TEXCOORD0; };
P vs(V v) { P p; p.position=float4(v.position,0,1); p.uv=v.uv; return p; }
float lanczos3(float x) {
    x=abs(x);
    if(x<1e-5) return 1;
    if(x>=3) return 0;
    float px=3.14159265*x;
    return 3*sin(px)*sin(px/3)/(px*px);
}
// Ampliação: Lanczos-3 (6x6 taps), restrito à área de recorte da camada.
// Redução: amostrador anisotrópico com mipmaps.
float4 sampleImage(float2 uv) {
    float w,h; image.GetDimensions(w,h);
    float2 size=float2(w,h);
    float2 gx=ddx(uv), gy=ddy(uv);
    float2 footprint=max(abs(gx*size),abs(gy*size));
    if(visual.w<.5 || max(footprint.x,footprint.y)>.999) return image.SampleGrad(imageSampler,uv,gx,gy);
    float2 position=uv*size-.5;
    float2 origin=floor(position);
    float2 f=position-origin;
    int2 lo=int2(floor(bounds.xy*size+.001));
    int2 hi=max(lo,int2(ceil(bounds.zw*size-.001))-1);
    float wx[6], wy[6];
    [unroll] for(int k=0;k<6;++k) { wx[k]=lanczos3(k-2-f.x); wy[k]=lanczos3(k-2-f.y); }
    float4 sum=0; float total=0;
    [unroll] for(int j=0;j<6;++j) {
        [unroll] for(int i=0;i<6;++i) {
            int2 texel=clamp(int2(origin)+int2(i-2,j-2),lo,hi);
            float weight=wx[i]*wy[j];
            sum+=image.Load(int3(texel,0))*weight; total+=weight;
        }
    }
    float4 c=sum/total;
    c.a=saturate(c.a);
    c.rgb=clamp(c.rgb,0,c.a);
    return c;
}
float4 ps(P p) : SV_Target {
    float4 c=sampleImage(p.uv);
    float3 rgb=c.a>1e-5 ? saturate(c.rgb/c.a) : float3(0,0,0);
    rgb*=exp2(colorSettings.x);
    float temperature=visual.z*.18;
    rgb.r+=temperature; rgb.b-=temperature;
    rgb=(rgb-.5)*colorSettings.y+.5;
    float luma=dot(rgb,float3(.2126,.7152,.0722));
    rgb=luma+(rgb-luma)*colorSettings.z;
    if(colorSettings.w>.5 && colorSettings.w<1.5) rgb=luma.xxx;
    else if(colorSettings.w>1.5 && colorSettings.w<2.5)
        rgb=float3(dot(rgb,float3(.393,.769,.189)),dot(rgb,float3(.349,.686,.168)),dot(rgb,float3(.272,.534,.131)));
    else if(colorSettings.w>2.5) rgb=1-rgb;
    float2 edge=p.uv*2-1;
    float amount=saturate((dot(edge,edge)-.2)/1.8);
    rgb*=1-visual.x*amount*amount*(3-2*amount);
    rgb=saturate(rgb);
    float alpha=c.a*visual.y;
    return float4(rgb*alpha,alpha);
}
)HLSL";
struct ContextState {
    ID3D11DeviceContext* c;
    ComPtr<ID3D11RenderTargetView> targets[8]; ComPtr<ID3D11DepthStencilView> depth;
    ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout; ComPtr<ID3D11Buffer> vertex, vsConstant, psConstant;
    ComPtr<ID3D11ShaderResourceView> resource; ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11BlendState> blend; ComPtr<ID3D11DepthStencilState> depthState;
    ComPtr<ID3D11RasterizerState> raster;
    UINT stride{}, offset{}, mask{}, stencil{}, viewportCount{16}; FLOAT factors[4]{};
    D3D11_VIEWPORT viewports[16]{}; D3D11_PRIMITIVE_TOPOLOGY topology{};
    explicit ContextState(ID3D11DeviceContext* context) : c(context) {
        ID3D11RenderTargetView* raw[8]{}; c->OMGetRenderTargets(8,raw,&depth);
        for(int i=0;i<8;++i) targets[i].Attach(raw[i]);
        c->VSGetShader(&vs,nullptr,nullptr); c->PSGetShader(&ps,nullptr,nullptr);
        c->IAGetInputLayout(&layout); c->IAGetVertexBuffers(0,1,&vertex,&stride,&offset); c->IAGetPrimitiveTopology(&topology);
        c->VSGetConstantBuffers(0,1,&vsConstant); c->PSGetConstantBuffers(0,1,&psConstant);
        c->PSGetShaderResources(0,1,&resource); c->PSGetSamplers(0,1,&sampler);
        c->OMGetBlendState(&blend,factors,&mask); c->OMGetDepthStencilState(&depthState,&stencil);
        c->RSGetState(&raster); c->RSGetViewports(&viewportCount,viewports);
    }
    ~ContextState() {
        ID3D11RenderTargetView* raw[8]{}; for(int i=0;i<8;++i) raw[i]=targets[i].Get();
        c->OMSetRenderTargets(8,raw,depth.Get()); c->VSSetShader(vs.Get(),nullptr,0); c->PSSetShader(ps.Get(),nullptr,0);
        c->IASetInputLayout(layout.Get()); ID3D11Buffer* v=vertex.Get(); c->IASetVertexBuffers(0,1,&v,&stride,&offset);
        c->IASetPrimitiveTopology(topology); v=vsConstant.Get(); c->VSSetConstantBuffers(0,1,&v);
        v=psConstant.Get(); c->PSSetConstantBuffers(0,1,&v);
        ID3D11ShaderResourceView* r=resource.Get(); c->PSSetShaderResources(0,1,&r);
        ID3D11SamplerState* s=sampler.Get(); c->PSSetSamplers(0,1,&s);
        c->OMSetBlendState(blend.Get(),factors,mask); c->OMSetDepthStencilState(depthState.Get(),stencil);
        c->RSSetState(raster.Get()); c->RSSetViewports(viewportCount,viewports);
    }
};
}
struct GpuPreviewRenderer::Impl {
    ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps; ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> vertices, constants; ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11BlendState> blend; ComPtr<ID3D11RasterizerState> raster; ComPtr<ID3D11DepthStencilState> depth;
    struct Surface { ComPtr<ID3D11Texture2D> texture; ComPtr<ID3D11ShaderResourceView> srv; ComPtr<ID3D11RenderTargetView> rtv; QSize size; bool mipmapped{false}; };
    struct Source {
        Surface surface;
        qint64 key{};
        QImage glyph;
        QString glyphKey;
        ComPtr<ID3D11VideoProcessorOutputView> outputView;
        ID3D11VideoProcessorEnumerator* outputViewEnumerator{nullptr};
    };
    struct ProcessorEntry {
        QSize inputSize, outputSize;
        ComPtr<ID3D11VideoProcessorEnumerator> enumerator;
        ComPtr<ID3D11VideoProcessor> processor;
        uint64_t lastUsed{0};
    };
    std::array<Surface,3> outputs; int outputIndex{-1};
    QSize lastOutputSize;
    std::map<std::string,Source> sources;
    ComPtr<ID3D11VideoDevice> videoDevice; ComPtr<ID3D11VideoContext> videoContext;
    std::vector<ProcessorEntry> processors;
    uint64_t processorClock{0};
    bool ready{false};
    bool outputMipmaps{false};
    explicit Impl(void* native) : device(static_cast<ID3D11Device*>(native)) { device->GetImmediateContext(&context); }
    bool surface(Surface& target,QSize size, bool* recreated = nullptr, bool wantMips = false) {
        if(target.texture && target.size==size && target.mipmapped==wantMips) {
            if (recreated) *recreated = false;
            return true;
        }
        target={};
        if (recreated) *recreated = true;
        D3D11_TEXTURE2D_DESC desc{}; desc.Width=size.width(); desc.Height=size.height();
        desc.ArraySize=1; desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM; desc.SampleDesc.Count=1;
        desc.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
        if (wantMips && size.width() >= 4 && size.height() >= 4) {
            desc.MipLevels = 0;
            desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
            if (SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &target.texture))
                && SUCCEEDED(device->CreateShaderResourceView(target.texture.Get(), nullptr, &target.srv))
                && SUCCEEDED(device->CreateRenderTargetView(target.texture.Get(), nullptr, &target.rtv))) {
                target.size = size;
                target.mipmapped = true;
                return true;
            }
            target = {};
        }
        desc.MipLevels = 1;
        desc.MiscFlags = 0;
        if(FAILED(device->CreateTexture2D(&desc,nullptr,&target.texture))
            || FAILED(device->CreateShaderResourceView(target.texture.Get(),nullptr,&target.srv))
            || FAILED(device->CreateRenderTargetView(target.texture.Get(),nullptr,&target.rtv))) return false;
        target.size=size; target.mipmapped=false; return true;
    }
    bool initialize() {
        if(ready) return true;
        ComPtr<ID3DBlob> vertexCode,pixelCode,error;
        if(FAILED(D3DCompile(shader,sizeof(shader),nullptr,nullptr,nullptr,"vs","vs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&vertexCode,&error))
            || FAILED(D3DCompile(shader,sizeof(shader),nullptr,nullptr,nullptr,"ps","ps_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&pixelCode,&error))) return false;
        if(FAILED(device->CreateVertexShader(vertexCode->GetBufferPointer(),vertexCode->GetBufferSize(),nullptr,&vs))
            || FAILED(device->CreatePixelShader(pixelCode->GetBufferPointer(),pixelCode->GetBufferSize(),nullptr,&ps))) return false;
        const D3D11_INPUT_ELEMENT_DESC elements[]={{"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,8,D3D11_INPUT_PER_VERTEX_DATA,0}};
        if(FAILED(device->CreateInputLayout(elements,2,vertexCode->GetBufferPointer(),vertexCode->GetBufferSize(),&layout))) return false;
        D3D11_BUFFER_DESC buffer{}; buffer.ByteWidth=sizeof(float)*4*4; buffer.Usage=D3D11_USAGE_DYNAMIC;
        buffer.BindFlags=D3D11_BIND_VERTEX_BUFFER; buffer.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        if(FAILED(device->CreateBuffer(&buffer,nullptr,&vertices))) return false;
        buffer.ByteWidth=48; buffer.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        if(FAILED(device->CreateBuffer(&buffer,nullptr,&constants))) return false;
        D3D11_SAMPLER_DESC sampling{}; sampling.Filter=D3D11_FILTER_ANISOTROPIC;
        sampling.MaxAnisotropy=8;
        sampling.AddressU=sampling.AddressV=sampling.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        sampling.MaxLOD=D3D11_FLOAT32_MAX;
        if(FAILED(device->CreateSamplerState(&sampling,&sampler))) {
            sampling.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            sampling.MaxAnisotropy=1;
            if(FAILED(device->CreateSamplerState(&sampling,&sampler))) return false;
        }
        D3D11_BLEND_DESC blending{}; auto& b=blending.RenderTarget[0]; b.BlendEnable=TRUE;
        b.SrcBlend=D3D11_BLEND_ONE; b.DestBlend=D3D11_BLEND_INV_SRC_ALPHA; b.BlendOp=D3D11_BLEND_OP_ADD;
        b.SrcBlendAlpha=D3D11_BLEND_ONE; b.DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA; b.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        b.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
        if(FAILED(device->CreateBlendState(&blending,&blend))) return false;
        D3D11_RASTERIZER_DESC rasterization{}; rasterization.FillMode=D3D11_FILL_SOLID; rasterization.CullMode=D3D11_CULL_NONE;
        rasterization.DepthClipEnable=TRUE;
        if(FAILED(device->CreateRasterizerState(&rasterization,&raster))) return false;
        D3D11_DEPTH_STENCIL_DESC depthDesc{};
        if(FAILED(device->CreateDepthStencilState(&depthDesc,&depth))) return false;
        device.As(&videoDevice); context.As(&videoContext); ready=true; return true;
    }
    ProcessorEntry* ensureProcessor(QSize nativeSize, QSize outputSize) {
        const uint64_t stamp = ++processorClock;
        for (auto& entry : processors) {
            if (entry.inputSize == nativeSize && entry.outputSize == outputSize && entry.processor && entry.enumerator) {
                entry.lastUsed = stamp;
                return &entry;
            }
        }
        ProcessorEntry created;
        created.inputSize = nativeSize;
        created.outputSize = outputSize;
        created.lastUsed = stamp;
        D3D11_VIDEO_PROCESSOR_CONTENT_DESC desc{};
        desc.InputFrameFormat=D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
        desc.InputWidth=nativeSize.width(); desc.InputHeight=nativeSize.height();
        desc.OutputWidth=outputSize.width(); desc.OutputHeight=outputSize.height();
        desc.Usage=D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
        if(FAILED(videoDevice->CreateVideoProcessorEnumerator(&desc,&created.enumerator))
            || FAILED(videoDevice->CreateVideoProcessor(created.enumerator.Get(),0,&created.processor))) return nullptr;
        if (processors.size() >= 4) {
            auto oldest = std::min_element(processors.begin(), processors.end(),
                [](const ProcessorEntry& a, const ProcessorEntry& b) { return a.lastUsed < b.lastUsed; });
            *oldest = std::move(created);
            return &(*oldest);
        }
        processors.push_back(std::move(created));
        return &processors.back();
    }
    bool nativeSource(Source& source,const NativePreviewFrame& native,QSize size) {
        auto* frame=native.frame.get();
        bool surfaceRecreated = false;
        if(!frame || frame->format!=AV_PIX_FMT_D3D11 || !videoDevice || !videoContext || !surface(source.surface,size,&surfaceRecreated)) return false;
        if (surfaceRecreated) {
            source.key = 0;
            source.outputView.Reset();
            source.outputViewEnumerator = nullptr;
        }
        auto* texture=reinterpret_cast<ID3D11Texture2D*>(frame->data[0]);
        ComPtr<ID3D11Device> sourceDevice; texture->GetDevice(&sourceDevice);
        if(sourceDevice.Get()!=device.Get() || frame->color_trc==AVCOL_TRC_SMPTE2084 || frame->color_trc==AVCOL_TRC_ARIB_STD_B67) return false;
        const quint64 textureId=static_cast<quint64>(reinterpret_cast<quintptr>(texture));
        const quint64 sliceId=static_cast<quint64>(reinterpret_cast<quintptr>(frame->data[1]));
        quint64 mixed=textureId*0x9E3779B97F4A7C15ull;
        mixed^=sliceId+0x632BE59BD9B4E019ull+(mixed<<6)+(mixed>>2);
        mixed^=static_cast<quint64>(frame->pts)+0x94D049BB133111EBull+(mixed<<6)+(mixed>>2);
        const qint64 key=static_cast<qint64>(mixed|1ull);
        if(source.key==key) return true;
        const QSize nativeSize(frame->width,frame->height);
        const D3D11DeviceLock deviceLock(frame);
        auto* proc = ensureProcessor(nativeSize, size);
        if (!proc) return false;
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC input{}; input.ViewDimension=D3D11_VPIV_DIMENSION_TEXTURE2D;
        input.Texture2D.ArraySlice=static_cast<UINT>(reinterpret_cast<uintptr_t>(frame->data[1]));
        ComPtr<ID3D11VideoProcessorInputView> inputView;
        if(FAILED(videoDevice->CreateVideoProcessorInputView(texture,proc->enumerator.Get(),&input,&inputView))) return false;
        if (!source.outputView || source.outputViewEnumerator != proc->enumerator.Get()) {
            source.outputView.Reset();
            source.outputViewEnumerator = nullptr;
            D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC output{}; output.ViewDimension=D3D11_VPOV_DIMENSION_TEXTURE2D;
            if (FAILED(videoDevice->CreateVideoProcessorOutputView(source.surface.texture.Get(),proc->enumerator.Get(),&output,&source.outputView))) return false;
            source.outputViewEnumerator = proc->enumerator.Get();
        }
        RECT src{0,0,frame->width,frame->height}, dst{0,0,size.width(),size.height()};
        const int rotation = media::frameRotation(frame);
        const D3D11_VIDEO_PROCESSOR_ROTATION rotationMode =
            rotation == 90 ? D3D11_VIDEO_PROCESSOR_ROTATION_90
            : rotation == 180 ? D3D11_VIDEO_PROCESSOR_ROTATION_180
            : rotation == 270 ? D3D11_VIDEO_PROCESSOR_ROTATION_270
            : D3D11_VIDEO_PROCESSOR_ROTATION_IDENTITY;
        videoContext->VideoProcessorSetStreamRotation(proc->processor.Get(), 0, rotation != 0, rotationMode);
        D3D11_VIDEO_PROCESSOR_COLOR_SPACE inputColor{},outputColor{};
        inputColor.YCbCr_Matrix=media::usesBt709Matrix(frame->colorspace, frame->width, frame->height) ? 1 : 0;
        inputColor.Nominal_Range=frame->color_range==AVCOL_RANGE_JPEG ? D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255 : D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
        outputColor.RGB_Range=0; outputColor.Nominal_Range=D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255;
        videoContext->VideoProcessorSetStreamColorSpace(proc->processor.Get(),0,&inputColor);
        videoContext->VideoProcessorSetOutputColorSpace(proc->processor.Get(),&outputColor);
        videoContext->VideoProcessorSetStreamAutoProcessingMode(proc->processor.Get(),0,FALSE);
        videoContext->VideoProcessorSetStreamSourceRect(proc->processor.Get(),0,TRUE,&src);
        videoContext->VideoProcessorSetStreamDestRect(proc->processor.Get(),0,TRUE,&dst);
        videoContext->VideoProcessorSetOutputTargetRect(proc->processor.Get(),TRUE,&dst);
        D3D11_VIDEO_PROCESSOR_STREAM stream{}; stream.Enable=TRUE; stream.pInputSurface=inputView.Get();
        if(FAILED(videoContext->VideoProcessorBlt(proc->processor.Get(),source.outputView.Get(),0,1,&stream))) {
            source.outputView.Reset();
            source.outputViewEnumerator = nullptr;
            source.key = 0;
            return false;
        }
        source.key=key; return true;
    }
    bool draw(const PreviewLayer& layer,const PreviewScene& scene) {
        auto& source=sources[layer.clip.id];
        const auto& clip=layer.clip;
        QSize imageSize=TimelineCompositor::fitInside(layer.mediaSize.width(),layer.mediaSize.height(),scene.size.width(),scene.size.height());
        QRectF picture((scene.size.width()-imageSize.width())*.5,(scene.size.height()-imageSize.height())*.5,imageSize.width(),imageSize.height());
        QTransform transform; float opacity=clip.opacityAt(scene.time);
        float settings[12]={static_cast<float>(clip.colorExposure),static_cast<float>(1+clip.colorContrast),
            static_cast<float>(1+clip.colorSaturation),static_cast<float>(clip.effectPreset),static_cast<float>(clip.vignette),opacity,static_cast<float>(clip.colorTemperature),
            clip.isText ? 0.f : 1.f,0,0,1,1};
        QRectF uv(clip.cropLeft,clip.cropTop,1-clip.cropLeft-clip.cropRight,1-clip.cropTop-clip.cropBottom);
        if(clip.isText) {
            const auto state=TimelineCompositor::textDrawState(clip,(scene.time-clip.timelineStart).toSeconds(),scene.size.width(),scene.size.height());
            const double wantedScale=std::clamp(state.scale*clip.scale,1.0,4.0);
            double rasterScale=std::pow(2.0,std::ceil(std::log2(wantedScale)*4.0-1e-9)/4.0);
            const QFont font(QString::fromStdString(clip.textFontFamily),std::max(8,static_cast<int>(clip.textFontSize*scene.size.height()/720)),QFont::Bold);
            const QString text=QString::fromStdString(clip.textContent);
            const auto bounds=QFontMetricsF(font).boundingRect(QRectF(QPointF(),scene.size),Qt::AlignCenter,text);
            const QSize baseSize(std::max(1,static_cast<int>(std::ceil(bounds.width()))),std::max(1,static_cast<int>(std::ceil(bounds.height()))));
            constexpr double kMaxTextureSide=8192.0;
            rasterScale=std::min({rasterScale,kMaxTextureSide/std::max(1.0,bounds.width()),kMaxTextureSide/std::max(1.0,bounds.height())});
            const QSize rasterSize(std::max(1,static_cast<int>(std::ceil(bounds.width()*rasterScale))),std::max(1,static_cast<int>(std::ceil(bounds.height()*rasterScale))));
            const QString key=font.toString()+QString::fromStdString(clip.textColor)+QString::number(rasterSize.width())+QStringLiteral("x")+QString::number(rasterSize.height())+text;
            if(source.glyphKey!=key || source.glyph.isNull()) {
                source.glyph=QImage(rasterSize,QImage::Format_RGBA8888_Premultiplied);
                source.glyph.fill(Qt::transparent);
                QPainter painter(&source.glyph);
                painter.setRenderHint(QPainter::Antialiasing, true);
                painter.setRenderHint(QPainter::TextAntialiasing, true);
                painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
                painter.scale(static_cast<qreal>(rasterSize.width())/baseSize.width(),
                              static_cast<qreal>(rasterSize.height())/baseSize.height());
                painter.setFont(font);
                painter.setPen(QColor(QString::fromStdString(clip.textColor)));
                painter.drawText(QRect(QPoint(0,0),baseSize),Qt::AlignCenter,text);
                painter.end();
                source.glyphKey=key;
            }
            imageSize=baseSize; picture=QRectF((scene.size.width()-imageSize.width())*.5,(scene.size.height()-imageSize.height())*.5,imageSize.width(),imageSize.height());
            transform.translate(scene.size.width()*.5+state.dx+clip.positionX*scene.size.width()/std::max(1,scene.referenceSize.width()),
                scene.size.height()*.5+state.dy+clip.positionY*scene.size.height()/std::max(1,scene.referenceSize.height()));
            transform.scale(state.scale*clip.scale,state.scale*clip.scale); transform.translate(-scene.size.width()*.5,-scene.size.height()*.5);
            settings[0]=settings[3]=settings[4]=settings[6]=0; settings[1]=settings[2]=1; settings[5]=opacity*state.alpha; uv=QRectF(0,0,1,1);
        } else {
            transform.translate(scene.size.width()*.5+clip.positionX*scene.size.width()/std::max(1,scene.referenceSize.width()),
                scene.size.height()*.5+clip.positionY*scene.size.height()/std::max(1,scene.referenceSize.height()));
            transform.rotate(clip.rotationDegrees); const double scale=clip.scaleAt(scene.time);
            transform.scale(scale*(clip.flipHorizontal?-1:1),scale*(clip.flipVertical?-1:1)); transform.translate(-scene.size.width()*.5,-scene.size.height()*.5);
        }
        if(layer.native.frame && !clip.isText) {
            QSize processedSize=imageSize;
            const auto* nativeFrame=layer.native.frame.get();
            if(nativeFrame && imageSize.width()>0 && imageSize.height()>0) {
                const bool swapped=media::swapsAxes(media::frameRotation(nativeFrame));
                const double nativeWidth=swapped ? nativeFrame->height : nativeFrame->width;
                const double nativeHeight=swapped ? nativeFrame->width : nativeFrame->height;
                const double nativeLimit=std::min(nativeWidth/imageSize.width(),nativeHeight/imageSize.height());
                // O processador de vídeo D3D11 só converte cor e reduz; nunca amplia, porque o
                // escalonador do driver é praticamente bilinear. A ampliação acima da resolução
                // nativa fica com o Lanczos do shader, preservando o detalhe da fonte.
                const double zoom=std::max(1.0,clip.maxScale());
                const double textureLimit=std::min(8192.0/imageSize.width(),8192.0/imageSize.height());
                const double factor=std::min({zoom,std::max(1.0,textureLimit),nativeLimit});
                processedSize=QSize(std::max(2,static_cast<int>(std::lround(imageSize.width()*factor))),
                                    std::max(2,static_cast<int>(std::lround(imageSize.height()*factor))));
            }
            if(!nativeSource(source,layer.native,processedSize)) return false;
        }
        else {
            const QImage& image=clip.isText ? source.glyph : layer.image;
            if(image.isNull()) return true;
            bool recreated = false;
            if(!surface(source.surface,image.size(),&recreated,true)) return false;
            if (recreated) {
                source.key = 0;
                source.outputView.Reset();
                source.outputViewEnumerator = nullptr;
            }
            if(source.key!=image.cacheKey()) {
                const auto rgba = image.format() == QImage::Format_RGBA8888_Premultiplied
                    ? image
                    : image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
                context->UpdateSubresource(source.surface.texture.Get(),0,nullptr,rgba.constBits(),rgba.bytesPerLine(),0);
                if (source.surface.mipmapped) {
                    context->GenerateMips(source.surface.srv.Get());
                }
                source.key=image.cacheKey();
            }
        }
        settings[8]=static_cast<float>(uv.left()); settings[9]=static_cast<float>(uv.top());
        settings[10]=static_cast<float>(uv.right()); settings[11]=static_cast<float>(uv.bottom());
        const QRectF cropped(picture.x()+picture.width()*uv.x(),picture.y()+picture.height()*uv.y(),picture.width()*uv.width(),picture.height()*uv.height());
        const QPointF corners[]={cropped.topLeft(),cropped.bottomLeft(),cropped.topRight(),cropped.bottomRight()};
        const QPointF uvs[]={uv.topLeft(),uv.bottomLeft(),uv.topRight(),uv.bottomRight()};
        float data[16];
        for(int i=0;i<4;++i) { const auto p=transform.map(corners[i]); data[i*4]=p.x()/scene.size.width()*2-1; data[i*4+1]=1-p.y()/scene.size.height()*2; data[i*4+2]=uvs[i].x(); data[i*4+3]=uvs[i].y(); }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(FAILED(context->Map(vertices.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped))) return false;
        memcpy(mapped.pData,data,sizeof(data)); context->Unmap(vertices.Get(),0);
        if(FAILED(context->Map(constants.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped))) return false;
        memcpy(mapped.pData,settings,sizeof(settings)); context->Unmap(constants.Get(),0);
        ID3D11ShaderResourceView* resource=source.surface.srv.Get(); context->PSSetShaderResources(0,1,&resource);
        context->Draw(4,0); return true;
    }
};
#else
struct GpuPreviewRenderer::Impl { explicit Impl(void*) {} };
#endif
GpuPreviewRenderer::GpuPreviewRenderer(void* device) : m(std::make_unique<Impl>(device)) {}
GpuPreviewRenderer::~GpuPreviewRenderer()=default;
core::Result<void*> GpuPreviewRenderer::render(const PreviewScene& scene) {
#ifdef _WIN32
    if(!scene.size.isValid() || !m->initialize()) return core::Result<void*>::error("Prévia D3D11 indisponível");
    ContextState saved(m->context.Get());
    if (m->lastOutputSize.isValid() && m->lastOutputSize != scene.size) {
        for (auto& out : m->outputs) out = {};
        m->sources.clear();
        m->processors.clear();
        m->outputIndex = -1;
    }
    m->lastOutputSize = scene.size;
    m->outputIndex=(m->outputIndex+1)%m->outputs.size(); auto& output=m->outputs[m->outputIndex];
    if(!m->surface(output,scene.size,nullptr,m->outputMipmaps)) return core::Result<void*>::error("Memória de vídeo insuficiente para prévia");
    ID3D11RenderTargetView* target=output.rtv.Get(); m->context->OMSetRenderTargets(1,&target,nullptr);
    const float background[]={0,0,0,1}; m->context->ClearRenderTargetView(target,background);
    D3D11_VIEWPORT viewport{0,0,static_cast<float>(scene.size.width()),static_cast<float>(scene.size.height()),0,1}; m->context->RSSetViewports(1,&viewport);
    m->context->RSSetState(m->raster.Get()); m->context->OMSetBlendState(m->blend.Get(),nullptr,0xffffffff);
    m->context->OMSetDepthStencilState(m->depth.Get(),0); m->context->IASetInputLayout(m->layout.Get());
    m->context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    UINT stride=16,offset=0; ID3D11Buffer* vertex=m->vertices.Get(); m->context->IASetVertexBuffers(0,1,&vertex,&stride,&offset);
    m->context->VSSetShader(m->vs.Get(),nullptr,0); m->context->PSSetShader(m->ps.Get(),nullptr,0);
    ID3D11Buffer* constants=m->constants.Get(); m->context->PSSetConstantBuffers(0,1,&constants);
    ID3D11SamplerState* sampler=m->sampler.Get(); m->context->PSSetSamplers(0,1,&sampler);
    std::set<std::string> retained;
    for(bool text : {false,true}) for(const auto& layer : scene.layers) if(layer.clip.isText==text) {
        retained.insert(layer.clip.id);
        if(!m->draw(layer,scene)) return core::Result<void*>::error("Camada incompatível com prévia GPU");
    }
    for(auto it=m->sources.begin();it!=m->sources.end();) { if(!retained.contains(it->first)) it=m->sources.erase(it); else ++it; }
    if (scene.layers.empty()) {
        m->sources.clear();
        m->processors.clear();
    }
    ID3D11ShaderResourceView* empty=nullptr; m->context->PSSetShaderResources(0,1,&empty);
    if (output.mipmapped) {
        m->context->OMSetRenderTargets(0,nullptr,nullptr);
        m->context->GenerateMips(output.srv.Get());
    }
    return core::Result<void*>::ok(output.texture.Get());
#else
    (void)scene; return core::Result<void*>::error("Prévia GPU exige D3D11");
#endif
}
void GpuPreviewRenderer::setOutputMipmaps(bool enabled) { m->outputMipmaps = enabled; }
bool GpuPreviewRenderer::outputMipmaps() const { return m->outputMipmaps; }
QImage GpuPreviewRenderer::readback() const {
#ifdef _WIN32
    if(m->outputIndex<0) return {};
    const auto& output=m->outputs[m->outputIndex]; D3D11_TEXTURE2D_DESC desc{}; output.texture->GetDesc(&desc);
    desc.BindFlags=0; desc.Usage=D3D11_USAGE_STAGING; desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if(FAILED(m->device->CreateTexture2D(&desc,nullptr,&staging))) return {};
    m->context->CopyResource(staging.Get(),output.texture.Get()); D3D11_MAPPED_SUBRESOURCE mapped{};
    if(FAILED(m->context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped))) return {};
    QImage image(static_cast<const uchar*>(mapped.pData),desc.Width,desc.Height,mapped.RowPitch,QImage::Format_RGBA8888);
    QImage copy=image.copy(); m->context->Unmap(staging.Get(),0); return copy;
#else
    return {};
#endif
}
}
