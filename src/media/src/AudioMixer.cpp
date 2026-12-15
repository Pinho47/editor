// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "media/AudioMixer.h"

#include <algorithm>
#include <cmath>

namespace editor::media {

void AudioMixer::reset(int sampleCount) {
    const size_t size = static_cast<size_t>(std::max(0, sampleCount));
    m_left.assign(size, 0);
    m_right.assign(size, 0);
}

void AudioMixer::addSource(const int16_t* interleavedSamples,
                           int availableSamples,
                           const AudioClipSource& source,
                           double blockStartTimelineSec,
                           int sampleRate) {
    if (!interleavedSamples || availableSamples <= 0 || sampleRate <= 0 || m_left.empty()) return;

    const int count = std::min({availableSamples, static_cast<int>(m_left.size()),
                                static_cast<int>(m_right.size())});
    for (int index = 0; index < count; ++index) {
        const double timelineSec = blockStartTimelineSec + static_cast<double>(index) / sampleRate;
        const double elapsedInClip = timelineSec - source.timelineStartSec;
        if (elapsedInClip < 0.0 || elapsedInClip >= source.durationSec) continue;

        double fade = 1.0;
        if (source.fadeInSec > 0.001 && elapsedInClip < source.fadeInSec) {
            fade = std::clamp(elapsedInClip / source.fadeInSec, 0.0, 1.0);
        }
        const double timeRemaining = source.durationSec - elapsedInClip;
        if (source.fadeOutSec > 0.001 && timeRemaining < source.fadeOutSec) {
            fade = std::min(fade, std::clamp(timeRemaining / source.fadeOutSec, 0.0, 1.0));
        }

        double transition = 1.0;
        if (source.transitionInSec > 0.001 && elapsedInClip < source.transitionInSec) {
            transition = std::clamp(elapsedInClip / source.transitionInSec, 0.0, 1.0);
        }
        if (source.transitionOutSec > 0.001 && timeRemaining < source.transitionOutSec) {
            transition = std::min(transition,
                std::clamp(timeRemaining / source.transitionOutSec, 0.0, 1.0));
        }

        const double gain = source.volume * fade * transition;
        m_left[static_cast<size_t>(index)] += static_cast<int64_t>(interleavedSamples[index * 2] * gain);
        m_right[static_cast<size_t>(index)] += static_cast<int64_t>(interleavedSamples[index * 2 + 1] * gain);
    }
}

void AudioMixer::write(int16_t* destination,
                       int sampleCount,
                       double masterVolume,
                       bool muted) const {
    if (!destination || sampleCount <= 0) return;
    std::fill(destination, destination + static_cast<size_t>(sampleCount) * 2, 0);
    if (muted) return;

    const double master = std::clamp(masterVolume, 0.0, 1.0);
    const int count = std::min({sampleCount, static_cast<int>(m_left.size()),
                                static_cast<int>(m_right.size())});
    for (int index = 0; index < count; ++index) {
        const int64_t left = static_cast<int64_t>(m_left[static_cast<size_t>(index)] * master);
        const int64_t right = static_cast<int64_t>(m_right[static_cast<size_t>(index)] * master);
        destination[index * 2] = softLimitSample(left);
        destination[index * 2 + 1] = softLimitSample(right);
    }
}

}  
