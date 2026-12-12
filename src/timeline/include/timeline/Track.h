// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "timeline/ClipInstance.h"
#include <string>
#include <vector>

namespace editor::timeline {

enum class TrackType {
    Video,
    Audio
};

struct Track {
    std::string id;
    std::string name;
    TrackType type{TrackType::Video};
    bool muted{false};
    bool locked{false};
    double volume{1.0};

    std::vector<ClipInstance> clips;

    [[nodiscard]] const ClipInstance* findClipAt(const core::RationalTime& time) const {
        for (const auto& clip : clips) {
            if (clip.contains(time)) {
                return &clip;
            }
        }
        return nullptr;
    }
};

}
