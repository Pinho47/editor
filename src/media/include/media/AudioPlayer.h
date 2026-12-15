// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <vector>
#include <memory>

namespace editor::media {

struct AudioClipSource {
    std::string filePath;
    double sourceStartSec{0.0};
    double durationSec{0.0};
    double fadeInSec{0.0};
    double fadeOutSec{0.0};
    double transitionInSec{0.0};
    double transitionOutSec{0.0};
    double timelineStartSec{0.0};
    double volume{1.0};
    std::string clipId;
};

class AudioPlayer {
public:
    AudioPlayer();
    ~AudioPlayer();

    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    void playClips(const std::vector<AudioClipSource>& clips, double currentTimelineSec);
    void prepareClips(const std::vector<AudioClipSource>& clips, double currentTimelineSec);
    [[nodiscard]] bool isPrepared() const;
    bool startPrepared();
    void queueClips(const std::vector<AudioClipSource>& clips, double currentTimelineSec);
    [[nodiscard]] bool hasSources(const std::vector<AudioClipSource>& clips) const;

    void playClip(const std::string& filePath,
                  double sourceStartSec,
                  double durationSec,
                  double fadeInSec = 0.0,
                  double fadeOutSec = 0.0,
                  double timelineStartSec = 0.0,
                  double volume = 1.0,
                  double currentTimelineSec = 0.0);

    void updateEnvelopes(const std::vector<AudioClipSource>& clips);

    void pause();

    void stop();

    void seek(double newTimelineSec);

    void setMasterVolume(double volume);
    [[nodiscard]] double masterVolume() const;

    void setMuted(bool muted);
    [[nodiscard]] bool isMuted() const;

    [[nodiscard]] bool isPlaying() const;
    [[nodiscard]] double currentPlaybackTimeSec() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}
