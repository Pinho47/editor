// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "hardware/EncoderCapabilities.h"

#include <algorithm>
#include <cctype>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
}

namespace editor::hardware {

namespace {

 
 
 
std::string hardwareFailureHint(EncoderBackend backend) {
    switch (backend) {
    case EncoderBackend::NvidiaNvenc:
        return " Verifique suporte do codec na GPU NVIDIA e o driver instalado.";
    case EncoderBackend::AmdAmf:
        return " Verifique runtime AMD AMF (amfrt64.dll), GPU Radeon e driver AMD.";
    case EncoderBackend::IntelQsv:
        return " Verifique Intel oneVPL/Quick Sync, GPU Intel e driver Intel.";
    default:
        return {};
    }
}

bool canOpenEncoder(const char* ffmpegName, EncoderBackend backend,
                    std::string& unavailableReason) {
    const AVCodec* codecPtr = avcodec_find_encoder_by_name(ffmpegName);
    if (!codecPtr) {
        unavailableReason = "Este encoder não está incluído no build atual do FFmpeg.";
        return false;
    }

    AVCodecContext* ctx = avcodec_alloc_context3(codecPtr);
    if (!ctx) {
        unavailableReason = "O FFmpeg não conseguiu alocar o contexto do encoder.";
        return false;
    }

    const std::string name(ffmpegName);
    const bool hardware = name.find("_nvenc") != std::string::npos
        || name.find("_amf") != std::string::npos
        || name.find("_qsv") != std::string::npos;
    ctx->width = hardware ? 1920 : 640;
    ctx->height = hardware ? 1080 : 360;
    ctx->pix_fmt = hardware ? AV_PIX_FMT_NV12 : AV_PIX_FMT_YUV420P;
    ctx->time_base = AVRational{1, 30};
    ctx->framerate = AVRational{30, 1};
    ctx->bit_rate = 1000000;

    int ret = avcodec_open2(ctx, codecPtr, nullptr);
    avcodec_free_context(&ctx);
    if (ret < 0) {
        char error[AV_ERROR_MAX_STRING_SIZE]{};
        av_strerror(ret, error, sizeof(error));
        unavailableReason = std::string("Falha ao abrir o encoder: ") + error + "."
            + hardwareFailureHint(backend);
        return false;
    }
    unavailableReason.clear();
    return true;
}

EncoderCapability makeEntry(const char* ffmpegName, const char* display,
                            VideoCodecKind codec, EncoderBackend backend) {
    EncoderCapability cap;
    cap.encoderName = ffmpegName;
    cap.displayName = display;
    cap.codec = codec;
    cap.backend = backend;
    cap.available = canOpenEncoder(ffmpegName, backend, cap.unavailableReason);
    return cap;
}

std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

}

VideoCodecKind EncoderCapabilityService::parseCodec(const std::string& codec) {
    std::string c = toLower(codec);
    if (c == "h264" || c == "avc") return VideoCodecKind::H264;
    if (c == "hevc" || c == "h265" || c == "h.265") return VideoCodecKind::HEVC;
    if (c == "av1") return VideoCodecKind::AV1;
    return VideoCodecKind::Unknown;
}

std::string EncoderCapabilityService::codecDisplayName(VideoCodecKind codec) {
    switch (codec) {
    case VideoCodecKind::H264: return "H.264/AVC";
    case VideoCodecKind::HEVC: return "HEVC/H.265";
    case VideoCodecKind::AV1: return "AV1";
    default: return "Desconhecido";
    }
}

std::string EncoderCapabilityService::backendDisplayName(EncoderBackend backend) {
    switch (backend) {
    case EncoderBackend::NvidiaNvenc: return "NVIDIA NVENC";
    case EncoderBackend::AmdAmf: return "AMD AMF";
    case EncoderBackend::IntelQsv: return "Intel Quick Sync (QSV)";
    case EncoderBackend::Software: return "Software (CPU)";
    default: return "Desconhecido";
    }
}

std::string EncoderCapabilityService::normalizePreference(const std::string& preference) {
    std::string p = toLower(preference);
    if (p == "nvidia" || p == "nvenc") return "nvidia";
    if (p == "amd" || p == "amf") return "amd";
    if (p == "intel" || p == "qsv" || p == "vpl") return "intel";
    if (p == "software" || p == "cpu" || p == "sw") return "software";
    return "auto";
}

std::vector<EncoderCapability> EncoderCapabilityService::queryAll() const {
     
     
     
    std::vector<EncoderCapability> all;
    all.push_back(makeEntry("h264_nvenc", "NVIDIA NVENC (H.264)", VideoCodecKind::H264, EncoderBackend::NvidiaNvenc));
    all.push_back(makeEntry("hevc_nvenc", "NVIDIA NVENC (HEVC)", VideoCodecKind::HEVC, EncoderBackend::NvidiaNvenc));
    all.push_back(makeEntry("av1_nvenc", "NVIDIA NVENC (AV1)", VideoCodecKind::AV1, EncoderBackend::NvidiaNvenc));
    all.push_back(makeEntry("h264_amf", "AMD AMF (H.264)", VideoCodecKind::H264, EncoderBackend::AmdAmf));
    all.push_back(makeEntry("hevc_amf", "AMD AMF (HEVC)", VideoCodecKind::HEVC, EncoderBackend::AmdAmf));
    all.push_back(makeEntry("av1_amf", "AMD AMF (AV1)", VideoCodecKind::AV1, EncoderBackend::AmdAmf));
    all.push_back(makeEntry("h264_qsv", "Intel Quick Sync (H.264)", VideoCodecKind::H264, EncoderBackend::IntelQsv));
    all.push_back(makeEntry("hevc_qsv", "Intel Quick Sync (HEVC)", VideoCodecKind::HEVC, EncoderBackend::IntelQsv));
    all.push_back(makeEntry("av1_qsv", "Intel Quick Sync (AV1)", VideoCodecKind::AV1, EncoderBackend::IntelQsv));
    all.push_back(makeEntry("libx264", "Software x264 (H.264)", VideoCodecKind::H264, EncoderBackend::Software));
    all.push_back(makeEntry("libx265", "Software x265 (HEVC)", VideoCodecKind::HEVC, EncoderBackend::Software));
    all.push_back(makeEntry("libsvtav1", "Software SVT-AV1 (AV1)", VideoCodecKind::AV1, EncoderBackend::Software));
    all.push_back(makeEntry("libaom-av1", "Software AOM (AV1)", VideoCodecKind::AV1, EncoderBackend::Software));
    return all;
}

std::vector<EncoderCapability> EncoderCapabilityService::candidatesFor(
    const std::string& codec, const std::string& preference) const {
    VideoCodecKind kind = parseCodec(codec);
    if (kind == VideoCodecKind::Unknown) {
        kind = VideoCodecKind::H264;
    }
    std::string pref = normalizePreference(preference);
    auto all = queryAll();

    std::vector<EncoderCapability> ordered;
    auto pushBackend = [&](EncoderBackend backend) {
        for (const auto& cap : all) {
            if (cap.codec == kind && cap.backend == backend) {
                ordered.push_back(cap);
            }
        }
    };

    if (pref == "nvidia") {
        pushBackend(EncoderBackend::NvidiaNvenc);
    } else if (pref == "amd") {
        pushBackend(EncoderBackend::AmdAmf);
    } else if (pref == "intel") {
        pushBackend(EncoderBackend::IntelQsv);
    } else if (pref == "software") {
        pushBackend(EncoderBackend::Software);
    } else {
         
        pushBackend(EncoderBackend::NvidiaNvenc);
        pushBackend(EncoderBackend::AmdAmf);
        pushBackend(EncoderBackend::IntelQsv);
        pushBackend(EncoderBackend::Software);
    }

    std::vector<EncoderCapability> availableOnly;
    for (const auto& cap : ordered) {
        if (cap.available) availableOnly.push_back(cap);
    }
     
     
    if (!availableOnly.empty()) return availableOnly;
    return ordered;
}

std::optional<EncoderCapability> EncoderCapabilityService::selectBest(
    const std::string& codec, const std::string& preference) const {
    auto candidates = candidatesFor(codec, preference);
    for (const auto& cap : candidates) {
        if (cap.available) return cap;
    }
    return std::nullopt;
}

}
