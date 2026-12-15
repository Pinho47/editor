// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "core/RationalTime.h"
#include <string>
#include <algorithm>

namespace editor::timeline {

inline constexpr double kTextAnimationSeconds = 0.6;

struct ClipInstance {
    bool operator==(const ClipInstance&) const = default;
    std::string id;
    std::string assetId;
    std::string name;

     
     
    std::string linkId;

    core::RationalTime timelineStart;
    core::RationalTime duration;
    core::RationalTime sourceIn;

    double speed{1.0};
    double volume{1.0};
    double opacity{1.0};
    double positionX{0.0};
    double positionY{0.0};
    double scale{1.0};
    double zoomStart{1.0};
    double zoomEnd{1.0};
    int zoomEasing{1};
    int effectPreset{0};
    double vignette{0.0};
    double rotationDegrees{0.0};
    double cropLeft{0.0};
    double cropTop{0.0};
    double cropRight{0.0};
    double cropBottom{0.0};
    bool flipHorizontal{false};
    bool flipVertical{false};
    double colorExposure{0.0};
    double colorContrast{0.0};
    double colorSaturation{0.0};
    double colorTemperature{0.0};

    double fadeInSeconds{0.0};
    double fadeOutSeconds{0.0};

     
     
     
    std::string transitionFromClipId;
    std::string transitionToClipId;
    double transitionInSeconds{0.0};
    double transitionOutSeconds{0.0};

    bool isText{false};
    std::string textContent;
    int textFontSize{48};
    std::string textColor{"#FFFFFF"};
    std::string textFontFamily{"Segoe UI"};
    int textInAnimation{0};
    int textOutAnimation{0};

    [[nodiscard]] core::RationalTime timelineEnd() const {
        return timelineStart + duration;
    }

    [[nodiscard]] bool contains(const core::RationalTime& t) const {
        return t >= timelineStart && t < timelineEnd();
    }

    [[nodiscard]] double transitionProgress(const core::RationalTime& t) const {
        if (transitionFromClipId.empty() || transitionInSeconds <= 0.0) return 1.0;
        return std::clamp((t - timelineStart).toSeconds() / transitionInSeconds, 0.0, 1.0);
    }

    [[nodiscard]] double scaleAt(const core::RationalTime& t) const {
        double progress = std::clamp((t - timelineStart).toSeconds()
            / std::max(0.001, duration.toSeconds()), 0.0, 1.0);
        if (zoomEasing == 1) progress = progress * progress * (3.0 - 2.0 * progress);
        return scale * (zoomStart + (zoomEnd - zoomStart) * progress);
    }

    [[nodiscard]] double maxScale() const {
        return scale * std::max(zoomStart, zoomEnd);
    }

    [[nodiscard]] double opacityAt(const core::RationalTime& t) const {
        if (!contains(t)) return 0.0;
        double baseOpacity = opacity;
        double offsetSec = (t - timelineStart).toSeconds();
        double durSec = duration.toSeconds();

        if (fadeInSeconds > 0.0 && offsetSec < fadeInSeconds) {
            double factor = offsetSec / std::max(0.001, fadeInSeconds);
            baseOpacity *= std::clamp(factor, 0.0, 1.0);
        }

        if (fadeOutSeconds > 0.0 && offsetSec > (durSec - fadeOutSeconds)) {
            double remaining = durSec - offsetSec;
            double factor = remaining / std::max(0.001, fadeOutSeconds);
            baseOpacity *= std::clamp(factor, 0.0, 1.0);
        }

        if (!transitionFromClipId.empty() && transitionInSeconds > 0.0
            && offsetSec < transitionInSeconds) {
            baseOpacity *= std::clamp(offsetSec / std::max(0.001, transitionInSeconds),
                                      0.0, 1.0);
        }

        return std::clamp(baseOpacity, 0.0, 1.0);
    }
};

}
