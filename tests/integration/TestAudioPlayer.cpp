// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "media/AudioPlayer.h"
#include "AudioLoopbackProbe.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <thread>
#include <atomic>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void appendU16(QByteArray& bytes, uint16_t value) {
    bytes.append(static_cast<char>(value & 0xff));
    bytes.append(static_cast<char>((value >> 8) & 0xff));
}

void appendU32(QByteArray& bytes, uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        bytes.append(static_cast<char>((value >> shift) & 0xff));
    }
}

QString createSilentWaveFile() {
    constexpr uint32_t sampleRate = 48000;
    constexpr uint16_t channels = 2;
    constexpr uint16_t bitsPerSample = 16;
    constexpr uint32_t durationSec = 3;
    constexpr uint32_t dataBytes = sampleRate * channels * (bitsPerSample / 8) * durationSec;

    QByteArray fileBytes;
    fileBytes.reserve(static_cast<int>(44 + dataBytes));
    fileBytes.append("RIFF", 4);
    appendU32(fileBytes, 36 + dataBytes);
    fileBytes.append("WAVEfmt ", 8);
    appendU32(fileBytes, 16);
    appendU16(fileBytes, 1);  
    appendU16(fileBytes, channels);
    appendU32(fileBytes, sampleRate);
    appendU32(fileBytes, sampleRate * channels * (bitsPerSample / 8));
    appendU16(fileBytes, channels * (bitsPerSample / 8));
    appendU16(fileBytes, bitsPerSample);
    fileBytes.append("data", 4);
    appendU32(fileBytes, dataBytes);
    fileBytes.append(QByteArray(static_cast<int>(dataBytes), '\0'));

    static QTemporaryDir directory;
    if (!directory.isValid()) return {};
    const QString path = directory.filePath(QStringLiteral("silent-playback.wav"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(fileBytes) != fileBytes.size()) return {};
    file.close();
    return path;
}

QString createToneWaveFile() {
    constexpr uint32_t sampleRate = 48000;
    constexpr uint16_t channels = 2;
    constexpr uint16_t bitsPerSample = 16;
    constexpr uint32_t durationSec = 2;
    constexpr uint32_t sampleCount = sampleRate * durationSec;
    constexpr uint32_t dataBytes = sampleCount * channels * (bitsPerSample / 8);

    QByteArray fileBytes;
    fileBytes.reserve(static_cast<int>(44 + dataBytes));
    fileBytes.append("RIFF", 4);
    appendU32(fileBytes, 36 + dataBytes);
    fileBytes.append("WAVEfmt ", 8);
    appendU32(fileBytes, 16);
    appendU16(fileBytes, 1);  
    appendU16(fileBytes, channels);
    appendU32(fileBytes, sampleRate);
    appendU32(fileBytes, sampleRate * channels * (bitsPerSample / 8));
    appendU16(fileBytes, channels * (bitsPerSample / 8));
    appendU16(fileBytes, bitsPerSample);
    fileBytes.append("data", 4);
    appendU32(fileBytes, dataBytes);

    constexpr double frequencyHz = 440.0;
    constexpr double amplitude = 0.25;
    for (uint32_t i = 0; i < sampleCount; ++i) {
        const double phase = 6.28318530717958647692 * frequencyHz * i / sampleRate;
        const auto sample = static_cast<int16_t>(std::sin(phase) * amplitude * 32767.0);
        appendU16(fileBytes, static_cast<uint16_t>(sample));
        appendU16(fileBytes, static_cast<uint16_t>(sample));
    }

    static QTemporaryDir directory;
    if (!directory.isValid()) return {};
    const QString path = directory.filePath(QStringLiteral("tone-loopback.wav"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(fileBytes) != fileBytes.size()) return {};
    file.close();
    return path;
}



bool waitUntil(const std::function<bool()>& predicate, int timeoutMs) {
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < timeoutMs) {
        QThread::msleep(5);
    }
    return predicate();
}

}  

