// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "media/AudioPlayer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace editor::media {

inline int16_t softLimitSample(int64_t value) {
    constexpr double knee = 26000.0;
    constexpr double ceiling = 32767.0;
    const double magnitude = std::abs(static_cast<double>(value));
    if (magnitude <= knee) return static_cast<int16_t>(value);
    const double compressed = knee + (ceiling - knee) * std::tanh((magnitude - knee) / (ceiling - knee));
    const long limited = std::lround(std::min(compressed, ceiling));
    return static_cast<int16_t>(value < 0 ? -limited : limited);
}

 
 
class AudioMixer {
public:
    void reset(int sampleCount);

    void addSource(const int16_t* interleavedSamples,
                   int availableSamples,
                   const AudioClipSource& source,
                   double blockStartTimelineSec,
                   int sampleRate);

    void write(int16_t* destination,
               int sampleCount,
               double masterVolume,
               bool muted) const;

private:
    std::vector<int64_t> m_left;
    std::vector<int64_t> m_right;
};

}  
