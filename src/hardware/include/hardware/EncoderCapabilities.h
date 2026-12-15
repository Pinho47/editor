// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <string>
#include <vector>

namespace editor::hardware {

enum class VideoCodecKind {
    H264,
    HEVC,
    AV1,
    Unknown
};

enum class EncoderBackend {
    NvidiaNvenc,
    AmdAmf,
    IntelQsv,
    Software,
    Unknown
};

struct EncoderCapability {
    std::string encoderName;    
    std::string displayName;    
    VideoCodecKind codec{VideoCodecKind::Unknown};
    EncoderBackend backend{EncoderBackend::Unknown};
    bool available{false};
    std::string unavailableReason;
};

class EncoderCapabilityService {
public:
    EncoderCapabilityService() = default;

     
     
     
    [[nodiscard]] std::vector<EncoderCapability> queryAll() const;

     
     
     
    [[nodiscard]] std::vector<EncoderCapability> candidatesFor(
        const std::string& codec, const std::string& preference) const;

    [[nodiscard]] std::optional<EncoderCapability> selectBest(
        const std::string& codec, const std::string& preference) const;

    static VideoCodecKind parseCodec(const std::string& codec);
    static std::string codecDisplayName(VideoCodecKind codec);
    static std::string backendDisplayName(EncoderBackend backend);
    static std::string normalizePreference(const std::string& preference);
};

}
