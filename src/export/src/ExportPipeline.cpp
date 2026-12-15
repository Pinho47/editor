// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include <climits>
#include "export/ExportPipeline.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iostream>
#include <limits>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/hwcontext.h>
#include <libavutil/opt.h>
#include <libavutil/samplefmt.h>
#include <libswscale/swscale.h>
}

namespace editor::exporter {

namespace {

std::string avErrToStr(int err) {
    char buf[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(err, buf, sizeof(buf));
    return std::string(buf);
}

std::string toLowerStr(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string normalizeCodec(const std::string& codec) {
    std::string c = toLowerStr(codec);
    if (c == "hevc" || c == "h265" || c == "h.265") return "hevc";
    if (c == "av1") return "av1";
    return "h264";
}

std::string resolvePreference(const ExportSettings& s) {
    std::string p = toLowerStr(s.encoderPreference);
    if (p == "nvidia" || p == "nvenc") return "nvidia";
    if (p == "amd" || p == "amf") return "amd";
    if (p == "intel" || p == "qsv" || p == "vpl") return "intel";
    if (p == "software" || p == "cpu" || p == "sw") return "software";
     
    if (!s.preferHardware) return "software";
    return "auto";
}

 
 
std::vector<std::string> orderedEncoderNames(const std::string& codec, const std::string& pref) {
    if (codec == "hevc") {
        if (pref == "nvidia") return {"hevc_nvenc"};
        if (pref == "amd") return {"hevc_amf"};
        if (pref == "intel") return {"hevc_qsv"};
        if (pref == "software") return {"libx265"};
        return {"hevc_nvenc", "hevc_amf", "hevc_qsv", "libx265"};
    }
    if (codec == "av1") {
        if (pref == "nvidia") return {"av1_nvenc"};
        if (pref == "amd") return {"av1_amf"};
        if (pref == "intel") return {"av1_qsv"};
        if (pref == "software") return {"libsvtav1", "libaom-av1"};
        return {"av1_nvenc", "av1_amf", "av1_qsv", "libsvtav1", "libaom-av1"};
    }
     
    if (pref == "nvidia") return {"h264_nvenc"};
    if (pref == "amd") return {"h264_amf"};
    if (pref == "intel") return {"h264_qsv"};
    if (pref == "software") return {"libx264"};
    return {"h264_nvenc", "h264_amf", "h264_qsv", "libx264"};
}

std::string encoderDisplayName(const std::string& ffmpegName) {
    if (ffmpegName == "h264_nvenc") return "NVIDIA NVENC (H.264)";
    if (ffmpegName == "hevc_nvenc") return "NVIDIA NVENC (HEVC)";
    if (ffmpegName == "av1_nvenc") return "NVIDIA NVENC (AV1)";
    if (ffmpegName == "h264_amf") return "AMD AMF (H.264)";
    if (ffmpegName == "hevc_amf") return "AMD AMF (HEVC)";
    if (ffmpegName == "av1_amf") return "AMD AMF (AV1)";
    if (ffmpegName == "h264_qsv") return "Intel Quick Sync (H.264)";
    if (ffmpegName == "hevc_qsv") return "Intel Quick Sync (HEVC)";
    if (ffmpegName == "av1_qsv") return "Intel Quick Sync (AV1)";
    if (ffmpegName == "libx264") return "Software x264 (H.264)";
    if (ffmpegName == "libx265") return "Software x265 (HEVC)";
    if (ffmpegName == "libaom-av1") return "Software AOM (AV1)";
    if (ffmpegName == "libsvtav1") return "Software SVT-AV1 (AV1)";
    return std::string("Encoder (") + ffmpegName + ")";
}

bool isHardwareEncoder(const std::string& ffmpegName) {
    return ffmpegName.find("_nvenc") != std::string::npos
        || ffmpegName.find("_amf") != std::string::npos
        || ffmpegName.find("_qsv") != std::string::npos;
}

// tier 0: máxima qualidade (presets lentos, lookahead, AQ temporal, B-frames como referência).
// tier 1: conjunto conservador aceito por drivers/GPUs mais antigos; usado se o tier 0 não abrir.
void applyEncoderOptions(AVCodecContext* ctx, const std::string& encName, int tier) {
    if (!ctx || !ctx->priv_data) return;
    const auto set = [&](const char* key, const char* value) {
        const int result = av_opt_set(ctx->priv_data, key, value, 0);
        if (result < 0) std::cerr << "[Export] " << encName << ": opção " << key << "=" << value << " ignorada\n";
    };
    const bool best = tier == 0;
    if (encName.find("_nvenc") != std::string::npos) {
        // Medido em 4K60 (RTX 3050): p4 + fullres/lookahead/AQ temporal empata com p7 em PSNR
        // e é ~1,8x mais rápido; o ganho real vem do passe completo e do lookahead.
        set("preset", "p4");
        set("tune", "hq");
        set("rc", "vbr");
        set("multipass", best ? "fullres" : "qres");
        set("spatial-aq", "1");
        if (best) {
            set("temporal-aq", "1");
            set("rc-lookahead", "32");
            if (encName != "av1_nvenc") set("b_ref_mode", "middle");
        }
        if (encName == "h264_nvenc") set("profile", "high");
        else if (encName == "hevc_nvenc") set("profile", "main");
    } else if (encName == "libx264") {
        set("preset", best ? "medium" : "veryfast");
        set("profile", "high");
        set("aq-mode", best ? "3" : "2");
    } else if (encName == "libx265") {
        set("preset", best ? "fast" : "veryfast");
        if (best) set("x265-params", "aq-mode=3");
    } else if (encName.find("_amf") != std::string::npos) {
        set("usage", "transcoding");
        set("quality", "quality");
        if (best) {
            set("rc", "vbr_peak");
            set("preanalysis", "1");
            if (encName != "av1_amf") set("vbaq", "1");
        }
    } else if (encName.find("_qsv") != std::string::npos) {
        set("preset", best ? "veryslow" : "medium");
    } else if (encName == "libaom-av1") {
        set("cpu-used", best ? "5" : "6");
    } else if (encName == "libsvtav1") {
        set("preset", best ? "7" : "8");
    }
}

}

ExportPipeline::ExportPipeline() = default;

ExportPipeline::~ExportPipeline() {
    cleanup();
}

void ExportPipeline::abort() noexcept {
    if (m_finalized) return;
    cleanup();
    m_finalized = true;
}

void ExportPipeline::cleanup() {
    if (m_outFmtCtx && m_headerWritten) {
         
        if (m_outFmtCtx->pb) {
            avio_flush(m_outFmtCtx->pb);
        }
        av_write_trailer(m_outFmtCtx);
        m_headerWritten = false;
    }
    if (m_swsCtx) {
        sws_freeContext(m_swsCtx);
        m_swsCtx = nullptr;
    }
    if (m_downloadSwsCtx) {
        sws_freeContext(m_downloadSwsCtx);
        m_downloadSwsCtx = nullptr;
    }
    if (m_downloadFrame) {
        av_frame_free(&m_downloadFrame);
    }
    if (m_yuvFrame) {
        av_freep(&m_yuvFrame->data[0]);
        av_frame_free(&m_yuvFrame);
    }
    if (m_audioFrame) {
        av_frame_free(&m_audioFrame);
    }
    if (m_audioPkt) {
        av_packet_free(&m_audioPkt);
    }
    if (m_pkt) {
        av_packet_free(&m_pkt);
    }
    if (m_audioCodecCtx) {
        avcodec_free_context(&m_audioCodecCtx);
    }
    if (m_videoCodecCtx) {
        avcodec_free_context(&m_videoCodecCtx);
    }
    av_buffer_unref(&m_hardwareFrames);
    if (m_outFmtCtx) {
        if (m_outFmtCtx->pb && !(m_outFmtCtx->oformat->flags & AVFMT_NOFILE)) {
            avio_closep(&m_outFmtCtx->pb);
        }
        avformat_free_context(m_outFmtCtx);
        m_outFmtCtx = nullptr;
    }
    m_videoStream = nullptr;
    m_audioStream = nullptr;
    m_audioFifo.clear();
    m_audioNextPts = 0;
    m_headerWritten = false;
    m_usedEncoderName.clear();
    m_usedAudioEncoderName.clear();
}

core::Result<void> ExportPipeline::initialize(const ExportSettings& settings, AVBufferRef* hardwareFrames) {
    m_videoEncoderUnavailable = false;
    cleanup();
    m_finalized = false;
    m_settings = settings;

    if (m_settings.width <= 0 || m_settings.height <= 0) {
        return core::Result<void>::error("Resolucao de exportacao invalida");
    }
    if (m_settings.width % 2 != 0 || m_settings.height % 2 != 0) {
        return core::Result<void>::error(
            "Dimensoes impares nao suportadas: YUV420P exige largura e altura pares");
    }
    if (av_image_check_size(m_settings.width, m_settings.height, 0, nullptr) < 0) {
        return core::Result<void>::error("Resolucao de exportacao excede o limite de imagem");
    }
    if (m_settings.fps.num() <= 0 || m_settings.fps.den() <= 0
        || m_settings.fps.num() > std::numeric_limits<int>::max()
        || m_settings.fps.den() > std::numeric_limits<int>::max()) {
        return core::Result<void>::error("FPS de exportacao invalido");
    }
    if (m_settings.bitrateMbps < 1 || m_settings.bitrateMbps > 500) {
        return core::Result<void>::error("A taxa de video deve estar entre 1 e 500 Mbps");
    }
    if (m_settings.enableAudio && (m_settings.sampleRate <= 0 || m_settings.audioChannels < 1
        || m_settings.audioChannels > 2 || m_settings.audioBitrateKbps < 32 || m_settings.audioBitrateKbps > 320
        || (m_settings.audioChannels == 1 && m_settings.audioBitrateKbps > 256))) {
        return core::Result<void>::error("Parametros AAC invalidos: use 1 ou 2 canais e 32 a 320 kbps (mono ate 256 kbps)");
    }
    const auto requestedCodec = toLowerStr(settings.videoCodec);
    if (requestedCodec != "h264" && requestedCodec != "h.264" && requestedCodec != "avc"
        && requestedCodec != "hevc" && requestedCodec != "h265" && requestedCodec != "h.265"
        && requestedCodec != "av1") {
        return core::Result<void>::error("Codec de video desconhecido: " + settings.videoCodec);
    }

    const std::string codec = normalizeCodec(m_settings.videoCodec);
    const std::string pref = resolvePreference(m_settings);
    m_settings.videoCodec = codec;
    m_settings.encoderPreference = pref;

    int ret = avformat_alloc_output_context2(&m_outFmtCtx, nullptr, nullptr, settings.outputPath.c_str());
    if (ret < 0 || !m_outFmtCtx) {
        return core::Result<void>::error("Falha ao alocar contexto de saida: " + avErrToStr(ret));
    }

     
    const auto candidates = orderedEncoderNames(codec, pref);
    const AVCodec* chosenEncoder = nullptr;
    std::string chosenName;
    std::string triedList;
    std::string lastOpenError;

    AVCodecContext* tmpCtx = nullptr;
    const auto configure = [&](AVCodecContext* ctx, int64_t bitRate, AVPixelFormat pixFmt, int tier) {
        ctx->width = m_settings.width;
        ctx->height = m_settings.height;
        ctx->time_base = AVRational{
            static_cast<int>(m_settings.fps.den()),
            static_cast<int>(m_settings.fps.num())
        };
        ctx->framerate = AVRational{
            static_cast<int>(m_settings.fps.num()),
            static_cast<int>(m_settings.fps.den())
        };
        ctx->pix_fmt = hardwareFrames
            ? reinterpret_cast<AVHWFramesContext*>(hardwareFrames->data)->format
            : pixFmt;
        if (hardwareFrames) {
            auto* frames = reinterpret_cast<AVHWFramesContext*>(hardwareFrames->data);
            ctx->hw_frames_ctx = av_buffer_ref(hardwareFrames);
            ctx->hw_device_ctx = av_buffer_ref(frames->device_ref);
        }
        ctx->bit_rate = bitRate;
        if (!m_settings.intraOnly && codec != "av1") {
            // Picos de até 2x a média preservam detalhe em cenas de movimento rápido
            // (onde o VBR mais apertado borrava o quadro inteiro).
            const int64_t peak = tier == 0 ? bitRate * 2 : bitRate + bitRate / 2;
            ctx->rc_max_rate = std::min<int64_t>(peak, INT_MAX);
            ctx->rc_buffer_size = static_cast<int>(std::min<int64_t>(bitRate * 2, INT_MAX));
        }
        ctx->gop_size = m_settings.intraOnly ? 1 : static_cast<int>(std::max(1.0, m_settings.fps.toDouble()));
        ctx->max_b_frames = m_settings.intraOnly || codec == "av1" ? 0 : (tier == 0 ? 3 : 2);
        const bool exportHd = m_settings.height >= 720;
        ctx->color_range = AVCOL_RANGE_MPEG;
        ctx->colorspace = exportHd ? AVCOL_SPC_BT709 : AVCOL_SPC_BT470BG;
        ctx->color_primaries = AVCOL_PRI_BT709;
        ctx->color_trc = AVCOL_TRC_BT709;
        if (m_outFmtCtx->oformat->flags & AVFMT_GLOBALHEADER) {
            ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        }
        return ctx;
    };
    for (const auto& encName : candidates) {
        if (hardwareFrames && encName.find("_nvenc") == std::string::npos) continue;
        const AVCodec* enc = avcodec_find_encoder_by_name(encName.c_str());
        if (!enc) {
            triedList += encName + " (nao compilado); ";
            continue;
        }
        for (int tier = 0; tier < 2 && !chosenEncoder; ++tier) {
            tmpCtx = avcodec_alloc_context3(enc);
            if (!tmpCtx) {
                triedList += encName + " (falha ao alocar); ";
                break;
            }
            configure(tmpCtx,
                      static_cast<int64_t>(m_settings.bitrateMbps) * 1000 * 1000,
                      isHardwareEncoder(encName) ? AV_PIX_FMT_NV12 : AV_PIX_FMT_YUV420P, tier);
            applyEncoderOptions(tmpCtx, encName, tier);

            ret = avcodec_open2(tmpCtx, enc, nullptr);
            if (ret >= 0) {
                chosenEncoder = enc;
                chosenName = encName;
                break;
            }
            lastOpenError = avErrToStr(ret);
            if (tier == 0) {
                std::cerr << "[Export] " << encName << ": perfil de qualidade máxima recusado ("
                          << lastOpenError << "), tentando perfil compatível\n";
            } else {
                triedList += encName + " (" + lastOpenError + "); ";
            }
            avcodec_free_context(&tmpCtx);
            tmpCtx = nullptr;
        }
        if (chosenEncoder) break;
    }

    if (!chosenEncoder || !tmpCtx) {
        m_videoEncoderUnavailable = true;
        cleanup();
        std::string hint;
        if (codec == "av1" && (pref == "auto" || pref == "nvidia")) {
            hint = " Dica: AV1 em hardware exige GPU com suporte a codificacao AV1 por hardware. "
                   "Tente HEVC/H.264 com aceleracao ou AV1 em software (mais lento).";
        } else if (pref != "software" && pref != "auto") {
            hint = " Dica: o vendor selecionado pode estar sem driver/runtime. "
                   "Tente 'Auto' ou 'Software'.";
        }
        return core::Result<void>::error(
            "Nenhum encoder " + codec + " abriu para '" + pref + "'. Tentativas: " +
            (triedList.empty() ? "(nenhuma)" : triedList) + hint);
    }

    m_videoCodecCtx = tmpCtx;
    if (hardwareFrames) m_hardwareFrames = av_buffer_ref(hardwareFrames);
    m_usedEncoderName = encoderDisplayName(chosenName);

    m_videoStream = avformat_new_stream(m_outFmtCtx, nullptr);
    if (!m_videoStream) {
        cleanup();
        return core::Result<void>::error("Falha ao criar stream de video de saida");
    }
    m_videoStream->time_base = m_videoCodecCtx->time_base;

    ret = avcodec_parameters_from_context(m_videoStream->codecpar, m_videoCodecCtx);
    if (ret < 0) {
        cleanup();
        return core::Result<void>::error("Falha ao copiar parametros do encoder: " + avErrToStr(ret));
    }
    const std::string muxerName = m_outFmtCtx->oformat && m_outFmtCtx->oformat->name
        ? m_outFmtCtx->oformat->name : "";
    const bool isoMuxer = muxerName.find("mp4") != std::string::npos
        || muxerName.find("mov") != std::string::npos;
    if (isoMuxer && m_videoStream->codecpar->codec_id == AV_CODEC_ID_HEVC) {
        m_videoStream->codecpar->codec_tag = MKTAG('h', 'v', 'c', '1');
    }

     
     
     
    if (m_settings.enableAudio) {
        const AVCodec* audioEnc = avcodec_find_encoder(AV_CODEC_ID_AAC);
        if (!audioEnc) {
            audioEnc = avcodec_find_encoder_by_name("aac");
        }
        if (audioEnc) {
            const int sampleRate = m_settings.sampleRate;
            const int channels = m_settings.audioChannels;
            const AVSampleFormat fmtCandidates[] = {
                AV_SAMPLE_FMT_FLTP, AV_SAMPLE_FMT_FLT,
                AV_SAMPLE_FMT_S16, AV_SAMPLE_FMT_S16P
            };
            for (AVSampleFormat candFmt : fmtCandidates) {
                AVCodecContext* actx = avcodec_alloc_context3(audioEnc);
                if (!actx) break;
                actx->sample_rate = sampleRate;
                if (channels == 1) {
                    AVChannelLayout mono = AV_CHANNEL_LAYOUT_MONO;
                    av_channel_layout_copy(&actx->ch_layout, &mono);
                } else {
                    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
                    av_channel_layout_copy(&actx->ch_layout, &stereo);
                }
                actx->sample_fmt = candFmt;
                actx->bit_rate = static_cast<int64_t>(m_settings.audioBitrateKbps) * 1000;
                actx->time_base = AVRational{1, sampleRate};
                if (m_outFmtCtx->oformat->flags & AVFMT_GLOBALHEADER) {
                    actx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
                }
                ret = avcodec_open2(actx, audioEnc, nullptr);
                if (ret >= 0) {
                    m_audioCodecCtx = actx;
                    break;
                }
                avcodec_free_context(&actx);
            }
            if (m_audioCodecCtx) {
                m_audioStream = avformat_new_stream(m_outFmtCtx, nullptr);
                if (!m_audioStream) {
                    avcodec_free_context(&m_audioCodecCtx);
                    m_audioCodecCtx = nullptr;
                } else {
                    m_audioStream->time_base = m_audioCodecCtx->time_base;
                    ret = avcodec_parameters_from_context(m_audioStream->codecpar, m_audioCodecCtx);
                    if (ret < 0) {
                        cleanup();
                        return core::Result<void>::error(
                            "Falha ao copiar parametros do encoder AAC: " + avErrToStr(ret));
                    }
                    m_usedAudioEncoderName = "AAC (" + std::to_string(m_audioCodecCtx->bit_rate / 1000)
                        + " kbps, " + std::to_string(m_audioCodecCtx->sample_rate) + " Hz, "
                        + (channels == 1 ? "mono" : "estereo") + ")";
                }
            }
        }
    }

    if (m_settings.enableAudio && !m_audioCodecCtx) {
        cleanup();
        return core::Result<void>::error(
            "Falha ao inicializar o encoder de audio AAC: nenhum encoder/formato AAC abriu");
    }

    if (!(m_outFmtCtx->oformat->flags & AVFMT_NOFILE)) {
        ret = avio_open(&m_outFmtCtx->pb, settings.outputPath.c_str(), AVIO_FLAG_WRITE);
        if (ret < 0) {
            cleanup();
            return core::Result<void>::error("Falha ao abrir arquivo de saida: " + avErrToStr(ret));
        }
    }

    AVDictionary* muxerOptions = nullptr;
    if (isoMuxer) av_dict_set(&muxerOptions, "movflags", "+faststart", 0);
    ret = avformat_write_header(m_outFmtCtx, &muxerOptions);
    av_dict_free(&muxerOptions);
    if (ret < 0) {
        cleanup();
        return core::Result<void>::error("Falha ao escrever cabecalho de formato: " + avErrToStr(ret));
    }
    m_headerWritten = true;

    m_yuvFrame = av_frame_alloc();
    if (!m_yuvFrame) {
        cleanup();
        return core::Result<void>::error("Falha ao alocar frame de exportacao");
    }
    m_yuvFrame->format = hardwareFrames
        ? reinterpret_cast<AVHWFramesContext*>(hardwareFrames->data)->sw_format : m_videoCodecCtx->pix_fmt;
    m_yuvFrame->width = m_settings.width;
    m_yuvFrame->height = m_settings.height;

    ret = av_image_alloc(
        m_yuvFrame->data,
        m_yuvFrame->linesize,
        m_settings.width,
        m_settings.height,
        static_cast<AVPixelFormat>(m_yuvFrame->format),
        32
    );
    if (ret < 0) {
        cleanup();
        return core::Result<void>::error("Falha ao alocar buffer de imagem YUV: " + avErrToStr(ret));
    }

    m_pkt = av_packet_alloc();
    if (!m_pkt) {
        cleanup();
        return core::Result<void>::error("Falha ao alocar AVPacket para exportacao");
    }

    if (m_audioCodecCtx) {
        m_audioFrame = av_frame_alloc();
        m_audioPkt = av_packet_alloc();
        if (!m_audioFrame || !m_audioPkt) {
            cleanup();
            return core::Result<void>::error("Falha ao alocar frames de audio AAC");
        }
        m_audioFrame->format = m_audioCodecCtx->sample_fmt;
        m_audioFrame->sample_rate = m_audioCodecCtx->sample_rate;
        av_channel_layout_copy(&m_audioFrame->ch_layout, &m_audioCodecCtx->ch_layout);
        const int frameSize = (m_audioCodecCtx->frame_size > 0) ? m_audioCodecCtx->frame_size : 1024;
        m_audioFrame->nb_samples = frameSize;
        ret = av_frame_get_buffer(m_audioFrame, 0);
        if (ret < 0) {
            cleanup();
            return core::Result<void>::error("Falha ao alocar buffer de audio: " + avErrToStr(ret));
        }
    }

    return core::Result<void>::ok();
}

core::Result<void> ExportPipeline::drainVideoPackets() {
    while (true) {
        int ret = avcodec_receive_packet(m_videoCodecCtx, m_pkt);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            break;
        }
        if (ret < 0) {
            return core::Result<void>::error("Erro ao receber pacote do encoder: " + avErrToStr(ret));
        }

        if (m_pkt->duration <= 0) m_pkt->duration = 1;
        av_packet_rescale_ts(m_pkt, m_videoCodecCtx->time_base, m_videoStream->time_base);
        m_pkt->stream_index = m_videoStream->index;

        ret = av_interleaved_write_frame(m_outFmtCtx, m_pkt);
        av_packet_unref(m_pkt);

        if (ret < 0) {
            return core::Result<void>::error("Erro ao escrever quadro de video no container: " + avErrToStr(ret));
        }
    }
    return core::Result<void>::ok();
}

core::Result<void> ExportPipeline::drainAudioPackets() {
    if (!m_audioCodecCtx) return core::Result<void>::ok();
    while (true) {
        int ret = avcodec_receive_packet(m_audioCodecCtx, m_audioPkt);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            break;
        }
        if (ret < 0) {
            return core::Result<void>::error("Erro ao receber pacote AAC: " + avErrToStr(ret));
        }
        av_packet_rescale_ts(m_audioPkt, m_audioCodecCtx->time_base, m_audioStream->time_base);
        m_audioPkt->stream_index = m_audioStream->index;
        ret = av_interleaved_write_frame(m_outFmtCtx, m_audioPkt);
        av_packet_unref(m_audioPkt);
        if (ret < 0) {
            return core::Result<void>::error("Erro ao escrever audio no container: " + avErrToStr(ret));
        }
    }
    return core::Result<void>::ok();
}

core::Result<void> ExportPipeline::encodeVideoFrame(const uint8_t* rgbaBuffer, int width, int height, int64_t frameIndex) {
    if (!m_videoCodecCtx || !m_yuvFrame) {
        return core::Result<void>::error("Pipeline de exportacao nao inicializado");
    }
    if (!rgbaBuffer || width <= 0 || height <= 0 || width > std::numeric_limits<int>::max() / 4
        || frameIndex < 0 || av_image_check_size(width, height, 0, nullptr) < 0) {
        return core::Result<void>::error("Buffer ou dimensoes de video invalidos");
    }

    m_swsCtx = sws_getCachedContext(
        m_swsCtx,
        width,
        height,
        AV_PIX_FMT_RGBA,
        m_settings.width,
        m_settings.height,
        static_cast<AVPixelFormat>(m_yuvFrame->format),
        SWS_BICUBIC | SWS_ACCURATE_RND | SWS_FULL_CHR_H_INT,
        nullptr,
        nullptr,
        nullptr
    );

    if (!m_swsCtx) {
        return core::Result<void>::error("Falha ao configurar conversor para o formato do encoder");
    }
    {
        const int* coefficients =
            sws_getCoefficients(m_settings.height >= 720 ? SWS_CS_ITU709 : SWS_CS_ITU601);
        if (sws_setColorspaceDetails(m_swsCtx, coefficients, 1, coefficients, 0, 0,
                                     1 << 16, 1 << 16) < 0) {
            return core::Result<void>::error("Falha ao aplicar cores de espaco do conversor");
        }
    }

    const uint8_t* srcData[4] = { rgbaBuffer, nullptr, nullptr, nullptr };
    int srcLinesize[4] = { width * 4, 0, 0, 0 };

    if (sws_scale(m_swsCtx, srcData, srcLinesize, 0, height, m_yuvFrame->data, m_yuvFrame->linesize) < 0) {
        return core::Result<void>::error("Falha ao converter RGBA para o formato do encoder");
    }

    m_yuvFrame->pts = frameIndex;
    m_yuvFrame->duration = 1;

    if (m_hardwareFrames) {
        AVFrame* uploaded = av_frame_alloc();
        if (!uploaded) return core::Result<void>::error("Falha ao alocar frame de upload");
        int result = av_hwframe_get_buffer(m_hardwareFrames, uploaded, 0);
        if (result >= 0) result = av_hwframe_transfer_data(uploaded, m_yuvFrame, 0);
        auto encoded = result < 0
            ? core::Result<void>::error("Falha ao enviar composicao para GPU: " + avErrToStr(result))
            : encodeNativeVideoFrame(uploaded, frameIndex);
        av_frame_free(&uploaded);
        return encoded;
    }

    int ret = avcodec_send_frame(m_videoCodecCtx, m_yuvFrame);
    if (ret < 0) {
        return core::Result<void>::error("Erro ao enviar frame para o encoder: " + avErrToStr(ret));
    }

    return drainVideoPackets();
}

core::Result<void> ExportPipeline::encodeDownloadedVideoFrame(const AVFrame* gpuFrame, int64_t frameIndex) {
    if (!m_videoCodecCtx || !m_yuvFrame || !gpuFrame || !gpuFrame->hw_frames_ctx || frameIndex < 0) {
        return core::Result<void>::error("Frame de GPU invalido para download");
    }
    if (m_hardwareFrames) return encodeNativeVideoFrame(gpuFrame, frameIndex);
    if (!m_downloadFrame) m_downloadFrame = av_frame_alloc();
    if (!m_downloadFrame) return core::Result<void>::error("Falha ao alocar frame de download");
    av_frame_unref(m_downloadFrame);
    int result = av_hwframe_transfer_data(m_downloadFrame, gpuFrame, 0);
    if (result < 0) return core::Result<void>::error("Falha ao baixar quadro da GPU: " + avErrToStr(result));
    if (m_downloadFrame->width != m_settings.width || m_downloadFrame->height != m_settings.height) {
        return core::Result<void>::error("Quadro da GPU com tamanho diferente da exportacao");
    }
    if (m_downloadFrame->format == m_yuvFrame->format) {
        result = av_frame_copy(m_yuvFrame, m_downloadFrame);
        if (result < 0) return core::Result<void>::error("Falha ao copiar quadro da GPU: " + avErrToStr(result));
    } else {
        m_downloadSwsCtx = sws_getCachedContext(m_downloadSwsCtx, m_downloadFrame->width, m_downloadFrame->height,
            static_cast<AVPixelFormat>(m_downloadFrame->format), m_settings.width, m_settings.height,
            static_cast<AVPixelFormat>(m_yuvFrame->format), SWS_POINT, nullptr, nullptr, nullptr);
        if (!m_downloadSwsCtx) return core::Result<void>::error("Falha ao converter quadro da GPU");
        if (sws_scale(m_downloadSwsCtx, m_downloadFrame->data, m_downloadFrame->linesize, 0,
                      m_downloadFrame->height, m_yuvFrame->data, m_yuvFrame->linesize) < 0) {
            return core::Result<void>::error("Falha ao converter quadro da GPU");
        }
    }
    m_yuvFrame->pts = frameIndex;
    m_yuvFrame->duration = 1;
    result = avcodec_send_frame(m_videoCodecCtx, m_yuvFrame);
    if (result < 0) return core::Result<void>::error("Erro ao enviar frame para o encoder: " + avErrToStr(result));
    return drainVideoPackets();
}

core::Result<void> ExportPipeline::encodeNativeVideoFrame(const AVFrame* frame, int64_t frameIndex) {
    if (!m_hardwareFrames || !m_videoCodecCtx || !frame
        || frame->format != m_videoCodecCtx->pix_fmt
        || frame->width != m_settings.width || frame->height != m_settings.height || frameIndex < 0) {
        return core::Result<void>::error("Frame de GPU incompativel com o exportador");
    }
    AVFrame* submitted = av_frame_clone(frame);
    if (!submitted) return core::Result<void>::error("Falha ao reter frame para encoder");
    submitted->pts = frameIndex;
    submitted->duration = 1;
    const int result = avcodec_send_frame(m_videoCodecCtx, submitted);
    av_frame_free(&submitted);
    if (result < 0) return core::Result<void>::error("Erro ao enviar frame de GPU: " + avErrToStr(result));
    return drainVideoPackets();
}

core::Result<void> ExportPipeline::encodeOneAudioFrame(const int16_t* stereoInterleaved, int numSamples) {
    if (!m_audioCodecCtx || !m_audioFrame) {
        return core::Result<void>::error("Encoder de audio nao inicializado");
    }
    const int channels = m_audioCodecCtx->ch_layout.nb_channels;
    const AVSampleFormat fmt = m_audioCodecCtx->sample_fmt;

    if (av_frame_make_writable(m_audioFrame) < 0) {
        return core::Result<void>::error("Falha ao preparar frame de audio");
    }

    if (fmt == AV_SAMPLE_FMT_FLTP) {
        float* left = reinterpret_cast<float*>(m_audioFrame->data[0]);
        float* right = (channels > 1) ? reinterpret_cast<float*>(m_audioFrame->data[1]) : nullptr;
        for (int i = 0; i < numSamples; ++i) {
            const float l = static_cast<float>(stereoInterleaved[i * 2]) / 32768.0f;
            const float r = static_cast<float>(stereoInterleaved[i * 2 + 1]) / 32768.0f;
            if (channels > 1) {
                left[i] = l;
                right[i] = r;
            } else {
                left[i] = (l + r) * 0.5f;
            }
        }
    } else if (fmt == AV_SAMPLE_FMT_FLT) {
        float* dst = reinterpret_cast<float*>(m_audioFrame->data[0]);
        for (int i = 0; i < numSamples; ++i) {
            const float l = static_cast<float>(stereoInterleaved[i * 2]) / 32768.0f;
            const float r = static_cast<float>(stereoInterleaved[i * 2 + 1]) / 32768.0f;
            if (channels > 1) {
                dst[i * 2] = l;
                dst[i * 2 + 1] = r;
            } else {
                dst[i] = (l + r) * 0.5f;
            }
        }
    } else if (fmt == AV_SAMPLE_FMT_S16 || fmt == AV_SAMPLE_FMT_S16P) {
        if (fmt == AV_SAMPLE_FMT_S16) {
            int16_t* dst = reinterpret_cast<int16_t*>(m_audioFrame->data[0]);
            for (int i = 0; i < numSamples; ++i) {
                if (channels > 1) {
                    dst[i * 2] = stereoInterleaved[i * 2];
                    dst[i * 2 + 1] = stereoInterleaved[i * 2 + 1];
                } else {
                    dst[i] = static_cast<int16_t>((static_cast<int32_t>(stereoInterleaved[i * 2]) +
                                                   static_cast<int32_t>(stereoInterleaved[i * 2 + 1])) / 2);
                }
            }
        } else {
            int16_t* left = reinterpret_cast<int16_t*>(m_audioFrame->data[0]);
            int16_t* right = (channels > 1) ? reinterpret_cast<int16_t*>(m_audioFrame->data[1]) : nullptr;
            for (int i = 0; i < numSamples; ++i) {
                if (channels > 1) {
                    left[i] = stereoInterleaved[i * 2];
                    right[i] = stereoInterleaved[i * 2 + 1];
                } else {
                    left[i] = static_cast<int16_t>((static_cast<int32_t>(stereoInterleaved[i * 2]) +
                                                    static_cast<int32_t>(stereoInterleaved[i * 2 + 1])) / 2);
                }
            }
        }
    } else {
        return core::Result<void>::error("Formato de amostra AAC nao suportado pelo pipeline");
    }

    m_audioFrame->pts = m_audioNextPts;
    m_audioNextPts += numSamples;

    int ret = avcodec_send_frame(m_audioCodecCtx, m_audioFrame);
    if (ret < 0) {
        return core::Result<void>::error("Erro ao enviar amostras ao AAC: " + avErrToStr(ret));
    }
    return drainAudioPackets();
}

core::Result<void> ExportPipeline::encodeAudioSamples(const int16_t* stereoInterleaved, int numSamples) {
    if (!m_audioCodecCtx) return core::Result<void>::ok();
    if (!stereoInterleaved || numSamples <= 0) return core::Result<void>::ok();
    const int frameSize = (m_audioCodecCtx->frame_size > 0) ? m_audioCodecCtx->frame_size : 1024;
    for (int i = 0; i < numSamples; ++i) {
        m_audioFifo.push_back(stereoInterleaved[i * 2]);
        m_audioFifo.push_back(stereoInterleaved[i * 2 + 1]);
    }
    while (static_cast<int>(m_audioFifo.size() / 2) >= frameSize) {
        auto res = encodeOneAudioFrame(m_audioFifo.data(), frameSize);
        if (!res) return res;
        m_audioFifo.erase(m_audioFifo.begin(), m_audioFifo.begin() + frameSize * 2);
    }
    return core::Result<void>::ok();
}

core::Result<void> ExportPipeline::flushAudioFifo(bool isFinal) {
    if (!m_audioCodecCtx) return core::Result<void>::ok();
    const int frameSize = (m_audioCodecCtx->frame_size > 0) ? m_audioCodecCtx->frame_size : 1024;
     
    while (static_cast<int>(m_audioFifo.size() / 2) >= frameSize) {
        auto res = encodeOneAudioFrame(m_audioFifo.data(), frameSize);
        if (!res) return res;
        m_audioFifo.erase(m_audioFifo.begin(), m_audioFifo.begin() + frameSize * 2);
    }
    if (!m_audioFifo.empty() && isFinal) {
        const int remaining = static_cast<int>(m_audioFifo.size() / 2);
        const bool smallLastFrame = m_audioCodecCtx->codec
            && (m_audioCodecCtx->codec->capabilities & AV_CODEC_CAP_SMALL_LAST_FRAME);
        if (!smallLastFrame) {
            m_audioFifo.resize(static_cast<size_t>(frameSize) * 2, 0);
        }
        const int count = smallLastFrame ? remaining : frameSize;
        const int previous = m_audioFrame ? m_audioFrame->nb_samples : frameSize;
        if (m_audioFrame) m_audioFrame->nb_samples = count;
        auto res = encodeOneAudioFrame(m_audioFifo.data(), count);
        if (m_audioFrame) m_audioFrame->nb_samples = previous;
        if (!res) return res;
        m_audioFifo.clear();
    }
    if (isFinal) {
        int ret = avcodec_send_frame(m_audioCodecCtx, nullptr);
        if (ret < 0 && ret != AVERROR_EOF) {
            return core::Result<void>::error("Erro ao finalizar encoder AAC: " + avErrToStr(ret));
        }
        return drainAudioPackets();
    }
    return core::Result<void>::ok();
}

core::Result<void> ExportPipeline::finalize() {
    if (!m_videoCodecCtx || !m_outFmtCtx) {
        return core::Result<void>::ok();
    }

    int sendRet = avcodec_send_frame(m_videoCodecCtx, nullptr);
    if (sendRet < 0 && sendRet != AVERROR_EOF) {
        cleanup();
        m_finalized = true;
        return core::Result<void>::error("Erro ao finalizar encoder de video: " + avErrToStr(sendRet));
    }
    auto videoRes = drainVideoPackets();

    auto audioRes = flushAudioFifo(true);

    core::Result<void> trailerRes = core::Result<void>::ok();
    if (m_headerWritten) {
        if (m_outFmtCtx->pb) {
            avio_flush(m_outFmtCtx->pb);
        }
        int trailerRet = av_write_trailer(m_outFmtCtx);
        if (trailerRet >= 0 && m_outFmtCtx->pb) {
            avio_flush(m_outFmtCtx->pb);
            if (m_outFmtCtx->pb->error < 0) trailerRet = m_outFmtCtx->pb->error;
        }
        if (trailerRet < 0) {
            trailerRes = core::Result<void>::error("Falha ao escrever trailer de saida: " + avErrToStr(trailerRet));
        }
        m_headerWritten = false;
    }

    cleanup();
    m_finalized = true;

    if (!videoRes) return videoRes;
    if (!audioRes) return audioRes;
    return trailerRes;
}

}
