// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "core/Rational.h"
#include "core/RationalTime.h"
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace editor::timeline {

inline bool isStillImagePath(std::string_view path) {
    const auto dot = path.rfind('.');
    if (dot == std::string_view::npos) return false;
    std::string ext(path.substr(dot + 1));
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "bmp"
        || ext == "webp" || ext == "gif" || ext == "tif" || ext == "tiff";
}

struct MediaAsset {
    bool operator==(const MediaAsset&) const = default;
    std::string id;
    std::string filePath;
    std::string fileName;
    core::RationalTime duration;
    bool hasVideo{false};
    bool hasAudio{false};
    int width{0};
    int height{0};
    core::Rational fps;
    std::string videoCodec;
    std::string audioCodec;
    int sampleRate{0};
    int audioChannels{0};
};

}
