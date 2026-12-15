// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "media/AudioWaveform.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <vector>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void writeU16(std::ofstream& output, uint16_t value) {
    const char bytes[] = {
        static_cast<char>(value & 0xff),
        static_cast<char>((value >> 8) & 0xff)
    };
    output.write(bytes, sizeof(bytes));
}

void writeU32(std::ofstream& output, uint32_t value) {
    const char bytes[] = {
        static_cast<char>(value & 0xff),
        static_cast<char>((value >> 8) & 0xff),
        static_cast<char>((value >> 16) & 0xff),
        static_cast<char>((value >> 24) & 0xff)
    };
    output.write(bytes, sizeof(bytes));
}

std::filesystem::path createToneAndSilenceWave() {
    constexpr uint32_t sampleRate = 48000;
    constexpr uint16_t channels = 2;
    constexpr uint16_t bitsPerSample = 16;
    constexpr uint32_t durationSeconds = 2;
    constexpr uint32_t sampleCount = sampleRate * durationSeconds;
    constexpr uint32_t dataBytes = sampleCount * channels * sizeof(int16_t);

    std::random_device random;
    const auto path = std::filesystem::temp_directory_path()
        / ("editor_waveform_" + std::to_string(random()) + ".wav");
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) return {};

    output.write("RIFF", 4);
    writeU32(output, 36 + dataBytes);
    output.write("WAVEfmt ", 8);
    writeU32(output, 16);
    writeU16(output, 1);
    writeU16(output, channels);
    writeU32(output, sampleRate);
    writeU32(output, sampleRate * channels * (bitsPerSample / 8));
    writeU16(output, channels * (bitsPerSample / 8));
    writeU16(output, bitsPerSample);
    output.write("data", 4);
    writeU32(output, dataBytes);

    constexpr double pi = 3.14159265358979323846;
    for (uint32_t sample = 0; sample < sampleCount; ++sample) {
        const int16_t value = sample < sampleRate
            ? static_cast<int16_t>(std::sin(2.0 * pi * 440.0 * sample / sampleRate) * 16384.0)
            : 0;
        writeU16(output, static_cast<uint16_t>(value));
        writeU16(output, static_cast<uint16_t>(value));
    }
    output.close();
    return output ? path : std::filesystem::path{};
}

}  

int main() {
    try {
        const auto fixture = createToneAndSilenceWave();
        require(!fixture.empty(), "Could not create the WAV waveform fixture");

        const auto result = editor::media::analyzeAudioWaveform(fixture, 8, 2.0);
        require(result.isOk(), "Audio waveform decoder rejected a valid PCM WAV");
        const auto& peaks = result.value();
        require(peaks.size() == 8, "Waveform returned an unexpected number of bins");
        for (size_t bin = 0; bin < 4; ++bin) {
            require(peaks[bin] > 0.65f && peaks[bin] < 0.75f,
                    "Waveform did not preserve the tone peak level");
        }
        for (size_t bin = 4; bin < 8; ++bin) {
            require(peaks[bin] < 0.01f, "Waveform reported a peak in the silent section");
        }

        const auto unicodeFixture = fixture.parent_path()
            / (std::filesystem::path(u8"ação_東京_").native() + fixture.filename().native());
        std::filesystem::copy_file(fixture, unicodeFixture);
        const auto unicodeResult = editor::media::analyzeAudioWaveform(unicodeFixture, 8, 2.0);
        std::filesystem::remove(unicodeFixture);
        require(unicodeResult.isOk(), "Waveform rejected a Unicode filename");
        require(unicodeResult.value() == peaks, "Unicode path changed waveform peaks");
        std::atomic_bool cancelled{true};
        require(editor::media::analyzeAudioWaveform(fixture, 8, 2.0, &cancelled).isError(),
                "Waveform ignored cancellation");

        require(editor::media::analyzeAudioWaveform(fixture, 0, 2.0).isError(),
                "Waveform accepted a zero-bin request");
        require(editor::media::analyzeAudioWaveform(fixture, 8, 0.0).isError(),
                "Waveform accepted a zero-duration request");
        std::error_code removeError;
        std::filesystem::remove(fixture, removeError);

        std::cout << "[TestAudioWaveform] PCM peaks, silence and argument validation: OK\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "[TestAudioWaveform] " << error.what() << '\n';
        return 1;
    }
}
