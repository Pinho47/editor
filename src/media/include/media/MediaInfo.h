// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "core/Rational.h"
#include "core/RationalTime.h"
#include <string>
#include <vector>
#include <cstdint>

namespace editor::media {

struct VideoStreamInfo {
    int index{0};
    std::string codecName;
    std::string codecLongName;
    std::string pixelFormat;
    int width{0};
    int height{0};
    int rotation{0};
    int displayWidth{0};
    int displayHeight{0};
    core::Rational fps;
    core::Rational timeBase;
    std::string colorPrimaries;
    std::string colorTransfer;
    std::string colorMatrix;
    std::string colorRange;
    int64_t bitRate{0};
    bool isVfr{false};
    core::RationalTime duration;
};

struct AudioStreamInfo {
    int index{0};
    std::string codecName;
    std::string codecLongName;
    int sampleRate{0};
    int channels{0};
    std::string channelLayout;
    int64_t bitRate{0};
    core::Rational timeBase;
    core::RationalTime duration;
};

struct MediaInfo {
    std::string filePath;
    std::string formatName;
    std::string formatLongName;
    int64_t fileSizeBytes{0};
    double durationSeconds{0.0};
    core::RationalTime duration;

    std::vector<VideoStreamInfo> videoStreams;
    std::vector<AudioStreamInfo> audioStreams;

    [[nodiscard]] bool hasVideo() const noexcept { return !videoStreams.empty(); }
    [[nodiscard]] bool hasAudio() const noexcept { return !audioStreams.empty(); }

    [[nodiscard]] const VideoStreamInfo* primaryVideo() const noexcept {
        return videoStreams.empty() ? nullptr : &videoStreams.front();
    }

    [[nodiscard]] const AudioStreamInfo* primaryAudio() const noexcept {
        return audioStreams.empty() ? nullptr : &audioStreams.front();
    }
};

}
