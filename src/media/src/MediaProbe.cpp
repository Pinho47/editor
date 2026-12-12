// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "media/MediaProbe.h"
#include "media/LocalInput.h"
#include "media/FrameGeometry.h"
#include <cmath>
#include <system_error>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavcodec/codec_desc.h>
#include <libavutil/avutil.h>
#include <libavutil/pixdesc.h>
#include <libavutil/channel_layout.h>
}

namespace editor::media {

namespace {

std::string avErrorToString(int errnum) {
    char errbuf[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(errnum, errbuf, sizeof(errbuf));
    return std::string(errbuf);
}

const char* colorRangeToString(AVColorRange range) {
    switch (range) {
        case AVCOL_RANGE_MPEG: return "Limited (MPEG)";
        case AVCOL_RANGE_JPEG: return "Full (JPEG)";
        default: return "Desconhecido";
    }
}

const char* colorPrimariesToString(AVColorPrimaries prim) {
    switch (prim) {
        case AVCOL_PRI_BT709: return "BT.709";
        case AVCOL_PRI_BT2020: return "BT.2020";
        case AVCOL_PRI_SMPTE170M: return "SMPTE 170M";
        case AVCOL_PRI_SMPTE240M: return "SMPTE 240M";
        default: return "Desconhecido";
    }
}

const char* colorTransferToString(AVColorTransferCharacteristic trc) {
    switch (trc) {
        case AVCOL_TRC_BT709: return "BT.709";
        case AVCOL_TRC_SMPTE2084: return "PQ (SMPTE ST 2084)";
        case AVCOL_TRC_ARIB_STD_B67: return "HLG";
        case AVCOL_TRC_IEC61966_2_1: return "sRGB";
        default: return "Desconhecido";
    }
}

const char* colorSpaceToString(AVColorSpace space) {
    switch (space) {
        case AVCOL_SPC_BT709: return "BT.709";
        case AVCOL_SPC_BT2020_NCL: return "BT.2020 NCL";
        case AVCOL_SPC_BT2020_CL: return "BT.2020 CL";
        case AVCOL_SPC_SMPTE170M: return "SMPTE 170M";
        default: return "Desconhecido";
    }
}

}

core::Result<MediaInfo> MediaProbe::probe(const std::filesystem::path& filePath) const {
    const auto encodedPath = filePath.u8string();
    const std::string pathU8(encodedPath.begin(), encodedPath.end());
    std::error_code ec;
    if (!std::filesystem::exists(filePath, ec)) {
        return core::Result<MediaInfo>::error("Arquivo nao encontrado: " + pathU8);
    }

    uintmax_t fileSize = std::filesystem::file_size(filePath, ec);
    if (ec) {
        fileSize = 0;
    }

    AVFormatContext* fmtCtx = nullptr;

    int ret = openLocalMediaInput(&fmtCtx, pathU8.c_str());
    if (ret < 0) {
        return core::Result<MediaInfo>::error("Falha ao abrir container FFmpeg: " + avErrorToString(ret));
    }

    struct Guard {
        AVFormatContext*& ctx;
        ~Guard() { if (ctx) avformat_close_input(&ctx); }
    } guard{fmtCtx};

    ret = avformat_find_stream_info(fmtCtx, nullptr);
    if (ret < 0) {
        return core::Result<MediaInfo>::error("Falha ao analisar streams do container: " + avErrorToString(ret));
    }

    MediaInfo info;
    info.filePath = pathU8;
    info.formatName = fmtCtx->iformat ? fmtCtx->iformat->name : "desconhecido";
    info.formatLongName = (fmtCtx->iformat && fmtCtx->iformat->long_name) ? fmtCtx->iformat->long_name : "";
    info.fileSizeBytes = static_cast<int64_t>(fileSize);

    if (fmtCtx->duration != AV_NOPTS_VALUE) {
        info.durationSeconds = static_cast<double>(fmtCtx->duration) / AV_TIME_BASE;
        info.duration = core::RationalTime(fmtCtx->duration, core::Rational(1, AV_TIME_BASE));
    }

    for (unsigned int i = 0; i < fmtCtx->nb_streams; ++i) {
        AVStream* stream = fmtCtx->streams[i];
        AVCodecParameters* par = stream->codecpar;
        if (!par) continue;

        if (par->codec_type == AVMEDIA_TYPE_VIDEO && (stream->disposition & AV_DISPOSITION_ATTACHED_PIC)) continue;

        if (par->codec_type == AVMEDIA_TYPE_VIDEO) {
            VideoStreamInfo v;
            v.index = static_cast<int>(i);

            const AVCodecDescriptor* codec = avcodec_descriptor_get(par->codec_id);
            v.codecName = codec ? codec->name : "desconhecido";
            v.codecLongName = (codec && codec->long_name) ? codec->long_name : "";

            const char* pixFmtName = av_get_pix_fmt_name(static_cast<AVPixelFormat>(par->format));
            v.pixelFormat = pixFmtName ? pixFmtName : "desconhecido";

            v.width = par->width;
            v.height = par->height;
            v.rotation = streamRotation(par);
            const AVRational sampleAspect = stream->sample_aspect_ratio.num > 0
                ? stream->sample_aspect_ratio : par->sample_aspect_ratio;
            displayDimensions(v.width, v.height, sampleAspect, v.rotation, v.displayWidth, v.displayHeight);
            v.bitRate = par->bit_rate;

            if (stream->avg_frame_rate.den != 0 && stream->avg_frame_rate.num != 0) {
                v.fps = core::Rational(stream->avg_frame_rate.num, stream->avg_frame_rate.den);
            } else if (stream->r_frame_rate.den != 0 && stream->r_frame_rate.num != 0) {
                v.fps = core::Rational(stream->r_frame_rate.num, stream->r_frame_rate.den);
            } else {
                v.fps = core::Rational(30, 1);
            }

            if (stream->time_base.den != 0 && stream->time_base.num != 0) {
                v.timeBase = core::Rational(stream->time_base.num, stream->time_base.den);
            } else {
                v.timeBase = core::Rational(1, 1000);
            }

            v.colorRange = colorRangeToString(par->color_range);
            v.colorPrimaries = colorPrimariesToString(par->color_primaries);
            v.colorTransfer = colorTransferToString(par->color_trc);
            v.colorMatrix = colorSpaceToString(par->color_space);

            if (stream->duration != AV_NOPTS_VALUE) {
                v.duration = core::RationalTime(stream->duration, v.timeBase);
            } else {
                v.duration = info.duration;
            }

            if (stream->avg_frame_rate.den != 0 && stream->avg_frame_rate.num != 0 &&
                stream->r_frame_rate.den != 0 && stream->r_frame_rate.num != 0) {
                double avg = static_cast<double>(stream->avg_frame_rate.num) / stream->avg_frame_rate.den;
                double r = static_cast<double>(stream->r_frame_rate.num) / stream->r_frame_rate.den;
                v.isVfr = (std::fabs(avg - r) > 0.05);
            }

            info.videoStreams.push_back(std::move(v));
        } else if (par->codec_type == AVMEDIA_TYPE_AUDIO) {
            AudioStreamInfo a;
            a.index = static_cast<int>(i);

            const AVCodec* codec = avcodec_find_decoder(par->codec_id);
            a.codecName = codec ? codec->name : "desconhecido";
            a.codecLongName = (codec && codec->long_name) ? codec->long_name : "";

            a.sampleRate = par->sample_rate;
            a.bitRate = par->bit_rate;

            a.channels = par->ch_layout.nb_channels;
            char layoutBuf[128]{};
            if (av_channel_layout_describe(&par->ch_layout, layoutBuf, sizeof(layoutBuf)) < 0) {
                a.channelLayout = "desconhecido";
            } else {
                a.channelLayout = layoutBuf;
            }

            if (stream->time_base.den != 0 && stream->time_base.num != 0) {
                a.timeBase = core::Rational(stream->time_base.num, stream->time_base.den);
            } else {
                a.timeBase = core::Rational(1, a.sampleRate > 0 ? a.sampleRate : 48000);
            }

            if (stream->duration != AV_NOPTS_VALUE) {
                a.duration = core::RationalTime(stream->duration, a.timeBase);
            } else {
                a.duration = info.duration;
            }

            info.audioStreams.push_back(std::move(a));
        }
    }

    return core::Result<MediaInfo>::ok(std::move(info));
}

}
