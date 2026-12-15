// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "GpuExportRenderer.h"
#include "GpuPreviewRenderer.h"
#include "NativePreviewDecoder.h"
#include <map>
#include <set>
#ifdef _WIN32
#include <d3d11.h>
extern "C" {
#include <libavutil/hwcontext_d3d11va.h>
}
#endif
#include "TimelineCompositor.h"
#include "export/D3D11VideoProcessor.h"
#include "media/DecodeSession.h"
#include "media/FrameGeometry.h"
#include <cmath>
#include <QString>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

namespace editor::app {
struct GpuExportRenderer::Impl {
    std::unique_ptr<GpuPreviewRenderer> compositor;
    AVBufferRef* compositeFrames{};
    AVFrame* compositeInput{av_frame_alloc()};
    std::map<std::string,std::unique_ptr<NativePreviewDecoder>> layerDecoders;
    std::map<std::string,QImage> rawStillCache;
    std::map<std::string,QImage> stillCache;
    bool lastComposite{false};
    exporter::D3D11VideoProcessor processor;
    media::DecodeSession decoder;
    std::string assetId;
    AVFrame* current = av_frame_alloc();
    AVFrame* next = av_frame_alloc();
    AVFrame* output = av_frame_alloc();
    double currentSeconds = 0, nextSeconds = 0;
    bool haveCurrent = false, haveNext = false, ended = false;
    bool unsupported = false;
    int width = 0, height = 0;
    const std::atomic<bool>* cancel = nullptr;
    ~Impl() { av_frame_free(&current); av_frame_free(&next); av_frame_free(&output); av_frame_free(&compositeInput); av_buffer_unref(&compositeFrames); }

