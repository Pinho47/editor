// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "export/D3D11VideoProcessor.h"
#include "media/ColorMatrix.h"
extern "C" {
#include <libavutil/hwcontext.h>
#include <libavutil/frame.h>
}
#ifdef _WIN32
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
extern "C" {
#include <libavutil/hwcontext_d3d11va.h>
}
using Microsoft::WRL::ComPtr;
#endif

namespace editor::exporter {
struct D3D11VideoProcessor::Impl {
    AVBufferRef* device = nullptr;
    AVBufferRef* frames = nullptr;
    int width = 0, height = 0;
#ifdef _WIN32
    ComPtr<ID3D11VideoProcessorEnumerator> enumerator;
    ComPtr<ID3D11VideoProcessor> processor;
    int sourceWidth = 0, sourceHeight = 0;
    AVD3D11VADeviceContext* context() const {
        return static_cast<AVD3D11VADeviceContext*>(reinterpret_cast<AVHWDeviceContext*>(device->data)->hwctx);
    }
#endif
    ~Impl() { av_buffer_unref(&frames); av_buffer_unref(&device); }
};
D3D11VideoProcessor::D3D11VideoProcessor() : m(std::make_unique<Impl>()) {}
D3D11VideoProcessor::~D3D11VideoProcessor() = default;
AVBufferRef* D3D11VideoProcessor::device() const noexcept { return m->device; }
AVBufferRef* D3D11VideoProcessor::frames() const noexcept { return m->frames; }

core::Result<void> D3D11VideoProcessor::initialize(int width, int height) {
    m = std::make_unique<Impl>();
#ifdef _WIN32
    if (width <= 0 || height <= 0 || (width & 1) || (height & 1))
        return core::Result<void>::error("Dimensoes invalidas para processamento GPU");
    AVBufferRef* fallback = nullptr;
    for (int adapter = 0; adapter < 8; ++adapter) {
        const auto name = std::to_string(adapter);
        if (av_hwdevice_ctx_create(&m->device, AV_HWDEVICE_TYPE_D3D11VA, name.c_str(), nullptr, 0) < 0) break;
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> actual;
        DXGI_ADAPTER_DESC desc{};
        auto* context = m->context();
        const bool described = SUCCEEDED(context->device->QueryInterface(IID_PPV_ARGS(&dxgi)))
            && SUCCEEDED(dxgi->GetAdapter(&actual)) && SUCCEEDED(actual->GetDesc(&desc));
        const bool software = described && desc.VendorId == 0x1414;
        if (described && desc.VendorId == 0x10DE) break;
        if (!fallback && described && !software) fallback = av_buffer_ref(m->device);
        av_buffer_unref(&m->device);
    }
    if (m->device) {
        av_buffer_unref(&fallback);
    } else {
        m->device = fallback;
    }
    if (!m->device) return core::Result<void>::error("Dispositivo Direct3D 11 indisponivel");
    m->frames = av_hwframe_ctx_alloc(m->device);
    if (!m->frames) return core::Result<void>::error("Falha ao alocar pool de GPU");
    auto* frames = reinterpret_cast<AVHWFramesContext*>(m->frames->data);
    frames->format = AV_PIX_FMT_D3D11;
    frames->sw_format = AV_PIX_FMT_NV12;
    frames->width = width; frames->height = height;
    frames->initial_pool_size = 0;
    auto* d3d = static_cast<AVD3D11VAFramesContext*>(frames->hwctx);
    d3d->BindFlags = D3D11_BIND_RENDER_TARGET;
    if (av_hwframe_ctx_init(m->frames) < 0) return core::Result<void>::error("Falha ao iniciar pool NV12 da GPU");
    m->width = width; m->height = height;
    return core::Result<void>::ok();
#else
    (void)width; (void)height;
    return core::Result<void>::error("Direct3D 11 exige Windows");
#endif
}

core::Result<void> D3D11VideoProcessor::process(const AVFrame* source, int x, int y, int width, int height, AVFrame* output) {
#ifdef _WIN32
    if (!m->frames || !source || source->format != AV_PIX_FMT_D3D11 || !source->hw_frames_ctx || !output
        || width <= 0 || height <= 0 || x < 0 || y < 0 || x + width > m->width || y + height > m->height)
        return core::Result<void>::error("Superficie invalida para processamento Direct3D 11");
    const auto* inputFrames = reinterpret_cast<AVHWFramesContext*>(source->hw_frames_ctx->data);
    if (inputFrames->device_ctx->hwctx != reinterpret_cast<AVHWDeviceContext*>(m->device->data)->hwctx
        || (inputFrames->sw_format != AV_PIX_FMT_NV12 && inputFrames->sw_format != AV_PIX_FMT_RGBA && inputFrames->sw_format != AV_PIX_FMT_BGRA))
        return core::Result<void>::error("Dispositivo ou formato de video incompativel");
    av_frame_unref(output);
    if (av_hwframe_get_buffer(m->frames, output, 0) < 0)
        return core::Result<void>::error("Falha ao obter superficie de saida");
    auto* hw = m->context();
    struct Lock {
        AVD3D11VADeviceContext* hw;
        explicit Lock(AVD3D11VADeviceContext* value) : hw(value) { hw->lock(hw->lock_ctx); }
        ~Lock() { hw->unlock(hw->lock_ctx); }
    } lock(hw);
    if (!m->processor || m->sourceWidth != source->width || m->sourceHeight != source->height) {
        m->processor.Reset(); m->enumerator.Reset();
        D3D11_VIDEO_PROCESSOR_CONTENT_DESC desc{};
        desc.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
        desc.InputWidth = source->width; desc.InputHeight = source->height;
        desc.OutputWidth = m->width; desc.OutputHeight = m->height;
        desc.Usage = D3D11_VIDEO_USAGE_OPTIMAL_QUALITY;
        if (FAILED(hw->video_device->CreateVideoProcessorEnumerator(&desc, &m->enumerator))
            || FAILED(hw->video_device->CreateVideoProcessor(m->enumerator.Get(), 0, &m->processor)))
            return core::Result<void>::error("Processador de video Direct3D 11 indisponivel");
        m->sourceWidth = source->width; m->sourceHeight = source->height;
    }
    ComPtr<ID3D11VideoProcessorInputView> inputView;
    ComPtr<ID3D11VideoProcessorOutputView> outputView;
    D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC inputDesc{};
    inputDesc.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
    inputDesc.Texture2D.ArraySlice = static_cast<UINT>(reinterpret_cast<intptr_t>(source->data[1]));
    D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC outputDesc{};
    outputDesc.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
    if (FAILED(hw->video_device->CreateVideoProcessorInputView(reinterpret_cast<ID3D11Texture2D*>(source->data[0]),
            m->enumerator.Get(), &inputDesc, &inputView))
        || FAILED(hw->video_device->CreateVideoProcessorOutputView(reinterpret_cast<ID3D11Texture2D*>(output->data[0]),
            m->enumerator.Get(), &outputDesc, &outputView)))
        return core::Result<void>::error("Falha ao criar views de processamento GPU");
    const RECT src{0, 0, source->width, source->height};
    const RECT dst{x, y, x + width, y + height};
    const RECT target{0, 0, m->width, m->height};
    D3D11_VIDEO_COLOR black{}; black.RGBA.A = 1;
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE color{};
    color.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
    color.YCbCr_Matrix = m->height >= 720 ? 1 : 0;
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE inputColor=color;
    inputColor.YCbCr_Matrix=media::usesBt709Matrix(source->colorspace, source->width, source->height) ? 1 : 0;
    inputColor.Nominal_Range=source->color_range==AVCOL_RANGE_JPEG ? D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255 : D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
    hw->video_context->VideoProcessorSetOutputBackgroundColor(m->processor.Get(), FALSE, &black);
    hw->video_context->VideoProcessorSetOutputTargetRect(m->processor.Get(), TRUE, &target);
    hw->video_context->VideoProcessorSetOutputColorSpace(m->processor.Get(), &color);
    hw->video_context->VideoProcessorSetStreamColorSpace(m->processor.Get(), 0, &inputColor);
    hw->video_context->VideoProcessorSetStreamAutoProcessingMode(m->processor.Get(), 0, FALSE);
    hw->video_context->VideoProcessorSetStreamFrameFormat(m->processor.Get(), 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
    hw->video_context->VideoProcessorSetStreamSourceRect(m->processor.Get(), 0, TRUE, &src);
    hw->video_context->VideoProcessorSetStreamDestRect(m->processor.Get(), 0, TRUE, &dst);
    D3D11_VIDEO_PROCESSOR_STREAM stream{};
    stream.Enable = TRUE; stream.pInputSurface = inputView.Get();
    if (FAILED(hw->video_context->VideoProcessorBlt(m->processor.Get(), outputView.Get(), 0, 1, &stream)))
        return core::Result<void>::error("Falha ao processar quadro na GPU");
    return core::Result<void>::ok();
#else
    (void)source; (void)x; (void)y; (void)width; (void)height; (void)output;
    return core::Result<void>::error("Direct3D 11 exige Windows");
#endif
}
}
