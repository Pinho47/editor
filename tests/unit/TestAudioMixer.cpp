// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "media/AudioMixer.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

editor::media::AudioClipSource source(double timelineStart,
                                      double duration,
                                      double volume = 1.0,
                                      double fadeIn = 0.0,
                                      double fadeOut = 0.0) {
    editor::media::AudioClipSource result;
    result.timelineStartSec = timelineStart;
    result.durationSec = duration;
    result.volume = volume;
    result.fadeInSec = fadeIn;
    result.fadeOutSec = fadeOut;
    return result;
}

void testFadeEnvelope() {
    constexpr std::array<int16_t, 8> pcm = {
        1000, -1000, 1000, -1000, 1000, -1000, 1000, -1000
    };
    std::array<int16_t, 8> output{};
    editor::media::AudioMixer mixer;
    mixer.reset(4);
    mixer.addSource(pcm.data(), 4, source(0.0, 4.0, 1.0, 2.0, 2.0), 0.0, 1);
    mixer.write(output.data(), 4, 1.0, false);

    constexpr std::array<int16_t, 8> expected = {
        0, 0, 500, -500, 1000, -1000, 500, -500
    };
    require(output == expected, "Audio fade-in/fade-out envelope is incorrect");
}

void testOverlappingSourcesAndSaturation() {
    constexpr std::array<int16_t, 8> pcm = {
        20000, -20000, 20000, -20000, 20000, -20000, 20000, -20000
    };
    std::array<int16_t, 8> output{};
    editor::media::AudioMixer mixer;
    mixer.reset(4);
    const auto fullVolume = source(0.0, 4.0);
    mixer.addSource(pcm.data(), 4, fullVolume, 0.0, 1);
    mixer.addSource(pcm.data(), 4, fullVolume, 0.0, 1);
    mixer.write(output.data(), 4, 0.5, false);

    constexpr std::array<int16_t, 8> expected = {
        20000, -20000, 20000, -20000, 20000, -20000, 20000, -20000
    };
    require(output == expected, "Overlapping audio sources or master gain are incorrect");

    mixer.write(output.data(), 4, 2.0, false);
    require(output[0] > 32000 && output[0] <= 32767 && output[1] < -32000 && output[1] >= -32768,
            "Audio mix did not saturate safely at the PCM limits");
    require(editor::media::softLimitSample(12000) == 12000 && editor::media::softLimitSample(-12000) == -12000,
            "Soft limiter changed a signal below the knee");
}

void testCrossfadeEnvelope() {
    constexpr std::array<int16_t, 4> pcm = {1000, 1000, 1000, 1000};
    std::array<int16_t, 4> output{};
    auto outgoing = source(0.0, 4.0);
    outgoing.transitionOutSec = 2.0;
    auto incoming = source(2.0, 4.0);
    incoming.transitionInSec = 2.0;

    editor::media::AudioMixer mixer;
    mixer.reset(2);
    mixer.addSource(pcm.data(), 2, outgoing, 2.0, 1);
    mixer.addSource(pcm.data(), 2, incoming, 2.0, 1);
    mixer.write(output.data(), 2, 1.0, false);

    require(output == std::array<int16_t, 4>{1000, 1000, 1000, 1000},
            "Crossfade did not preserve a linear combined gain through the overlap");
}

void testChainedCrossfadeEnvelope() {
    constexpr std::array<int16_t, 2> pcm = {1000, -1000};
    std::array<int16_t, 2> output{};

    auto first = source(0.0, 3.0);
    first.transitionOutSec = 0.5;
    auto middle = source(2.5, 3.0);
    middle.transitionInSec = 0.5;
    middle.transitionOutSec = 0.5;
    auto last = source(5.0, 3.0);
    last.transitionInSec = 0.5;

    editor::media::AudioMixer mixer;
    mixer.reset(1);
    mixer.addSource(pcm.data(), 1, first, 2.75, 1);
    mixer.addSource(pcm.data(), 1, middle, 2.75, 1);
    mixer.addSource(pcm.data(), 1, last, 2.75, 1);
    mixer.write(output.data(), 1, 1.0, false);
    require(output == std::array<int16_t, 2>{1000, -1000},
            "First chained audio dissolve did not keep constant combined gain");

    mixer.reset(1);
    mixer.addSource(pcm.data(), 1, first, 5.25, 1);
    mixer.addSource(pcm.data(), 1, middle, 5.25, 1);
    mixer.addSource(pcm.data(), 1, last, 5.25, 1);
    mixer.write(output.data(), 1, 1.0, false);
    require(output == std::array<int16_t, 2>{1000, -1000},
            "Second chained audio dissolve did not keep constant combined gain");
}

void testTimelineClipBoundsAndShortReads() {
    constexpr std::array<int16_t, 12> pcm = {
        1000, 1000, 1000, 1000, 1000, 1000,
        1000, 1000, 1000, 1000, 1000, 1000
    };
    std::array<int16_t, 12> output{};
    editor::media::AudioMixer mixer;
    mixer.reset(6);
    mixer.addSource(pcm.data(), 6, source(2.0, 1.0), 0.0, 1);
    mixer.write(output.data(), 6, 1.0, false);

    constexpr std::array<int16_t, 12> expected = {
        0, 0, 0, 0, 1000, 1000, 0, 0, 0, 0, 0, 0
    };
    require(output == expected, "Audio outside the clip's timeline bounds was not silent");

    mixer.reset(6);
    mixer.addSource(pcm.data(), 2, source(0.0, 6.0), 0.0, 1);
    mixer.write(output.data(), 6, 1.0, false);
    require(output[0] == 1000 && output[2] == 1000
                && output[4] == 0 && output[10] == 0,
            "Short decoded audio blocks did not leave the remaining output silent");
}

void testMuteAndMasterClamping() {
    constexpr std::array<int16_t, 4> pcm = {1234, -1234, 5678, -5678};
    std::array<int16_t, 4> output{};
    editor::media::AudioMixer mixer;
    mixer.reset(2);
    mixer.addSource(pcm.data(), 2, source(0.0, 2.0), 0.0, 1);
    mixer.write(output.data(), 2, 1.0, true);
    require(output == std::array<int16_t, 4>{0, 0, 0, 0}, "Muted audio output was not silent");

    mixer.write(output.data(), 2, -1.0, false);
    require(output == std::array<int16_t, 4>{0, 0, 0, 0}, "Negative master gain was not clamped");
}

}  

int main() {
    try {
        testFadeEnvelope();
        testOverlappingSourcesAndSaturation();
        testCrossfadeEnvelope();
        testChainedCrossfadeEnvelope();
        testTimelineClipBoundsAndShortReads();
        testMuteAndMasterClamping();
        std::cout << "[TestAudioMixer] fades, chained dissolves, overlap, clipping, bounds and mute: OK\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "[TestAudioMixer] " << error.what() << '\n';
        return 1;
    }
}
