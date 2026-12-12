// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "core/Result.h"
#include "core/RationalTime.h"
#include <filesystem>
#include <functional>
#include <vector>
#include <memory>
#include <cstdint>

struct AVFormatContext;
struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

struct AVBufferRef;
extern "C" {
#include <libavutil/rational.h>
}

namespace editor::media {

class DecodeSession {
public:
    using DecodedFrameObserver = std::function<void(const core::RationalTime&, const uint8_t*,
                                                    int, int, int)>;

    DecodeSession();
    ~DecodeSession();

    DecodeSession(const DecodeSession&) = delete;
    DecodeSession& operator=(const DecodeSession&) = delete;

    DecodeSession(DecodeSession&&) noexcept;
    DecodeSession& operator=(DecodeSession&&) noexcept;

    core::Result<void> open(const std::filesystem::path& filePath, AVBufferRef* sharedDevice = nullptr, bool allowHardware = true);
    void close();

    [[nodiscard]] bool isOpen() const noexcept;
     
     
    [[nodiscard]] bool isHardwareAccelerated() const noexcept;
    [[nodiscard]] int videoWidth() const noexcept;
    [[nodiscard]] int videoHeight() const noexcept;
    [[nodiscard]] core::Rational timeBase() const noexcept;
    [[nodiscard]] core::RationalTime duration() const noexcept;
    [[nodiscard]] core::RationalTime currentPts() const noexcept;
    [[nodiscard]] double videoStartSeconds() const noexcept;
    [[nodiscard]] int rotationDegrees() const noexcept;
    [[nodiscard]] int displayWidth() const noexcept;
    [[nodiscard]] int displayHeight() const noexcept;
    core::Result<bool> readNextNativeFrame(AVFrame* output, core::RationalTime& outPts);

    core::Result<void> seek(const core::RationalTime& time);
    core::Result<bool> seekToExactFrame(const core::RationalTime& targetTime, int outWidth, int outHeight, std::vector<uint8_t>& outRgba, core::RationalTime& outPts);
    core::Result<bool> readNextVideoFrame(int outWidth, int outHeight, std::vector<uint8_t>& outRgba, core::RationalTime& outPts);

    core::Result<bool> seekToExactFrameDirect(const core::RationalTime& targetTime, int outWidth, int outHeight,
                                             uint8_t* outRgba, int linesize, core::RationalTime& outPts);
    core::Result<bool> seekToExactFrameDirect(const core::RationalTime& targetTime, int outWidth, int outHeight,
                                             uint8_t* outRgba, int linesize, core::RationalTime& outPts,
                                             std::function<bool()> shouldCancel);
     
     
    core::Result<bool> seekToExactFrameDirect(const core::RationalTime& targetTime, int outWidth, int outHeight,
                                             uint8_t* outRgba, int linesize, core::RationalTime& outPts,
                                             std::function<bool()> shouldCancel,
                                             DecodedFrameObserver frameObserver);
    core::Result<bool> readNextVideoFrameDirect(int outWidth, int outHeight, uint8_t* outRgba, int linesize, core::RationalTime& outPts);

private:
    core::Result<void> scaleFrameToRgba(AVFrame* frame, int outWidth, int outHeight,
                                       uint8_t* outRgba, int linesize);

    AVFormatContext* m_fmtCtx{nullptr};
    AVCodecContext* m_codecCtx{nullptr};
    AVFrame* m_avFrame{nullptr};
    AVFrame* m_rgbaFrame{nullptr};
    AVFrame* m_swFrame{nullptr};
    AVPacket* m_pkt{nullptr};
    SwsContext* m_swsCtx{nullptr};
    AVBufferRef* m_hwDeviceCtx{nullptr};

    int m_videoStreamIndex{-1};
    int m_lastSwsWidth{0};
    int m_lastSwsHeight{0};
    int m_lastSrcPixFmt{-1};
    int m_lastColorspace{-1},m_lastColorRange{-1};
    int m_hwType{-1};
    std::unique_ptr<int> m_hwTypeHeap;
    bool m_hasHwAccel{false};
    bool m_allowHw{true};
    core::Rational m_timeBase{1, 1000};
    core::RationalTime m_duration;
    core::RationalTime m_currentPts{0, core::Rational(1, 1000)};
    int64_t m_startTicks{0};
    bool m_packetPending{false};
    int m_rotation{0};
    double m_halfFrameSeconds{0.0083};
    AVRational m_sampleAspect{0, 1};
    std::vector<uint8_t> m_rotationBuffer;
    SwsContext* m_hdrSwsCtx{nullptr};
    std::vector<uint16_t> m_hdrBuffer;
};

}
