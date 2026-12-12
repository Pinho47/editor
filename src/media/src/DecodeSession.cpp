// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "media/DecodeSession.h"
#include "media/ColorMatrix.h"
#include "media/FrameGeometry.h"
#include "media/HdrToneMap.h"
#include "media/LocalInput.h"
#include <algorithm>
#include <iostream>
#include <utility>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

namespace editor::media {

namespace {

constexpr double kScrubCacheIntervalSeconds = 0.25;

std::string avErrToStr(int err) {
    char buf[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(err, buf, sizeof(buf));
    return std::string(buf);
}

bool isHardwarePixelFormat(int pixelFormat) {
    return pixelFormat == AV_PIX_FMT_D3D11 ||
           pixelFormat == AV_PIX_FMT_DXVA2_VLD ||
           pixelFormat == AV_PIX_FMT_CUDA;
}

static enum AVPixelFormat get_hw_format(AVCodecContext* ctx, const enum AVPixelFormat* pix_fmts) {
    const int* pHwType = static_cast<int*>(ctx->opaque);
    if (!pHwType) return pix_fmts[0];

    AVHWDeviceType hwType = static_cast<AVHWDeviceType>(*pHwType);
    for (const enum AVPixelFormat* p = pix_fmts; *p != AV_PIX_FMT_NONE; p++) {
        if (hwType == AV_HWDEVICE_TYPE_D3D11VA && *p == AV_PIX_FMT_D3D11) return *p;
        if (hwType == AV_HWDEVICE_TYPE_DXVA2 && *p == AV_PIX_FMT_DXVA2_VLD) return *p;
        if (hwType == AV_HWDEVICE_TYPE_CUDA && *p == AV_PIX_FMT_CUDA) return *p;
    }
    return pix_fmts[0];
}

}

DecodeSession::DecodeSession() = default;

DecodeSession::~DecodeSession() {
    close();
}

DecodeSession::DecodeSession(DecodeSession&& other) noexcept {
    *this = std::move(other);
}

DecodeSession& DecodeSession::operator=(DecodeSession&& other) noexcept {
    if (this != &other) {
        close();
        m_fmtCtx = other.m_fmtCtx;
        m_codecCtx = other.m_codecCtx;
        m_avFrame = other.m_avFrame;
        m_rgbaFrame = other.m_rgbaFrame;
        m_swFrame = other.m_swFrame;
        m_pkt = other.m_pkt;
        m_swsCtx = other.m_swsCtx;
        m_hwDeviceCtx = other.m_hwDeviceCtx;
        m_videoStreamIndex = other.m_videoStreamIndex;
        m_lastSwsWidth = other.m_lastSwsWidth;
        m_lastSwsHeight = other.m_lastSwsHeight;
        m_lastSrcPixFmt = other.m_lastSrcPixFmt;
        m_lastColorspace=other.m_lastColorspace; m_lastColorRange=other.m_lastColorRange;
        m_hwType = other.m_hwType;
        m_hwTypeHeap = std::move(other.m_hwTypeHeap);
        m_hasHwAccel = other.m_hasHwAccel;
        m_allowHw = other.m_allowHw;
        m_timeBase = other.m_timeBase;
        m_duration = other.m_duration;
        m_currentPts = other.m_currentPts;
        m_startTicks = other.m_startTicks;
        m_packetPending = other.m_packetPending;
        other.m_packetPending = false;
        m_rotation = other.m_rotation;
        m_halfFrameSeconds = other.m_halfFrameSeconds;
        m_sampleAspect = other.m_sampleAspect;
        m_rotationBuffer = std::move(other.m_rotationBuffer);
        m_hdrSwsCtx = other.m_hdrSwsCtx;
        other.m_hdrSwsCtx = nullptr;
        m_hdrBuffer = std::move(other.m_hdrBuffer);

        other.m_fmtCtx = nullptr;
        other.m_codecCtx = nullptr;
        other.m_avFrame = nullptr;
        other.m_rgbaFrame = nullptr;
        other.m_swFrame = nullptr;
        other.m_pkt = nullptr;
        other.m_swsCtx = nullptr;
        other.m_hwDeviceCtx = nullptr;
        other.m_videoStreamIndex = -1;
        other.m_lastSrcPixFmt = -1;
        other.m_hwType = -1;
        other.m_hasHwAccel = false;
    }
    return *this;
}

void DecodeSession::close() {
    if (m_swsCtx) {
        sws_freeContext(m_swsCtx);
        m_swsCtx = nullptr;
    }
    if (m_hdrSwsCtx) {
        sws_freeContext(m_hdrSwsCtx);
        m_hdrSwsCtx = nullptr;
    }
    m_hdrBuffer.clear();
    if (m_swFrame) {
        av_frame_free(&m_swFrame);
    }
    if (m_rgbaFrame) {
        av_frame_free(&m_rgbaFrame);
    }
    if (m_avFrame) {
        av_frame_free(&m_avFrame);
    }
    if (m_pkt) {
        av_packet_free(&m_pkt);
    }
    if (m_codecCtx) {
        avcodec_free_context(&m_codecCtx);
    }
    if (m_hwDeviceCtx) {
        av_buffer_unref(&m_hwDeviceCtx);
    }
    if (m_fmtCtx) {
        avformat_close_input(&m_fmtCtx);
    }
    m_videoStreamIndex = -1;
    m_lastSwsWidth = 0;
    m_lastSwsHeight = 0;
    m_lastSrcPixFmt = -1;
    m_lastColorspace=m_lastColorRange=-1;
    m_hwType = -1;
    m_hwTypeHeap.reset();
    m_hasHwAccel = false;
    m_timeBase = core::Rational(1, 1000);
    m_duration = core::RationalTime();
    m_currentPts = core::RationalTime(0, core::Rational(1, 1000));
    m_startTicks = 0;
    m_packetPending = false;
    m_rotation = 0;
    m_sampleAspect = AVRational{0, 1};
}

bool DecodeSession::isOpen() const noexcept {
    return m_fmtCtx != nullptr && m_codecCtx != nullptr;
}

bool DecodeSession::isHardwareAccelerated() const noexcept {
    return m_hasHwAccel;
}

int DecodeSession::videoWidth() const noexcept {
    return m_codecCtx ? m_codecCtx->width : 0;
}

int DecodeSession::videoHeight() const noexcept {
    return m_codecCtx ? m_codecCtx->height : 0;
}

core::Rational DecodeSession::timeBase() const noexcept {
    return m_timeBase;
}

core::RationalTime DecodeSession::duration() const noexcept {
    return m_duration;
}

core::RationalTime DecodeSession::currentPts() const noexcept {
    return m_currentPts;
}

double DecodeSession::videoStartSeconds() const noexcept {
    if (!m_fmtCtx || m_videoStreamIndex < 0) return 0;
    const auto* stream = m_fmtCtx->streams[m_videoStreamIndex];
    return stream->start_time == AV_NOPTS_VALUE ? 0 : stream->start_time * av_q2d(stream->time_base);
}

core::Result<void> DecodeSession::open(const std::filesystem::path& filePath, AVBufferRef* sharedDevice, bool allowHardware) {
    close();
    m_allowHw = allowHardware;

    const auto encodedPath = filePath.u8string();
    const std::string pathStr(encodedPath.begin(),encodedPath.end());
    int ret = openLocalMediaInput(&m_fmtCtx, pathStr.c_str());
    if (ret < 0) {
        return core::Result<void>::error("Falha ao abrir arquivo: " + avErrToStr(ret));
    }

    ret = avformat_find_stream_info(m_fmtCtx, nullptr);
    if (ret < 0) {
        close();
        return core::Result<void>::error("Falha ao analisar streams: " + avErrToStr(ret));
    }

    const AVCodec* decoder = nullptr;
    ret = av_find_best_stream(m_fmtCtx, AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
    if (ret < 0 || !decoder) {
        close();
        return core::Result<void>::error("Nenhum stream de video encontrado no arquivo");
    }

    if (m_fmtCtx->streams[ret]->disposition & AV_DISPOSITION_ATTACHED_PIC) {
        int realVideo = -1;
        for (unsigned int i = 0; i < m_fmtCtx->nb_streams; ++i) {
            const AVStream* candidate = m_fmtCtx->streams[i];
            if (candidate->codecpar->codec_type == AVMEDIA_TYPE_VIDEO
                && !(candidate->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
                realVideo = static_cast<int>(i);
                break;
            }
        }
        if (realVideo < 0) {
            close();
            return core::Result<void>::error("Nenhum stream de video encontrado no arquivo");
        }
        ret = realVideo;
        decoder = avcodec_find_decoder(m_fmtCtx->streams[ret]->codecpar->codec_id);
        if (!decoder) {
            close();
            return core::Result<void>::error("Decodificador de video indisponivel");
        }
    }
    m_videoStreamIndex = ret;
    AVStream* stream = m_fmtCtx->streams[m_videoStreamIndex];
    m_startTicks = stream->start_time != AV_NOPTS_VALUE ? stream->start_time : 0;
    m_rotation = streamRotation(stream->codecpar);
    {
        const AVRational rate = stream->avg_frame_rate.num > 0 && stream->avg_frame_rate.den > 0
            ? stream->avg_frame_rate : stream->r_frame_rate;
        const double fps = rate.num > 0 && rate.den > 0 ? av_q2d(rate) : 60.0;
        m_halfFrameSeconds = std::clamp(0.5 / std::max(1.0, fps), 0.001, 0.05);
    }
    m_sampleAspect = stream->sample_aspect_ratio.num > 0 ? stream->sample_aspect_ratio
                                                          : stream->codecpar->sample_aspect_ratio;

    m_codecCtx = avcodec_alloc_context3(decoder);
    if (!m_codecCtx) {
        close();
        return core::Result<void>::error("Falha ao alocar contexto do codec");
    }

    ret = avcodec_parameters_to_context(m_codecCtx, stream->codecpar);
    m_codecCtx->pkt_timebase = stream->time_base;
    if (ret < 0) {
        close();
        return core::Result<void>::error("Falha ao copiar parametros para o codec: " + avErrToStr(ret));
    }

    m_hasHwAccel = false;
    const auto decoderSupports = [decoder](AVHWDeviceType type) {
        for (int i = 0;; ++i) {
            const AVCodecHWConfig* config = avcodec_get_hw_config(decoder, i);
            if (!config) return false;
            if (config->device_type == type && (config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX)) return true;
        }
    };
    const auto sourceFormat = static_cast<AVPixelFormat>(stream->codecpar->format);
    const bool hwFriendlyFormat = sourceFormat == AV_PIX_FMT_NONE || sourceFormat == AV_PIX_FMT_YUV420P
        || sourceFormat == AV_PIX_FMT_YUVJ420P || sourceFormat == AV_PIX_FMT_YUV420P10LE
        || sourceFormat == AV_PIX_FMT_NV12 || sourceFormat == AV_PIX_FMT_P010LE;
    if (sharedDevice && m_allowHw
        && !(hwFriendlyFormat && decoderSupports(reinterpret_cast<AVHWDeviceContext*>(sharedDevice->data)->type))) {
        sharedDevice = nullptr;
        m_allowHw = false;
    }
    if (m_allowHw && !hwFriendlyFormat) m_allowHw = false;
    if (sharedDevice && m_allowHw) {
        const auto* device = reinterpret_cast<AVHWDeviceContext*>(sharedDevice->data);
        m_hwDeviceCtx = av_buffer_ref(sharedDevice);
        if (!m_hwDeviceCtx) return core::Result<void>::error("Falha ao compartilhar dispositivo de video");
        m_hwType = static_cast<int>(device->type);
        m_hwTypeHeap = std::make_unique<int>(m_hwType);
        m_codecCtx->hw_device_ctx = av_buffer_ref(m_hwDeviceCtx);
        m_codecCtx->opaque = m_hwTypeHeap.get();
        m_codecCtx->get_format = get_hw_format;
    } else if (m_allowHw) {
        AVHWDeviceType hwTypes[] = {
            AV_HWDEVICE_TYPE_D3D11VA,
            AV_HWDEVICE_TYPE_DXVA2,
            AV_HWDEVICE_TYPE_CUDA
        };
        for (auto hwType : hwTypes) {
            if (!decoderSupports(hwType)) continue;
            if (av_hwdevice_ctx_create(&m_hwDeviceCtx, hwType, nullptr, nullptr, 0) >= 0) {
                m_hwType = static_cast<int>(hwType);
                m_hwTypeHeap = std::make_unique<int>(m_hwType);
                m_codecCtx->hw_device_ctx = av_buffer_ref(m_hwDeviceCtx);
                m_codecCtx->opaque = m_hwTypeHeap.get();
                m_codecCtx->get_format = get_hw_format;
                break;
            }
        }
    }

    m_codecCtx->thread_count = m_hwDeviceCtx ? 1 : 4;
    m_codecCtx->thread_type = m_hwDeviceCtx ? FF_THREAD_SLICE : (FF_THREAD_FRAME | FF_THREAD_SLICE);
    if (sharedDevice) m_codecCtx->extra_hw_frames = 4;

    ret = avcodec_open2(m_codecCtx, decoder, nullptr);
    if (ret < 0) {
        if (m_hwDeviceCtx && !sharedDevice) {
             
            close();
            m_allowHw = false;
            auto retry = open(filePath, nullptr, false);
            m_allowHw = true;
            return retry;
        }
        close();
        return core::Result<void>::error("Falha ao abrir decoder de video: " + avErrToStr(ret));
    }

    m_avFrame = av_frame_alloc();
    m_rgbaFrame = av_frame_alloc();
    m_pkt = av_packet_alloc();

    if (!m_avFrame || !m_rgbaFrame || !m_pkt) {
        close();
        return core::Result<void>::error("Falha ao alocar frames/pacotes FFmpeg");
    }

    if (stream->time_base.den != 0 && stream->time_base.num != 0) {
        m_timeBase = core::Rational(stream->time_base.num, stream->time_base.den);
    } else {
        m_timeBase = core::Rational(1, 1000);
    }

    if (stream->duration != AV_NOPTS_VALUE) {
        m_duration = core::RationalTime(stream->duration, m_timeBase);
    } else if (m_fmtCtx->duration != AV_NOPTS_VALUE) {
        m_duration = core::RationalTime::fromSeconds(static_cast<double>(m_fmtCtx->duration) / AV_TIME_BASE, m_timeBase);
    }

    m_currentPts = core::RationalTime(0, m_timeBase);
    return core::Result<void>::ok();
}

core::Result<void> DecodeSession::seek(const core::RationalTime& time) {
    if (!isOpen()) {
        return core::Result<void>::error("Sessao de decodificacao nao esta aberta");
    }

    int64_t targetPts = time.rescaledTo(m_timeBase).ticks() + m_startTicks;
    int ret = av_seek_frame(m_fmtCtx, m_videoStreamIndex, targetPts, AVSEEK_FLAG_BACKWARD);
    if (ret < 0) {
        return core::Result<void>::error("Falha no seek para timestamp: " + avErrToStr(ret));
    }

    avcodec_flush_buffers(m_codecCtx);
    if (m_packetPending) { av_packet_unref(m_pkt); m_packetPending = false; }
    m_currentPts = time;
    return core::Result<void>::ok();
}

core::Result<void> DecodeSession::scaleFrameToRgba(AVFrame* frame, int outWidth, int outHeight,
                                                   uint8_t* outRgba, int linesize) {
    if (!frame || !outRgba) {
        return core::Result<void>::error("Frame ou destino RGBA invalido");
    }

    m_hasHwAccel = isHardwarePixelFormat(frame->format);
    AVFrame* frameToScale = frame;
    if (m_hasHwAccel) {
        if (!m_swFrame) {
            m_swFrame = av_frame_alloc();
            if (!m_swFrame) {
                return core::Result<void>::error("Falha ao alocar frame de transferencia HW");
            }
        }
        const int transferRet = av_hwframe_transfer_data(m_swFrame, frame, 0);
        if (transferRet < 0) {
            return core::Result<void>::error("Falha ao transferir frame HW: " + avErrToStr(transferRet));
        }
        frameToScale = m_swFrame;
        frameToScale->pts = frame->pts;
        frameToScale->pkt_dts = frame->pkt_dts;
    }

    if (outWidth <= 0) outWidth = displayWidth();
    if (outHeight <= 0) outHeight = displayHeight();
    if (outWidth <= 0 || outHeight <= 0) {
        return core::Result<void>::error("Dimensoes de frame invalidas para conversao");
    }
    const int rotation = m_rotation;
    uint8_t* const finalRgba = outRgba;
    const int finalStride = linesize > 0 ? linesize : outWidth * 4;
    if (rotation != 0) {
        if (swapsAxes(rotation)) std::swap(outWidth, outHeight);
        m_rotationBuffer.resize(static_cast<size_t>(outWidth) * outHeight * 4);
        outRgba = m_rotationBuffer.data();
        linesize = outWidth * 4;
    }

    if (isHdrTransfer(frame->color_trc)) {
        m_hdrSwsCtx = sws_getCachedContext(m_hdrSwsCtx, frameToScale->width, frameToScale->height,
            static_cast<AVPixelFormat>(frameToScale->format), outWidth, outHeight, AV_PIX_FMT_RGBA64LE,
            (outWidth < frameToScale->width || outHeight < frameToScale->height) ? SWS_AREA : SWS_BICUBIC,
            nullptr, nullptr, nullptr);
        if (!m_hdrSwsCtx) return core::Result<void>::error("Falha ao inicializar conversor HDR");
        const int* coefficients = sws_getCoefficients(swsColorspace(frame->colorspace, frame->width, frame->height));
        sws_setColorspaceDetails(m_hdrSwsCtx, coefficients, frame->color_range == AVCOL_RANGE_JPEG,
                                 coefficients, 1, 0, 1 << 16, 1 << 16);
        m_hdrBuffer.resize(static_cast<size_t>(outWidth) * outHeight * 4);
        uint8_t* hdrData[4] = {reinterpret_cast<uint8_t*>(m_hdrBuffer.data()), nullptr, nullptr, nullptr};
        int hdrLinesize[4] = {outWidth * 8, 0, 0, 0};
        if (sws_scale(m_hdrSwsCtx, frameToScale->data, frameToScale->linesize, 0, frameToScale->height,
                      hdrData, hdrLinesize) < 0) {
            return core::Result<void>::error("Falha ao converter frame HDR");
        }
        toneMapHdrRgba64(m_hdrBuffer.data(), outWidth, outHeight, outWidth * 8, outRgba,
                         linesize > 0 ? linesize : outWidth * 4, frame->color_trc);
        if (rotation != 0) {
            rotateRgba(outRgba, outWidth, outHeight, linesize > 0 ? linesize : outWidth * 4,
                       finalRgba, finalStride, rotation);
        }
        return core::Result<void>::ok();
    }

    if (!m_swsCtx || m_lastSwsWidth != outWidth || m_lastSwsHeight != outHeight ||
        m_lastSrcPixFmt != frameToScale->format) {
        const int scalerFlags = (outWidth < frameToScale->width || outHeight < frameToScale->height)
                                    ? SWS_AREA : SWS_BILINEAR;
        m_swsCtx = sws_getCachedContext(
            m_swsCtx,
            frameToScale->width,
            frameToScale->height,
            static_cast<AVPixelFormat>(frameToScale->format),
            outWidth,
            outHeight,
            AV_PIX_FMT_RGBA,
            scalerFlags,
            nullptr,
            nullptr,
            nullptr);
        m_lastSwsWidth = outWidth;
        m_lastSwsHeight = outHeight;
        m_lastSrcPixFmt = frameToScale->format;
        m_lastColorspace=m_lastColorRange=-1;
    }

    if (!m_swsCtx) {
        return core::Result<void>::error("Falha ao inicializar SwsContext");
    }
    if(m_lastColorspace!=frame->colorspace || m_lastColorRange!=frame->color_range) {
        const int* coefficients=sws_getCoefficients(swsColorspace(frame->colorspace, frame->width, frame->height));
        sws_setColorspaceDetails(m_swsCtx,coefficients,frame->color_range==AVCOL_RANGE_JPEG,coefficients,1,0,1<<16,1<<16);
        m_lastColorspace=frame->colorspace; m_lastColorRange=frame->color_range;
    }

    uint8_t* dstData[4] = {outRgba, nullptr, nullptr, nullptr};
    int dstLinesize[4] = {linesize > 0 ? linesize : outWidth * 4, 0, 0, 0};
    if (sws_scale(m_swsCtx, frameToScale->data, frameToScale->linesize, 0,
                  frameToScale->height, dstData, dstLinesize) < 0) {
        return core::Result<void>::error("Falha ao converter frame para RGBA");
    }
    if (frame->flags & AV_FRAME_FLAG_INTERLACED) {
        blendInterlacedRgba(outRgba, outWidth, outHeight, linesize > 0 ? linesize : outWidth * 4);
    }
    if (rotation != 0) {
        rotateRgba(outRgba, outWidth, outHeight, linesize, finalRgba, finalStride, rotation);
    }
    return core::Result<void>::ok();
}

int DecodeSession::rotationDegrees() const noexcept {
    return m_rotation;
}

int DecodeSession::displayWidth() const noexcept {
    int width = 0, height = 0;
    displayDimensions(videoWidth(), videoHeight(), m_sampleAspect, m_rotation, width, height);
    return width;
}

int DecodeSession::displayHeight() const noexcept {
    int width = 0, height = 0;
    displayDimensions(videoWidth(), videoHeight(), m_sampleAspect, m_rotation, width, height);
    return height;
}

core::Result<bool> DecodeSession::seekToExactFrameDirect(const core::RationalTime& targetTime,
                                                         int outWidth, int outHeight, uint8_t* outRgba,
                                                         int linesize, core::RationalTime& outPts) {
    return seekToExactFrameDirect(targetTime, outWidth, outHeight, outRgba, linesize, outPts, {});
}

core::Result<bool> DecodeSession::seekToExactFrameDirect(const core::RationalTime& targetTime, int outWidth, int outHeight,
                                                         uint8_t* outRgba, int linesize, core::RationalTime& outPts,
                                                         std::function<bool()> shouldCancel) {
    return seekToExactFrameDirect(targetTime, outWidth, outHeight, outRgba, linesize, outPts,
                                  std::move(shouldCancel), {});
}

core::Result<bool> DecodeSession::seekToExactFrameDirect(const core::RationalTime& targetTime, int outWidth, int outHeight,
                                                         uint8_t* outRgba, int linesize, core::RationalTime& outPts,
                                                         std::function<bool()> shouldCancel,
                                                         DecodedFrameObserver frameObserver) {
    if (!isOpen()) {
        return core::Result<bool>::error("Sessao nao esta aberta");
    }
    const auto cancelled = [&shouldCancel] {
        return shouldCancel && shouldCancel();
    };
    outPts = m_currentPts;

    double targetSecs = targetTime.toSeconds();
    double currentSecs = m_currentPts.toSeconds();
    double forwardDiff = targetSecs - currentSecs;

    if (forwardDiff >= 0.0 && forwardDiff <= 0.75) {
        while (currentSecs < targetSecs - 0.005) {
            if (cancelled()) return core::Result<bool>::ok(false);
            auto readRes = readNextVideoFrameDirect(outWidth, outHeight, outRgba, linesize, outPts);
            if (!readRes || !readRes.value()) break;
            currentSecs = outPts.toSeconds();
            if (currentSecs >= targetSecs - m_halfFrameSeconds) {
                return core::Result<bool>::ok(true);
            }
        }
    }

    auto sRes = seek(targetTime);
    if (!sRes) return core::Result<bool>::error(sRes.error());

    bool gotAny = false;
    double nextObservedFrameSecs = -1.0;
    const int observerWidth = outWidth > 0 ? outWidth : displayWidth();
    const int observerHeight = outHeight > 0 ? outHeight : displayHeight();
    std::vector<uint8_t> observerBuffer;
    while (true) {
        if (cancelled()) return core::Result<bool>::ok(false);
        int ret = avcodec_receive_frame(m_codecCtx, m_avFrame);
        if (ret == 0) {
            gotAny = true;
            stampFrameRotation(m_avFrame, m_rotation);
            m_hasHwAccel = isHardwarePixelFormat(m_avFrame->format);
            int64_t ptsVal = (m_avFrame->pts != AV_NOPTS_VALUE) ? m_avFrame->pts : m_avFrame->pkt_dts;
            if (ptsVal == AV_NOPTS_VALUE) ptsVal = m_startTicks;
            outPts = core::RationalTime(ptsVal - m_startTicks, m_timeBase);
            m_currentPts = outPts;

            if (outPts.toSeconds() < targetSecs - m_halfFrameSeconds) {
                if (frameObserver && outPts.toSeconds() >= nextObservedFrameSecs) {
                    const int observerStride = observerWidth * 4;
                    observerBuffer.resize(static_cast<size_t>(observerStride) * observerHeight);
                    auto scaled = scaleFrameToRgba(m_avFrame, observerWidth, observerHeight,
                                                   observerBuffer.data(), observerStride);
                    if (scaled) {
                        frameObserver(outPts, observerBuffer.data(), observerWidth,
                                      observerHeight, observerStride);
                    }
                    nextObservedFrameSecs = outPts.toSeconds() + kScrubCacheIntervalSeconds;
                }
                continue;
            }

            auto scaled = scaleFrameToRgba(m_avFrame, outWidth, outHeight, outRgba, linesize);
            if (!scaled) return core::Result<bool>::error(scaled.error());
            return core::Result<bool>::ok(true);
        }

        if (ret == AVERROR_INVALIDDATA) continue;
        if (ret != AVERROR(EAGAIN)) {
            if (ret == AVERROR_EOF) {
                 
                return core::Result<bool>::ok(gotAny);
            }
            return core::Result<bool>::error("Erro ao receber frame no seek: " + avErrToStr(ret));
        }

        ret = m_packetPending ? 0 : av_read_frame(m_fmtCtx, m_pkt);
        m_packetPending = false;
        if (ret < 0) {
            if (ret == AVERROR_EOF) {
                avcodec_send_packet(m_codecCtx, nullptr);
            } else {
                return core::Result<bool>::error("Erro ao ler pacote no seek: " + avErrToStr(ret));
            }
        } else {
            if (m_pkt->stream_index == m_videoStreamIndex) {
                int sendRet = avcodec_send_packet(m_codecCtx, m_pkt);
                if (sendRet == AVERROR(EAGAIN)) {
                    m_packetPending = true;
                    continue;
                }
                av_packet_unref(m_pkt);
                if (sendRet < 0 && sendRet != AVERROR_EOF && sendRet != AVERROR_INVALIDDATA) {
                    return core::Result<bool>::error("Erro ao enviar pacote no seek: " + avErrToStr(sendRet));
                }
            } else {
                av_packet_unref(m_pkt);
            }
        }
    }
}

core::Result<bool> DecodeSession::seekToExactFrame(const core::RationalTime& targetTime, int outWidth, int outHeight, std::vector<uint8_t>& outRgba, core::RationalTime& outPts) {
    int targetW = outWidth > 0 ? outWidth : displayWidth();
    int targetH = outHeight > 0 ? outHeight : displayHeight();
    size_t requiredBytes = static_cast<size_t>(targetW) * targetH * 4;
    outRgba.resize(requiredBytes);
    auto res = seekToExactFrameDirect(targetTime, targetW, targetH, outRgba.data(), targetW * 4, outPts);
    if (!res || !res.value()) {
        outRgba.clear();
    }
    return res;
}

core::Result<bool> DecodeSession::readNextVideoFrameDirect(int outWidth, int outHeight, uint8_t* outRgba, int linesize, core::RationalTime& outPts) {
    auto decoded = readNextNativeFrame(nullptr, outPts);
    if (!decoded || !decoded.value()) return decoded;
    auto scaled = scaleFrameToRgba(m_avFrame, outWidth, outHeight, outRgba, linesize);
    if (!scaled) return core::Result<bool>::error(scaled.error());
    return core::Result<bool>::ok(true);
}

core::Result<bool> DecodeSession::readNextNativeFrame(AVFrame* output, core::RationalTime& outPts) {
    if (!isOpen()) {
        return core::Result<bool>::error("Sessao nao esta aberta");
    }
    outPts = m_currentPts;

    while (true) {
        int ret = avcodec_receive_frame(m_codecCtx, m_avFrame);
        if (ret == 0) {
             
             
            m_hasHwAccel = isHardwarePixelFormat(m_avFrame->format);
            stampFrameRotation(m_avFrame, m_rotation);
            if (output) {
                av_frame_unref(output);
                const int referenced = av_frame_ref(output, m_avFrame);
                if (referenced < 0) return core::Result<bool>::error("Falha ao reter frame nativo: " + avErrToStr(referenced));
            }
            int64_t pts = (m_avFrame->pts != AV_NOPTS_VALUE) ? m_avFrame->pts : m_avFrame->pkt_dts;
            if (pts == AV_NOPTS_VALUE) pts = m_startTicks;
            outPts = core::RationalTime(pts - m_startTicks, m_timeBase);
            m_currentPts = outPts;

            return core::Result<bool>::ok(true);
        }

        if (ret == AVERROR_INVALIDDATA) continue;
        if (ret != AVERROR(EAGAIN)) {
            if (ret == AVERROR_EOF) {
                return core::Result<bool>::ok(false);
            }
            return core::Result<bool>::error("Erro ao receber frame decodificado: " + avErrToStr(ret));
        }

        ret = m_packetPending ? 0 : av_read_frame(m_fmtCtx, m_pkt);
        m_packetPending = false;
        if (ret < 0) {
            if (ret == AVERROR_EOF) {
                avcodec_send_packet(m_codecCtx, nullptr);
            } else {
                return core::Result<bool>::error("Erro ao ler pacote do container: " + avErrToStr(ret));
            }
        } else {
            if (m_pkt->stream_index == m_videoStreamIndex) {
                int sendRet = avcodec_send_packet(m_codecCtx, m_pkt);
                if (sendRet == AVERROR(EAGAIN)) {
                    m_packetPending = true;
                    continue;
                }
                av_packet_unref(m_pkt);
                if (sendRet < 0 && sendRet != AVERROR_EOF && sendRet != AVERROR_INVALIDDATA) {
                    return core::Result<bool>::error("Erro ao enviar pacote para o codec: " + avErrToStr(sendRet));
                }
            } else {
                av_packet_unref(m_pkt);
            }
        }
    }
}

core::Result<bool> DecodeSession::readNextVideoFrame(int outWidth, int outHeight, std::vector<uint8_t>& outRgba, core::RationalTime& outPts) {
    if (!isOpen()) {
        return core::Result<bool>::error("Sessao nao esta aberta");
    }

    int targetW = outWidth > 0 ? outWidth : displayWidth();
    int targetH = outHeight > 0 ? outHeight : displayHeight();
    size_t requiredBytes = static_cast<size_t>(targetW) * targetH * 4;
    outRgba.resize(requiredBytes);

    auto res = readNextVideoFrameDirect(targetW, targetH, outRgba.data(), targetW * 4, outPts);
    if (!res || !res.value()) {
        outRgba.clear();
    }
    return res;
}

}
