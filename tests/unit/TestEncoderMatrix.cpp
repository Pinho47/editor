// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "export/ExportPipeline.h"
#include "hardware/EncoderCapabilities.h"
#include "media/DecodeSession.h"
#include "media/MediaProbe.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/ffversion.h>
#include <libavutil/version.h>
}

#define TEST_ASSERT(expr) \
    do { \
        if (!(expr)) { \
            std::cerr << "Falha na asserção na linha " << __LINE__ << ": " #expr "\n"; \
            return false; \
        } \
    } while (0)

namespace {

using editor::exporter::ExportPipeline;
using editor::exporter::ExportSettings;
using editor::hardware::EncoderBackend;
using editor::hardware::EncoderCapability;
using editor::media::MediaProbe;

struct TempFileCleanup {
    std::filesystem::path path;
    ~TempFileCleanup() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

const char* codecName(editor::hardware::VideoCodecKind codec) {
    switch (codec) {
    case editor::hardware::VideoCodecKind::H264: return "h264";
    case editor::hardware::VideoCodecKind::HEVC: return "hevc";
    case editor::hardware::VideoCodecKind::AV1: return "av1";
    default: return "unknown";
    }
}

const char* preferenceName(EncoderBackend backend) {
    switch (backend) {
    case EncoderBackend::NvidiaNvenc: return "nvidia";
    case EncoderBackend::AmdAmf: return "amd";
    case EncoderBackend::IntelQsv: return "intel";
    default: return "software";
    }
}

bool encodeAndVerify(const std::string& codec, const std::string& preference,
                     const std::string& expectedEncoderFragment,
                     int width = 640, int height = 360, int frameCount = 30) {
    namespace fs = std::filesystem;
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path output = fs::temp_directory_path() /
        ("editor_encoder_" + codec + "_" + preference + "_" + std::to_string(unique) + ".mp4");
    TempFileCleanup cleanup{output};

    ExportSettings settings;
    settings.outputPath = output.string();
    settings.width = width;
    settings.height = height;
    settings.fps = editor::core::Rational(30, 1);
    settings.bitrateMbps = 2;
    settings.videoCodec = codec;
    settings.encoderPreference = preference;
    settings.preferHardware = preference != "software";
    settings.enableAudio = false;

    ExportPipeline pipeline;
    const auto init = pipeline.initialize(settings);
    if (!init.isOk()) {
        std::cerr << "[EncoderMatrix] Falha ao abrir " << codec << "/" << preference
                  << ": " << init.error() << "\n";
        return false;
    }
    const std::string used = pipeline.usedEncoderName();
    std::cout << "[EncoderMatrix] " << codec << " / " << preference << " -> " << used << "\n";
    if (!expectedEncoderFragment.empty() && used.find(expectedEncoderFragment) == std::string::npos) {
        std::cerr << "[EncoderMatrix] Encoder usado não corresponde ao backend disponível.\n";
        pipeline.finalize();
        return false;
    }

    std::vector<uint8_t> rgba(static_cast<size_t>(settings.width) * settings.height * 4);
    for (int frame = 0; frame < frameCount; ++frame) {
        for (int y = 0; y < settings.height; ++y) {
            for (int x = 0; x < settings.width; ++x) {
                const size_t offset = (static_cast<size_t>(y) * settings.width + x) * 4;
                rgba[offset + 0] = static_cast<uint8_t>((x + frame * 3) & 0xff);
                rgba[offset + 1] = static_cast<uint8_t>((y + frame * 5) & 0xff);
                rgba[offset + 2] = static_cast<uint8_t>((x + y + frame * 7) & 0xff);
                rgba[offset + 3] = 255;
            }
        }
        if (!pipeline.encodeVideoFrame(rgba.data(), settings.width, settings.height, frame).isOk()) {
            pipeline.finalize();
            return false;
        }
    }
    if (!pipeline.finalize().isOk()) return false;

    std::error_code ec;
    TEST_ASSERT(fs::exists(output, ec) && !ec);
    TEST_ASSERT(fs::file_size(output, ec) > 1024 && !ec);

    MediaProbe probe;
    const auto result = probe.probe(output);
    TEST_ASSERT(result.isOk());
    TEST_ASSERT(result.value().hasVideo());
    const auto* video = result.value().primaryVideo();
    TEST_ASSERT(video != nullptr);
    TEST_ASSERT(video->codecName == codec);
    TEST_ASSERT(video->width == settings.width);
    TEST_ASSERT(video->height == settings.height);

    editor::media::DecodeSession decoder;
    TEST_ASSERT(decoder.open(output).isOk());
    std::vector<uint8_t> decodedRgba(320 * 180 * 4);
    editor::core::RationalTime decodedPts(editor::core::RationalTime(
        0, editor::core::Rational(1, 30)));
    const auto decodedFrame = decoder.seekToExactFrameDirect(
        editor::core::RationalTime(0, editor::core::Rational(1, 30)),
        320, 180, decodedRgba.data(), 320 * 4, decodedPts);
    TEST_ASSERT(decodedFrame.isOk() && decodedFrame.value());

    return true;
}

}  

int main() {
    using namespace editor::hardware;
    EncoderCapabilityService service;
    const auto capabilities = service.queryAll();
    bool anyHardwareCodec = false;
    bool av1HardwareAvailable = false;
    bool nvidiaAv1Available = false;
    bool hasNvidiaCapability = false;
    bool hasAmdCapability = false;
    bool hasIntelCapability = false;
    bool hasHardwareH264 = false;

    const unsigned codecVersion = avcodec_version();
    std::cout << "[EncoderMatrix] FFmpeg " << FFMPEG_VERSION << " (libavcodec "
              << AV_VERSION_MAJOR(codecVersion) << "."
              << AV_VERSION_MINOR(codecVersion) << "."
              << AV_VERSION_MICRO(codecVersion) << ")\n";
    const std::string ffmpegConfig = avcodec_configuration();
    const bool qsvUsesOneVpl = ffmpegConfig.find("--enable-libvpl") != std::string::npos;
    const bool qsvUsesMediaSdk = ffmpegConfig.find("--enable-libmfx") != std::string::npos;
    std::cout << "[EncoderMatrix] Intel QSV build config: oneVPL="
              << (qsvUsesOneVpl ? "sim" : "nao") << ", Media SDK/libmfx="
              << (qsvUsesMediaSdk ? "sim" : "nao") << "\n";
    std::cout << "[EncoderMatrix] Resultados da sonda local de encoders:\n";
    for (const auto& capability : capabilities) {
        if (capability.available && !capability.unavailableReason.empty()) {
            std::cerr << "[EncoderMatrix] Um encoder disponivel veio com motivo de falha.\n";
            return 1;
        }
        if (!capability.available && capability.unavailableReason.empty()) {
            std::cerr << "[EncoderMatrix] Encoder indisponivel sem diagnostico: "
                      << capability.displayName << "\n";
            return 1;
        }
        hasNvidiaCapability |= capability.backend == EncoderBackend::NvidiaNvenc;
        hasAmdCapability |= capability.backend == EncoderBackend::AmdAmf;
        hasIntelCapability |= capability.backend == EncoderBackend::IntelQsv;
        if (!capability.available) {
            if (capability.backend != EncoderBackend::Software
                && capability.unavailableReason.find("driver") == std::string::npos
                && capability.unavailableReason.find("oneVPL") == std::string::npos) {
                std::cerr << "[EncoderMatrix] Falha de hardware sem orientacao por fabricante: "
                          << capability.displayName << "\n";
                return 1;
            }
            std::cout << "  [indisponivel] " << capability.displayName << ": "
                      << capability.unavailableReason << "\n";
            continue;
        }
        if (capability.backend == EncoderBackend::Software) continue;
        anyHardwareCodec = true;
        if (capability.codec == VideoCodecKind::H264) hasHardwareH264 = true;
        if (capability.codec == VideoCodecKind::AV1) av1HardwareAvailable = true;
        if (capability.codec == VideoCodecKind::AV1
            && capability.backend == EncoderBackend::NvidiaNvenc) nvidiaAv1Available = true;
        std::cout << "  " << capability.displayName << "\n";
        if (!encodeAndVerify(codecName(capability.codec), preferenceName(capability.backend),
                             EncoderCapabilityService::backendDisplayName(capability.backend))) {
            return 1;
        }
    }

     
     
     
    if (hasHardwareH264
        && !encodeAndVerify("h264", "auto", "", 3840, 2160, 2)) {
        return 1;
    }

    if (!hasNvidiaCapability || !hasAmdCapability || !hasIntelCapability) {
        std::cerr << "[EncoderMatrix] A consulta de capacidades não enumerou os três backends de hardware.\n";
        return 1;
    }

    if (!nvidiaAv1Available) {
        ExportSettings settings;
        settings.outputPath = (std::filesystem::temp_directory_path() / "editor_nvenc_av1_unavailable.mp4").string();
        settings.width = 640;
        settings.height = 360;
        settings.videoCodec = "av1";
        settings.encoderPreference = "nvidia";
        settings.preferHardware = true;
        settings.enableAudio = false;
        ExportPipeline pipeline;
        if (pipeline.initialize(settings).isOk()) {
            std::cerr << "[EncoderMatrix] Encoder NVIDIA AV1 indisponivel caiu em outro encoder.\n";
            pipeline.finalize();
            return 1;
        }
        std::cout << "[EncoderMatrix] Preferencia NVIDIA AV1 indisponivel falhou sem fallback: OK\n";
        if (!pipeline.videoEncoderUnavailable()) {
            std::cerr << "[EncoderMatrix] Missing typed video encoder failure.\n";
            return 1;
        }
    }

    if (!av1HardwareAvailable) {
        const bool av1SoftwareAvailable = std::any_of(capabilities.begin(), capabilities.end(),
            [](const EncoderCapability& capability) {
                return capability.codec == VideoCodecKind::AV1
                    && capability.backend == EncoderBackend::Software
                    && capability.available;
            });
        if (av1SoftwareAvailable && !encodeAndVerify("av1", "software", "Software")) return 1;
        if (!av1SoftwareAvailable) {
            std::cout << "[EncoderMatrix] AV1 não está disponível neste build; ignorado.\n";
        }
    }

    if (!anyHardwareCodec) {
        std::cout << "[EncoderMatrix] Nenhum encoder de hardware abriu neste equipamento.\n";
    }
    std::cout << "[EncoderMatrix] Teste concluído com saídas MP4 reabertas e inspecionadas.\n";
    return 0;
}
