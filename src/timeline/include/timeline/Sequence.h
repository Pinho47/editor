// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "timeline/Track.h"
#include <string>
#include <vector>

namespace editor::timeline {

struct Sequence {
    std::string id;
    std::string name{"Sequencia Principal"};
    int width{1920};
    int height{1080};
    core::Rational fps{30, 1};
    core::Rational timeBase{1, 30};
    int defaultBitrateMbps{50};

    std::vector<Track> tracks;

    [[nodiscard]] core::RationalTime totalDuration() const {
        core::RationalTime maxEnd(0, timeBase);
        for (const auto& track : tracks) {
            for (const auto& clip : track.clips) {
                auto end = clip.timelineEnd();
                if (end > maxEnd) {
                    maxEnd = end;
                }
            }
        }
        return maxEnd;
    }
};

}
