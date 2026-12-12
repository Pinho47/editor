// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>

namespace test_support {

enum class AudioLoopbackStatus {
    Captured,
    NoDefaultEndpoint,
    UnsupportedPlatform,
    Failed
};

struct AudioLoopbackMeasurement {
    uint64_t capturedFrames{0};
    uint32_t sampleRate{0};
    uint16_t channels{0};
    float toneAmplitude{0.0f};
    double firstToneTimeSec{-1.0};
};

AudioLoopbackStatus captureAudioLoopback(
    std::chrono::milliseconds duration,
    double frequencyHz,
    const std::function<void()>& startPlayback,
    AudioLoopbackMeasurement& measurement,
    std::string& error);

}