    core::Result<bool> read(AVFrame* frame, double& seconds) {
        core::RationalTime pts;
        auto result = decoder.readNextNativeFrame(frame, pts);
        seconds = pts.toSeconds();
        return result;
    }
    core::Result<bool> frameAt(double sourceSeconds) {
        const double target = sourceSeconds;
        const double newest = haveNext ? nextSeconds : currentSeconds;
        if (!haveCurrent || target < currentSeconds - .00001 || target > newest + .6) {
            auto sought = decoder.seek(core::RationalTime::fromSeconds(target, decoder.timeBase()));
            if (!sought) return core::Result<bool>::error(sought.error());
            haveCurrent = haveNext = ended = false;
            av_frame_unref(current); av_frame_unref(next);
            auto readResult = read(current, currentSeconds);
            if (!readResult || !readResult.value()) return readResult;
            haveCurrent = true;
        }
        for (int decoded = 0; decoded < 10000; ++decoded) {
            if (cancel && cancel->load()) return core::Result<bool>::error("Exportação cancelada pelo usuário.");
            if (!haveNext && !ended) {
                auto result = read(next, nextSeconds);
                if (!result) return result;
                haveNext = result.value(); ended = !haveNext;
            }
            if (!haveNext || nextSeconds > target) return core::Result<bool>::ok(true);
            av_frame_unref(current); av_frame_move_ref(current, next);
            currentSeconds = nextSeconds; haveNext = false;
        }
        return core::Result<bool>::error("Limite de busca de frames excedido");
    }
};
GpuExportRenderer::GpuExportRenderer() : m(std::make_unique<Impl>()) {}
GpuExportRenderer::~GpuExportRenderer() = default;
void GpuExportRenderer::setCancelFlag(const std::atomic<bool>* cancel) noexcept { m->cancel = cancel; }
core::Result<void> GpuExportRenderer::initialize(int width, int height) {
    const auto* cancel = m ? m->cancel : nullptr;
    m = std::make_unique<Impl>();
    m->cancel = cancel;
    if (!m->current || !m->next || !m->output) return core::Result<void>::error("Falha ao alocar frames GPU");
    auto result = m->processor.initialize(width, height);
    if (result) { m->width = width; m->height = height; }
    return result;
}
AVBufferRef* GpuExportRenderer::frames() const noexcept { return m->processor.frames(); }
const AVFrame* GpuExportRenderer::frame() const noexcept { return m->output; }

core::Result<bool> GpuExportRenderer::render(const timeline::Project& project, const core::RationalTime& time) {
    m->lastComposite=false;
    const auto layers = TimelineCompositor::collectVideoLayers(project, time);
    if (layers.size() != 1) return renderComposited(project,time);
    const auto& layer = layers.front();
    const auto* clip = layer.clip;
    const auto* asset = layer.asset;
    const auto zero = [](double value) { return std::abs(value) < 1e-9; };
    if (!clip || !asset || clip->isText || !asset->hasVideo || timeline::isStillImagePath(asset->filePath)
        || !zero(clip->opacityAt(time) - 1) || !zero(clip->scaleAt(time) - 1)
        || !zero(clip->rotationDegrees) || !zero(clip->positionX) || !zero(clip->positionY)
        || !zero(clip->cropLeft) || !zero(clip->cropTop) || !zero(clip->cropRight) || !zero(clip->cropBottom)
        || clip->flipHorizontal || clip->flipVertical || clip->effectPreset != 0 || !zero(clip->vignette)
        || !zero(clip->colorExposure) || !zero(clip->colorContrast) || !zero(clip->colorSaturation)
        || !zero(clip->colorTemperature) || !clip->transitionFromClipId.empty() || !clip->transitionToClipId.empty())
        return renderComposited(project,time);
    if (m->assetId == asset->id && m->unsupported) return renderComposited(project,time);
    if (asset->width > 0 && asset->height > 0) {
        const QSize assetFit = TimelineCompositor::fitInside(asset->width, asset->height, m->width, m->height);
        if (assetFit.width() > asset->width || assetFit.height() > asset->height) return renderComposited(project,time);
    }
    if (m->assetId != asset->id) {
        m->decoder.close(); m->assetId.clear();
        av_frame_unref(m->current); av_frame_unref(m->next);
        m->haveCurrent = m->haveNext = m->ended = false;
        m->unsupported = false;
        auto opened = m->decoder.open(std::filesystem::path(QString::fromStdString(asset->filePath).toStdU16String()), m->processor.device());
        m->assetId = asset->id;
        if (!opened) { m->unsupported = true; return renderComposited(project,time); }
    }
    const double sourceSeconds = TimelineCompositor::sourceTimeFor(*clip, time).toSeconds();
    auto selected = m->frameAt(sourceSeconds);
    if (!selected) return selected;
    if (!selected.value()) return core::Result<bool>::ok(false);
    const AVFrame* picture = m->current;
    if (m->haveNext && std::abs(m->nextSeconds - sourceSeconds)
        < std::abs(m->currentSeconds - sourceSeconds)) picture = m->next;
    if (picture->format != AV_PIX_FMT_D3D11 || !picture->hw_frames_ctx
        || (picture->flags & AV_FRAME_FLAG_INTERLACED) || picture->color_range == AVCOL_RANGE_JPEG
        || (picture->sample_aspect_ratio.num > 0 && picture->sample_aspect_ratio.den > 0
            && picture->sample_aspect_ratio.num != picture->sample_aspect_ratio.den)
        || media::frameRotation(picture) != 0) {
        m->unsupported = true; return renderComposited(project,time);
    }
    const auto* hwFrames = reinterpret_cast<AVHWFramesContext*>(picture->hw_frames_ctx->data);
    if (hwFrames->sw_format != AV_PIX_FMT_NV12) { m->unsupported = true; return renderComposited(project,time); }
    const QSize fit = TimelineCompositor::fitInside(picture->width, picture->height, m->width, m->height);
    // Ampliação (ex.: fonte 1080p exportada em 4K) não passa pelo escalonador do driver, que é
    // praticamente bilinear e deixa a imagem com cara de resolução menor. A composição usa Lanczos.
    if (fit.width() > picture->width || fit.height() > picture->height) return renderComposited(project,time);
    auto processed = m->processor.process(picture, (m->width - fit.width()) / 2, (m->height - fit.height()) / 2,
        fit.width(), fit.height(), m->output);
    if (!processed) return core::Result<bool>::error(processed.error());
    return core::Result<bool>::ok(true);
}

core::Result<bool> GpuExportRenderer::renderComposited(const timeline::Project& project,const core::RationalTime& time) {
#ifdef _WIN32
    if(!m->processor.device() || !m->compositeInput) return core::Result<bool>::ok(false);
    auto* hw=static_cast<AVD3D11VADeviceContext*>(reinterpret_cast<AVHWDeviceContext*>(m->processor.device()->data)->hwctx);
    if(!m->compositor) m->compositor=std::make_unique<GpuPreviewRenderer>(hw->device);
    PreviewScene scene; scene.size=QSize(m->width,m->height);
    const auto& sequence=project.activeSequence(); scene.referenceSize=QSize(sequence.width,sequence.height); scene.time=time;
    std::set<std::string> active;
    for(const auto& source:TimelineCompositor::collectVideoLayers(project,time)) {
        PreviewLayer layer; layer.clip=*source.clip;
        layer.mediaSize=source.asset?QSize(source.asset->width,source.asset->height):scene.size;
        active.insert(layer.clip.id);
        if(!layer.clip.isText && source.asset) {
            if(timeline::isStillImagePath(source.asset->filePath)) {
                const QSize stillSize=TimelineCompositor::stillTargetSize(
                    source.asset->width,source.asset->height,m->width,m->height,layer.clip.maxScale());
                const std::string cacheKey=source.asset->filePath+"|"+std::to_string(stillSize.width())+"x"+std::to_string(stillSize.height());
                auto found=m->stillCache.find(cacheKey);
                if(found==m->stillCache.end()) {
                    auto raw=m->rawStillCache.find(source.asset->filePath);
                    if(raw==m->rawStillCache.end()) {
                        if(m->rawStillCache.size()>=2) m->rawStillCache.clear();
                        raw=m->rawStillCache.emplace(source.asset->filePath,
                            TimelineCompositor::loadStillImage(source.asset->filePath,{})).first;
                    }
                    QImage scaled=raw->second;
                    if(!scaled.isNull() && stillSize.isValid() && scaled.size()!=stillSize) {
                        scaled=scaled.scaled(stillSize,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
                    }
                    if(m->stillCache.size()>=16) m->stillCache.clear();
                    found=m->stillCache.emplace(cacheKey,std::move(scaled)).first;
                }
                if(found->second.isNull()) return core::Result<bool>::ok(false);
                layer.image=found->second;
            } else {
                const std::string id=layer.clip.id+"|"+source.asset->filePath;
                auto& decoder=m->layerDecoders[id];
                if(!decoder) decoder=std::make_unique<NativePreviewDecoder>(QString::fromStdString(source.asset->filePath),m->processor.device());
                const auto frame=decoder->frameAt(TimelineCompositor::sourceTimeFor(layer.clip,time).toSeconds());
                if(!frame) return core::Result<bool>::error(frame.error());
                layer.native=frame.value();
                if(layer.native.frame->format!=AV_PIX_FMT_D3D11 || layer.native.frame->color_trc==AVCOL_TRC_SMPTE2084
                    || layer.native.frame->color_trc==AVCOL_TRC_ARIB_STD_B67 || layer.native.frame->flags&AV_FRAME_FLAG_INTERLACED) {
                    layer.image=nativePreviewImage(layer.native,TimelineCompositor::fitInside(source.asset->width,source.asset->height,m->width,m->height));
                    layer.native={};
                    if(layer.image.isNull()) return core::Result<bool>::ok(false);
                }
            }
        }
        scene.layers.push_back(std::move(layer));
    }
    for(auto it=m->layerDecoders.begin();it!=m->layerDecoders.end();) {
        const auto divider=it->first.find('|');
        if(!active.contains(it->first.substr(0,divider))) it=m->layerDecoders.erase(it); else ++it;
    }
    const auto rendered=m->compositor->render(scene);
    if(!rendered) return core::Result<bool>::error(rendered.error());
    if(!m->compositeFrames) {
        m->compositeFrames=av_hwframe_ctx_alloc(m->processor.device());
        if(!m->compositeFrames) return core::Result<bool>::error("Falha ao alocar contexto composto GPU");
        auto* frames=reinterpret_cast<AVHWFramesContext*>(m->compositeFrames->data);
        frames->format=AV_PIX_FMT_D3D11; frames->sw_format=AV_PIX_FMT_RGBA; frames->width=m->width; frames->height=m->height;
        auto* d3d=static_cast<AVD3D11VAFramesContext*>(frames->hwctx); d3d->BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
    }
    av_frame_unref(m->compositeInput);
    auto* texture=static_cast<ID3D11Texture2D*>(rendered.value()); texture->AddRef();
    auto* input=m->compositeInput;
    input->buf[0]=av_buffer_create(reinterpret_cast<uint8_t*>(texture),0,
        [](void*,uint8_t* pointer) { reinterpret_cast<ID3D11Texture2D*>(pointer)->Release(); },nullptr,0);
    if(!input->buf[0]) { texture->Release(); return core::Result<bool>::error("Falha ao reter superfície composta"); }
    input->format=AV_PIX_FMT_D3D11; input->width=m->width; input->height=m->height;
    input->data[0]=reinterpret_cast<uint8_t*>(texture); input->data[1]=nullptr;
    input->hw_frames_ctx=av_buffer_ref(m->compositeFrames); input->color_range=AVCOL_RANGE_JPEG; input->colorspace=AVCOL_SPC_RGB;
    const auto processed=m->processor.process(input,0,0,m->width,m->height,m->output);
    if(!processed) return core::Result<bool>::error(processed.error());
    m->lastComposite=true;
    return core::Result<bool>::ok(true);
#else
    (void)project; (void)time; return core::Result<bool>::ok(false);
#endif
}
QImage GpuExportRenderer::readbackRgba() const {
    if(m->lastComposite && m->compositor) return m->compositor->readback();
    return nativePreviewImage(retainNativePreviewFrame(m->output),QSize(m->width,m->height));
}
}