int main() {
    try {
        const QString wavePath = createSilentWaveFile();
        require(!wavePath.isEmpty(), "Could not create a silent WAV fixture");
        const QString tonePath = createToneWaveFile();
        require(!tonePath.isEmpty(), "Could not create a tone WAV fixture");

        editor::media::AudioPlayer player;
        player.setMasterVolume(1.5);
        require(std::abs(player.masterVolume() - 1.0) < 1e-9,
                "Master volume was not clamped at its upper bound");
        player.setMasterVolume(-0.5);
        require(std::abs(player.masterVolume()) < 1e-9,
                "Master volume was not clamped at zero");
        player.setMasterVolume(0.35);
        player.setMuted(true);
        require(player.isMuted(), "Audio mute state was not retained");
        player.setMuted(false);

        player.playClip(wavePath.toStdString(),
                        0.25, 1.8,
                        0.2, 0.25,
                        0.0, 0.7,
                        0.3);
        require(waitUntil([&] { return player.isPlaying(); }, 5000),
                "AudioPlayer did not open and start the silent WAV source");
        const double startedAt = player.currentPlaybackTimeSec();
        require(startedAt >= 0.2 && startedAt < 0.8,
                "AudioPlayer started at the wrong timeline position");
        QThread::msleep(120);
        const double afterPlayback = player.currentPlaybackTimeSec();
        require(afterPlayback > startedAt + 0.03,
                "Audio playback clock did not advance while playing");

        player.seek(0.9);
        require(waitUntil([&] {
            return player.isPlaying() && player.currentPlaybackTimeSec() >= 0.85;
        }, 1000), "Seeking active audio did not resume at the requested timeline position");

        player.pause();
        require(!player.isPlaying(), "Pause did not stop audio playback");
        const double pausedAt = player.currentPlaybackTimeSec();
        QThread::msleep(100);
        require(std::abs(player.currentPlaybackTimeSec() - pausedAt) < 0.03,
                "Audio timeline clock advanced after pause");

        player.seek(1.1);
        require(std::abs(player.currentPlaybackTimeSec() - 1.1) < 0.03,
                "Seek while paused did not update the audio timeline position");

        editor::media::AudioClipSource first;
        first.filePath = wavePath.toStdString();
        first.sourceStartSec = 0.0;
        first.durationSec = 1.5;
        first.timelineStartSec = 0.0;
        first.volume = 0.5;
        editor::media::AudioClipSource second = first;
        second.timelineStartSec = 0.2;
        second.volume = 0.25;
        player.playClips({first, second}, 0.4);
        require(waitUntil([&] { return player.isPlaying(); }, 5000),
                "AudioPlayer did not start multiple mixed sources");
        player.stop();
        require(!player.isPlaying(), "Stop did not stop and clear audio playback");

#ifdef _WIN32
        if (!qEnvironmentVariableIsSet("EDITOR_TEST_ALLOW_AUDIO_OUTPUT")) {
            std::cout << "[TestAudioPlayer] SKIP: set EDITOR_TEST_ALLOW_AUDIO_OUTPUT=1 to run the "
                         "WASAPI tone loopback check; silent playback checks passed.\n";
            return 77;
        }

        test_support::AudioLoopbackMeasurement measurement;
        std::string loopbackError;
        player.setMasterVolume(0.10);
        const auto loopbackStatus = test_support::captureAudioLoopback(
            std::chrono::milliseconds(1700), 440.0,
            [&] {
                player.playClip(tonePath.toStdString(),
                                0.0, 0.9,
                                0.0, 0.0,
                                0.0, 1.0,
                                0.0);
            },
            measurement, loopbackError);
        if (loopbackStatus == test_support::AudioLoopbackStatus::NoDefaultEndpoint) {
            std::cerr << "[TestAudioPlayer] SKIP: no default render endpoint (" << loopbackError << ")\n";
            return 77;
        }
        require(loopbackStatus == test_support::AudioLoopbackStatus::Captured,
                loopbackError.empty() ? "WASAPI loopback capture failed" : loopbackError.c_str());
        player.stop();
        require(measurement.capturedFrames > 0, "WASAPI loopback captured no audio frames");
        require(measurement.toneAmplitude > 0.002f,
                "WASAPI loopback did not detect the 440 Hz audio tone from AudioPlayer");
        for (bool fadeIn : {true, false}) {
            editor::media::AudioClipSource live;
            live.filePath = tonePath.toStdString();
            live.clipId = "audible-copy";
            live.durationSec = 1.6;
            live.fadeInSec = fadeIn ? 200.0 : 0.0;
            live.fadeOutSec = fadeIn ? 0.0 : 200.0;
            auto silent = live;
            silent.clipId = "silent-copy";
            silent.volume = 0;
            std::atomic<bool> clockContinuous{false};
            std::atomic<bool> updateResponsive{false};
            test_support::AudioLoopbackMeasurement liveMeasurement;
            std::jthread update;
            const auto status = test_support::captureAudioLoopback(
                std::chrono::milliseconds(1900),440.0,[&] {
                    player.playClips({silent,live},0.0);
                    update = std::jthread([&] {
                        if (!waitUntil([&] { return player.isPlaying(); },1000)) return;
                        QThread::msleep(250);
                        const double before=player.currentPlaybackTimeSec();
                        live.fadeInSec=live.fadeOutSec=0;
                        QElapsedTimer elapsed; elapsed.start();
                        player.updateEnvelopes({silent,live});
                        updateResponsive = elapsed.elapsed()<100;
                        QThread::msleep(120);
                        clockContinuous = player.isPlaying() && player.currentPlaybackTimeSec()>before+.04;
                    });
                },liveMeasurement,loopbackError);
            if (update.joinable()) update.join();
            player.stop();
            require(status==test_support::AudioLoopbackStatus::Captured,"Live fade loopback failed");
            require(liveMeasurement.toneAmplitude>.002f,"Live envelope update did not reach physical output");
            require(clockContinuous && updateResponsive,"Live envelope update restarted playback or blocked the caller");
        }
        std::cout << "[TestAudioPlayer] WASAPI loopback: " << measurement.capturedFrames << " frames at "
                  << measurement.sampleRate << " Hz, " << measurement.channels
                  << " channels, 440 Hz amplitude " << measurement.toneAmplitude
                  << ", onset " << measurement.firstToneTimeSec << " s: OK\n";
#endif

        std::cout << "[TestAudioPlayer] WAV open, playback clock, seek, pause, multi-source request and stop: OK\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "[TestAudioPlayer] " << error.what() << '\n';
        return 1;
    }
}
