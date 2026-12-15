// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QImage>
#include <QRectF>
#include <QString>
#include <vector>

class QPainter;
class QRectF;

#include "core/RationalTime.h"
#include "media/AudioPlayer.h"
#include "timeline/ClipInstance.h"
#include "timeline/Project.h"

namespace editor::app {

     
     
     
struct VideoLayer {
    const timeline::ClipInstance* clip{nullptr};
    const timeline::MediaAsset* asset{nullptr};  
};

class TimelineCompositor {
public:

    struct TextDrawState {
        double alpha{1.0};
        double dx{0.0};
        double dy{0.0};
        double scale{1.0};
    };


    static QSize fitInside(int srcW, int srcH, int boxW, int boxH);

    static QSize stillTargetSize(int srcW, int srcH, int boxW, int boxH, double visualScale = 1.0);

    static QSize previewSize(int sequenceW, int sequenceH, int divisor = 1, QSize limit = {});


    static QImage loadStillImage(const std::string& path, QSize size);

     
     
    static std::vector<VideoLayer> collectVideoLayers(
        const timeline::Project& project, const core::RationalTime& time);

     
    static std::vector<media::AudioClipSource> collectAudioSources(
        const timeline::Project& project, const core::RationalTime& time);
    static std::vector<media::AudioClipSource> collectAudioWindow(
        const timeline::Project& project, const core::RationalTime& time, double lookAheadSeconds = 2.0);

     
     
     
    static bool hasLinkedAudioCounterpart(
        const timeline::Project& project, const timeline::ClipInstance& clip,
        const core::RationalTime& time);

     
     
    static core::RationalTime sourceTimeFor(
        const timeline::ClipInstance& clip, const core::RationalTime& timelineTime);

     
    static void overlayTextLayers(QImage& canvas,
                                  const timeline::Project& project,
                                  const core::RationalTime& time);

     
     
    static TextDrawState textDrawState(const timeline::ClipInstance& clip,
                                       double localSeconds,
                                       double canvasW, double canvasH);

    static void drawTextClip(QPainter& painter, const QRectF& canvas,
                             const timeline::ClipInstance& clip,
                             double localSeconds, double extraAlpha,
                             QSize referenceSize = QSize(1280, 720));
    static QRectF textBounds(const QRectF& canvas, const timeline::ClipInstance& clip,
                             double localSeconds, QSize referenceSize);

     
     
     
    static QImage compositeVideoLayers(
        const timeline::Project& project,
        const core::RationalTime& time,
        int targetW, int targetH,
        const std::vector<std::pair<std::string, QImage>>& decodedFrames,
        QImage* background = nullptr);

    static QString signatureOfActiveAudio(
        const timeline::Project& project, const core::RationalTime& time);
};

}
