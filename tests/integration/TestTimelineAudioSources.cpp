// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "TimelineCompositor.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

editor::core::RationalTime timeAt(double seconds) {
    return editor::core::RationalTime::fromSeconds(seconds, editor::core::Rational(1, 30));
}

editor::timeline::ClipInstance clip(const char* id,
                                    const char* link,
                                    double start,
                                    double duration,
                                    double volume,
                                    double fadeIn,
                                    double fadeOut) {
    editor::timeline::ClipInstance result;
    result.id = id;
    result.assetId = "asset-audio";
    result.name = id;
    result.linkId = link;
    result.timelineStart = timeAt(start);
    result.duration = timeAt(duration);
    result.sourceIn = timeAt(0.25);
    result.volume = volume;
    result.fadeInSeconds = fadeIn;
    result.fadeOutSeconds = fadeOut;
    return result;
}

}  

int main() {
    try {
        using namespace editor;
        timeline::Project project("Audio timeline");
        timeline::MediaAsset asset;
        asset.id = "asset-audio";
        asset.filePath = "fixture-with-audio.mp4";
        asset.fileName = "fixture-with-audio.mp4";
        asset.duration = timeAt(8.0);
        asset.hasVideo = true;
        asset.hasAudio = true;
        project.addAsset(asset);

        auto& tracks = project.activeSequence().tracks;
        require(tracks.size() >= 2
                    && tracks[0].type == timeline::TrackType::Video
                    && tracks[1].type == timeline::TrackType::Audio,
                "Default project video/audio tracks are missing");
        tracks[1].volume = 0.5;

        auto videoClip = clip("video-source", "linked-pair", 0.0, 6.0, 0.7, 0.2, 0.8);
        auto audioClip = clip("audio-source", "linked-pair", 1.0, 2.0, 0.8, 0.4, 0.3);
        require(project.addClipToTrack(0, videoClip).isOk(), "Could not add video source clip");
        require(project.addClipToTrack(1, audioClip).isOk(), "Could not add linked audio clip");

        auto sources = app::TimelineCompositor::collectAudioSources(project, timeAt(0.5));
        require(sources.size() == 1 && sources.front().clipId == "video-source" && sources.front().timelineStartSec == 0.0
                    && std::abs(sources.front().volume - 0.7) < 1e-9,
                "Video-embedded audio should remain active before its linked audio clip starts");
        require(app::TimelineCompositor::signatureOfActiveAudio(project, timeAt(0.5))
                    == QStringLiteral("video-source|"),
                "Active embedded audio signature is incorrect");

        sources = app::TimelineCompositor::collectAudioSources(project, timeAt(1.5));
        require(sources.size() == 1
                    && sources.front().clipId == "audio-source"
                    && sources.front().filePath == asset.filePath
                    && std::abs(sources.front().volume - 0.4) < 1e-9
                    && std::abs(sources.front().fadeInSec - 0.4) < 1e-9
                    && std::abs(sources.front().fadeOutSec - 0.3) < 1e-9,
                "Linked audio source gain or fades were not composed from clip and track settings");
        require(app::TimelineCompositor::hasLinkedAudioCounterpart(
                    project, tracks[0].clips.front(), timeAt(1.5)),
                "Active linked audio counterpart was not detected");
        require(app::TimelineCompositor::signatureOfActiveAudio(project, timeAt(1.5))
                    == QStringLiteral("audio-source|"),
                "Audio signature should switch to the linked audio clip");

        tracks[1].muted = true;
        sources = app::TimelineCompositor::collectAudioSources(project, timeAt(1.5));
        require(sources.empty(), "Muting a linked audio track must silence its paired source");
        require(app::TimelineCompositor::signatureOfActiveAudio(project, timeAt(1.5)).isEmpty(),
                "Muted audio tracks must not contribute to the active audio signature");
        tracks[1].muted = false;

        tracks[1].clips.front().duration = timeAt(1.0);
        require(!app::TimelineCompositor::hasLinkedAudioCounterpart(
                    project, tracks[0].clips.front(), timeAt(2.5)),
                "A trimmed linked audio clip was treated as active outside its range");
        sources = app::TimelineCompositor::collectAudioSources(project, timeAt(2.5));
        require(sources.size() == 1 && std::abs(sources.front().volume - 0.7) < 1e-9,
                "Video-embedded audio should resume after its linked audio counterpart ends");

        tracks[0].muted = true;
        require(app::TimelineCompositor::collectAudioSources(project, timeAt(2.5)).empty(),
                "Muting a video track must mute its embedded audio");

        std::cout << "[TestTimelineAudioSources] embedded/linked audio, fades, gain and mute: OK\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "[TestTimelineAudioSources] " << error.what() << '\n';
        return 1;
    }
}
