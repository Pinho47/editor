// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "export/ExportSettings.h"
#include "core/Result.h"
#include <filesystem>
#include <vector>
#include <string>
#include <cstdint>

struct AVFormatContext;
struct AVCodecContext;
struct AVStream;
struct AVFrame;
struct AVPacket;
struct SwsContext;
struct AVBufferRef;

namespace editor::exporter {

class ExportPipeline {
public:
    ExportPipeline();
    ~ExportPipeline();

    ExportPipeline(const ExportPipeline&) = delete;
    ExportPipeline& operator=(const ExportPipeline&) = delete;

    core::Result<void> initialize(const ExportSettings& settings, AVBufferRef* hardwareFrames = nullptr);
    core::Result<void> encodeVideoFrame(const uint8_t* rgbaBuffer, int width, int height, int64_t frameIndex);
    core::Result<void> encodeNativeVideoFrame(const AVFrame* frame, int64_t frameIndex);
    core::Result<void> encodeDownloadedVideoFrame(const AVFrame* gpuFrame, int64_t frameIndex);
    [[nodiscard]] bool acceptsNativeFrames() const { return m_hardwareFrames != nullptr; }
     
     
     
    core::Result<void> encodeAudioSamples(const int16_t* stereoInterleaved, int numSamples);
    core::Result<void> finalize();
    void abort() noexcept;

    [[nodiscard]] std::string usedEncoderName() const { return m_usedEncoderName; }
    [[nodiscard]] std::string usedAudioEncoderName() const { return m_usedAudioEncoderName; }
    [[nodiscard]] bool hasAudio() const { return m_audioCodecCtx != nullptr; }
    [[nodiscard]] bool videoEncoderUnavailable() const { return m_videoEncoderUnavailable; }

private:
    void cleanup();
    core::Result<void> drainVideoPackets();
    core::Result<void> drainAudioPackets();
    core::Result<void> flushAudioFifo(bool isFinal);
    core::Result<void> encodeOneAudioFrame(const int16_t* stereoInterleaved, int numSamples);

    ExportSettings m_settings;
    AVFormatContext* m_outFmtCtx{nullptr};
    AVCodecContext* m_videoCodecCtx{nullptr};
    AVStream* m_videoStream{nullptr};
    AVFrame* m_yuvFrame{nullptr};
    AVPacket* m_pkt{nullptr};
    SwsContext* m_swsCtx{nullptr};
    SwsContext* m_downloadSwsCtx{nullptr};
    AVFrame* m_downloadFrame{nullptr};
    AVBufferRef* m_hardwareFrames{nullptr};

    AVCodecContext* m_audioCodecCtx{nullptr};
    AVStream* m_audioStream{nullptr};
    AVFrame* m_audioFrame{nullptr};
    AVPacket* m_audioPkt{nullptr};
    std::vector<int16_t> m_audioFifo;
    int64_t m_audioNextPts{0};

    std::string m_usedEncoderName;
    std::string m_usedAudioEncoderName;
    bool m_headerWritten{false};
    bool m_finalized{false};
    bool m_videoEncoderUnavailable{false};
};

}
