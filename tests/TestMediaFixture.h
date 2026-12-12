// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "export/ExportPipeline.h"

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <vector>

namespace test_support {

inline std::filesystem::path ensureVideoFixture() {
    namespace fs = std::filesystem;
    const fs::path output = fs::temp_directory_path() / "editor_test_media_12s.mp4";
    std::error_code ec;
    if (fs::exists(output, ec) && !ec && fs::file_size(output, ec) > 1024 && !ec) {
        return output;
    }

    editor::exporter::ExportSettings settings;
    settings.outputPath = output.string();
    settings.width = 320;
    settings.height = 180;
    settings.fps = editor::core::Rational(30, 1);
    settings.bitrateMbps = 1;
    settings.videoCodec = "h264";
    settings.encoderPreference = "auto";
    settings.preferHardware = true;
    settings.enableAudio = false;

    editor::exporter::ExportPipeline pipeline;
    const auto init = pipeline.initialize(settings);
    if (!init.isOk()) {
        std::cerr << "[Fixture] Falha ao inicializar encoder: " << init.error() << "\n";
        return {};
    }

    std::vector<uint8_t> rgba(static_cast<size_t>(settings.width) * settings.height * 4);
    constexpr int frameCount = 360;  
    for (int frame = 0; frame < frameCount; ++frame) {
        for (int y = 0; y < settings.height; ++y) {
            for (int x = 0; x < settings.width; ++x) {
                const size_t offset = (static_cast<size_t>(y) * settings.width + x) * 4;
                rgba[offset + 0] = static_cast<uint8_t>((x + frame) & 0xff);
                rgba[offset + 1] = static_cast<uint8_t>((y + frame * 2) & 0xff);
                rgba[offset + 2] = static_cast<uint8_t>((frame * 3) & 0xff);
                rgba[offset + 3] = 255;
            }
        }
        const auto encoded = pipeline.encodeVideoFrame(rgba.data(), settings.width, settings.height, frame);
        if (!encoded.isOk()) {
            std::cerr << "[Fixture] Falha ao codificar quadro: " << encoded.error() << "\n";
            pipeline.finalize();
            fs::remove(output, ec);
            return {};
        }
    }

    const auto finalized = pipeline.finalize();
    if (!finalized.isOk() || !fs::exists(output, ec) || ec || fs::file_size(output, ec) <= 1024 || ec) {
        std::cerr << "[Fixture] Não foi possível finalizar a mídia de teste.\n";
        fs::remove(output, ec);
        return {};
    }
    return output;
}

}  
