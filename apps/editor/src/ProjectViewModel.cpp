// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/Performance.h"
#include "ProjectViewModel.h"
#include "TimelineCompositor.h"
#include "timeline/ProjectDelta.h"
#include "BackgroundMedia.h"
#include "GpuExportRenderer.h"
#include "NativePreviewDecoder.h"
#include "core/Uuid.h"
#include "media/MediaOrigin.h"
#include "media/AudioMixer.h"
#include "media/LocalInput.h"
#include <QUrl>
#include <QDesktopServices>
#include <QFileInfo>
#include <QColor>
#include <QFontDatabase>
#include <QImageReader>
#include <QPainter>
#include <QPointer>
#include <QThread>
#include <QStandardPaths>
#include <QDir>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryFile>
#ifdef EDITOR_TEST_BUILD
#include <QTemporaryDir>
#endif
#include <iostream>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <optional>
#include <limits>
#include <unordered_set>
#include <unordered_map>
#include <chrono>
#include <array>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#undef min
#undef max
#endif

extern "C" {
#include <libavutil/hwcontext.h>
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

namespace editor::app {

namespace {
#ifdef EDITOR_TEST_BUILD
QString editorTestSettingsDirectory() {
    const QString configuredDirectory = qEnvironmentVariable("EDITOR_TEST_SETTINGS_DIR");
    if (!configuredDirectory.isEmpty()) return configuredDirectory;
    static QTemporaryDir directory(QDir::tempPath() + QStringLiteral("/editor-test-settings-XXXXXX"));
    return directory.path();
}
#endif

bool isEditorTestMode() {
#ifdef EDITOR_TEST_BUILD
    return true;
#else
    return false;
#endif
}

std::unique_ptr<QSettings> editorSettings() {
#ifdef EDITOR_TEST_BUILD
    const QString settingsDirectory = editorTestSettingsDirectory();
    QDir().mkpath(settingsDirectory);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory);
    return std::make_unique<QSettings>(QSettings::IniFormat, QSettings::UserScope,
                                       QStringLiteral("Editor"), QStringLiteral("Editor"));
#else
    return std::make_unique<QSettings>(QStringLiteral("Editor"), QStringLiteral("Editor"));
#endif
}

 
 
inline bool tickProfEnabled() {
    static const bool enabled = qEnvironmentVariableIsSet("EDITOR_TICK_PROFILE");
    return enabled;
}
struct TickProf {
    QElapsedTimer t;
    bool on;
    TickProf() : on(tickProfEnabled()) { if (on) t.start(); }
    ~TickProf() {
        if (!on) return;
        static double sum = 0.0;
        static int n = 0;
        sum += static_cast<double>(t.nsecsElapsed()) / 1e6;
        if (++n % 30 == 0) {
            std::fprintf(stderr, "[tickprof] media %.2f ms\n", sum / n);
            sum = 0.0; n = 0;
        }
    }
};
struct SectionProf {
    QElapsedTimer t;
    const char* label;
    bool on;
    SectionProf(const char* l) : label(l), on(tickProfEnabled()) { if (on) t.start(); }
    ~SectionProf() {
        if (!on) return;
        static std::map<std::string, double> sums;
        static std::map<std::string, int> ns;
        sums[label] += static_cast<double>(t.nsecsElapsed()) / 1e6;
        if (++ns[label] % 30 == 0) {
            std::fprintf(stderr, "[section] %-24s media %.2f ms\n", label, sums[label] / ns[label]);
            sums[label] = 0.0; ns[label] = 0;
        }
    }
};
}
class ProjectSnapshotCommand : public core::ICommand {
public:
    ProjectSnapshotCommand(ProjectViewModel* vm,
                           timeline::Project beforeState,
                           timeline::Project afterState,
                           std::string desc,
                           std::string mergeKey = {})
        : m_vm(vm), m_delta(beforeState, afterState), m_desc(std::move(desc)),
          m_mergeKey(std::move(mergeKey)), m_serial(nextSerial()) {}
    [[nodiscard]] quint64 serial() const { return m_serial; }
    static quint64 nextSerial() { static std::atomic<quint64> counter{0}; return ++counter; }

    void execute() override {
        if (m_alreadyApplied) {
            m_alreadyApplied = false;
            return;
        }
        if (m_vm) {
            auto state = m_vm->m_project;
            m_delta.apply(state, true);
            m_vm->restoreProjectState(state);
        }
    }
    void undo() override {
        if (m_vm) {
            auto state = m_vm->m_project;
            m_delta.apply(state, false);
            m_vm->restoreProjectState(state);
        }
    }
    [[nodiscard]] std::string description() const override { return m_desc; }
    [[nodiscard]] std::string mergeKey() const override { return m_mergeKey; }

     
    void updateAfter(const timeline::Project& beforeEdit, const timeline::Project& afterEdit) {
        auto original = beforeEdit;
        m_delta.apply(original, false);
        m_delta = timeline::ProjectDelta(original, afterEdit);
    }
    size_t memoryCost() const override { return sizeof(*this) + m_delta.memoryCost(); }

private:
    ProjectViewModel* m_vm;
    timeline::ProjectDelta m_delta;
    std::string m_desc;
    std::string m_mergeKey;
    quint64 m_serial{0};
    bool m_alreadyApplied{true};
};

namespace {

struct ClipLoc {
    size_t trackIdx{0};
    size_t clipIdx{0};
};

bool findClipLoc(timeline::Project& project, const std::string& id, ClipLoc& out) {
    auto& seq = project.activeSequence();
    for (size_t t = 0; t < seq.tracks.size(); ++t) {
        for (size_t c = 0; c < seq.tracks[t].clips.size(); ++c) {
            if (seq.tracks[t].clips[c].id == id) {
                out.trackIdx = t;
                out.clipIdx = c;
                return true;
            }
        }
    }
    return false;
}

 
 
std::vector<ClipLoc> findLinkedLocs(timeline::Project& project,
                                    const std::string& linkId,
                                    const std::string& excludeId) {
    std::vector<ClipLoc> res;
    if (linkId.empty()) return res;
    auto& seq = project.activeSequence();
    for (size_t t = 0; t < seq.tracks.size(); ++t) {
        for (size_t c = 0; c < seq.tracks[t].clips.size(); ++c) {
            const auto& cl = seq.tracks[t].clips[c];
            if (cl.id != excludeId && cl.linkId == linkId) {
                res.push_back({t, c});
            }
        }
    }
    return res;
}

bool hasLinkedAudioMate(const timeline::Project& project,
                        const timeline::ClipInstance& clip) {
    if (clip.linkId.empty()) return false;
    const auto& seq = project.activeSequence();
    for (const auto& track : seq.tracks) {
        if (track.type != timeline::TrackType::Audio) continue;
        for (const auto& candidate : track.clips) {
            if (candidate.id != clip.id && candidate.linkId == clip.linkId) return true;
        }
    }
    return false;
}

void clearTransitionFields(timeline::ClipInstance& clip) {
    clip.transitionFromClipId.clear();
    clip.transitionToClipId.clear();
    clip.transitionInSeconds = 0.0;
    clip.transitionOutSeconds = 0.0;
}

 
 
enum TransitionEdge : unsigned { EdgeStart = 1u, EdgeEnd = 2u, EdgeBoth = 3u };

void clearIncomingSide(timeline::ClipInstance& clip) {
    clip.transitionFromClipId.clear();
    clip.transitionInSeconds = 0.0;
}

void clearOutgoingSide(timeline::ClipInstance& clip) {
    clip.transitionToClipId.clear();
    clip.transitionOutSeconds = 0.0;
}

void clearTransitionsTouching(timeline::Project& project,
                              const std::vector<std::string>& initialIds,
                              unsigned edges = EdgeBoth) {
    std::unordered_set<std::string> affected;
    for (const auto& id : initialIds) {
        if (!id.empty()) affected.insert(id);
    }
    if (affected.empty()) return;

    auto& tracks = project.activeSequence().tracks;
    std::unordered_set<std::string> links;
    for (const auto& track : tracks) {
        for (const auto& clip : track.clips) {
            if (affected.contains(clip.id) && !clip.linkId.empty()) links.insert(clip.linkId);
        }
    }
    if (!links.empty()) {
        for (const auto& track : tracks) {
            for (const auto& clip : track.clips) {
                if (!clip.linkId.empty() && links.contains(clip.linkId)) affected.insert(clip.id);
            }
        }
    }

    const bool start = (edges & EdgeStart) != 0;
    const bool end = (edges & EdgeEnd) != 0;
    for (auto& track : tracks) {
        for (auto& clip : track.clips) {
            if (affected.contains(clip.id)) {
                if (start) clearIncomingSide(clip);
                if (end) clearOutgoingSide(clip);
                continue;
            }
            if (start && !clip.transitionToClipId.empty()
                && affected.contains(clip.transitionToClipId)) {
                clearOutgoingSide(clip);
            }
            if (end && !clip.transitionFromClipId.empty()
                && affected.contains(clip.transitionFromClipId)) {
                clearIncomingSide(clip);
            }
        }
    }
}

bool hasTransitionAtEdge(const timeline::ClipInstance& clip, unsigned edges) {
    return ((edges & EdgeStart) && !clip.transitionFromClipId.empty())
        || ((edges & EdgeEnd) && !clip.transitionToClipId.empty());
}

bool isTransitionPair(const timeline::ClipInstance& a, const timeline::ClipInstance& b) {
    return (!a.transitionToClipId.empty() && a.transitionToClipId == b.id
            && b.transitionFromClipId == a.id)
        || (!b.transitionToClipId.empty() && b.transitionToClipId == a.id
            && a.transitionFromClipId == b.id);
}

constexpr double kEditEpsilon = 1e-6;
constexpr double kOverlapTolerance = 0.002;
constexpr double kMinRemnantSeconds = 1.0 / 480.0;

double snapToFrame(double seconds, const core::Rational& fps) {
    if (!std::isfinite(seconds)) return 0.0;
    const double rate = fps.toDouble();
    if (!(rate > 0.0) || !std::isfinite(rate)) return seconds;
    return std::round(seconds * rate) / rate;
}

void cropClipToRange(timeline::ClipInstance& clip, double keepStart, double keepEnd) {
    const double cs = clip.timelineStart.toSeconds();
    const double speed = (clip.speed > 1e-3) ? clip.speed : 1.0;
    const double newStart = std::max(cs, keepStart);
    if (newStart > cs) {
        clip.sourceIn = core::RationalTime::fromSeconds(
            clip.sourceIn.toSeconds() + (newStart - cs) * speed, clip.sourceIn.timeBase());
        clip.timelineStart = core::RationalTime::fromSeconds(newStart, clip.timelineStart.timeBase());
    }
    const double duration = std::max(0.0, keepEnd - newStart);
    clip.duration = core::RationalTime::fromSeconds(duration, clip.duration.timeBase());
    clip.fadeInSeconds = std::min(clip.fadeInSeconds, duration);
    clip.fadeOutSeconds = std::min(clip.fadeOutSeconds, duration);
}

void dropTransitionEdge(timeline::Track& track, timeline::ClipInstance& clip, unsigned edges) {
    if ((edges & EdgeStart) && !clip.transitionFromClipId.empty()) {
        for (auto& other : track.clips) {
            if (other.id == clip.transitionFromClipId && other.transitionToClipId == clip.id) {
                clearOutgoingSide(other);
            }
        }
        clearIncomingSide(clip);
    }
    if ((edges & EdgeEnd) && !clip.transitionToClipId.empty()) {
        for (auto& other : track.clips) {
            if (other.id == clip.transitionToClipId && other.transitionFromClipId == clip.id) {
                clearIncomingSide(other);
            }
        }
        clearOutgoingSide(clip);
    }
}

bool trackRangeFree(const timeline::Track& track, double start, double end,
                    const std::unordered_set<std::string>& ignore = {}) {
    for (const auto& clip : track.clips) {
        if (ignore.contains(clip.id)) continue;
        if (clip.timelineStart.toSeconds() < end - kOverlapTolerance
            && clip.timelineEnd().toSeconds() > start + kOverlapTolerance) {
            return false;
        }
    }
    return true;
}

void carveTrackRange(timeline::Track& track, double start, double end,
                     const std::unordered_set<std::string>& keep,
                     std::unordered_map<std::string, std::string>& rightLinks) {
    if (track.locked || end - start <= kEditEpsilon) return;
    std::vector<std::string> removeIds;
    std::vector<timeline::ClipInstance> rightParts;
    for (size_t i = 0; i < track.clips.size(); ++i) {
        auto& clip = track.clips[i];
        if (keep.contains(clip.id)) continue;
        if (keep.contains(clip.transitionToClipId) || keep.contains(clip.transitionFromClipId)) continue;
        const double cs = clip.timelineStart.toSeconds();
        const double ce = clip.timelineEnd().toSeconds();
        if (ce <= start + kOverlapTolerance || cs >= end - kOverlapTolerance) continue;
        const bool keepLeft = start - cs > kMinRemnantSeconds;
        const bool keepRight = ce - end > kMinRemnantSeconds;
        if (!keepLeft && !keepRight) {
            dropTransitionEdge(track, clip, EdgeBoth);
            removeIds.push_back(clip.id);
        } else if (keepLeft && keepRight) {
            timeline::ClipInstance right = track.clips[i];
            right.id = core::Uuid::generate();
            clearIncomingSide(right);
            if (!right.transitionToClipId.empty()) {
                for (auto& other : track.clips) {
                    if (other.id == right.transitionToClipId && other.transitionFromClipId == clip.id) {
                        other.transitionFromClipId = right.id;
                    }
                }
            }
            if (!right.linkId.empty()) {
                auto& mapped = rightLinks[clip.linkId];
                if (mapped.empty()) mapped = core::Uuid::generate();
                right.linkId = mapped;
            }
            cropClipToRange(right, end, ce);
            right.fadeInSeconds = 0.0;
            auto& left = track.clips[i];
            clearOutgoingSide(left);
            cropClipToRange(left, cs, start);
            left.fadeOutSeconds = 0.0;
            rightParts.push_back(std::move(right));
        } else if (keepLeft) {
            dropTransitionEdge(track, clip, EdgeEnd);
            cropClipToRange(track.clips[i], cs, start);
        } else {
            dropTransitionEdge(track, clip, EdgeStart);
            cropClipToRange(track.clips[i], end, ce);
        }
    }
    if (!removeIds.empty()) {
        std::erase_if(track.clips, [&](const timeline::ClipInstance& clip) {
            return std::find(removeIds.begin(), removeIds.end(), clip.id) != removeIds.end();
        });
    }
    for (auto& part : rightParts) track.clips.push_back(std::move(part));
}

void resolveResidualOverlaps(timeline::Project& project) {
    for (auto& track : project.activeSequence().tracks) {
        if (track.locked || track.clips.size() < 2) continue;
        for (int pass = 0; pass < 4; ++pass) {
            bool changed = false;
            std::vector<size_t> order(track.clips.size());
            for (size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
                return track.clips[a].timelineStart < track.clips[b].timelineStart;
            });
            std::vector<std::string> removeIds;
            for (size_t oi = 0; oi < order.size(); ++oi) {
                auto& earlier = track.clips[order[oi]];
                const double es = earlier.timelineStart.toSeconds();
                double cut = earlier.timelineEnd().toSeconds();
                for (size_t oj = oi + 1; oj < order.size(); ++oj) {
                    const auto& later = track.clips[order[oj]];
                    const double ls = later.timelineStart.toSeconds();
                    if (ls >= cut - kOverlapTolerance) break;
                    if (isTransitionPair(earlier, later)) continue;
                    cut = std::min(cut, ls);
                }
                if (cut < earlier.timelineEnd().toSeconds() - kOverlapTolerance) {
                    changed = true;
                    if (cut - es <= kMinRemnantSeconds) {
                        dropTransitionEdge(track, earlier, EdgeBoth);
                        removeIds.push_back(earlier.id);
                    } else {
                        dropTransitionEdge(track, earlier, EdgeEnd);
                        cropClipToRange(earlier, es, cut);
                    }
                }
            }
            if (!removeIds.empty()) {
                std::erase_if(track.clips, [&](const timeline::ClipInstance& clip) {
                    return std::find(removeIds.begin(), removeIds.end(), clip.id) != removeIds.end();
                });
            }
            if (!changed) break;
        }
    }
}

size_t insertTrackOfType(timeline::Project& project, timeline::TrackType type) {
    auto& tracks = project.activeSequence().tracks;
    int count = 0;
    size_t firstVideo = tracks.size();
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (tracks[i].type != type) continue;
        ++count;
        if (type == timeline::TrackType::Video && firstVideo == tracks.size()) firstVideo = i;
    }
    timeline::Track track;
    track.id = core::Uuid::generate();
    track.type = type;
    track.name = (type == timeline::TrackType::Video ? "Vídeo " : "Áudio ") + std::to_string(count + 1);
    size_t index = tracks.size();
    if (type == timeline::TrackType::Video) {
        index = (firstVideo < tracks.size()) ? firstVideo : 0;
    }
    tracks.insert(tracks.begin() + static_cast<std::ptrdiff_t>(index), std::move(track));
    return index;
}

size_t freeTrackFor(timeline::Project& project, timeline::TrackType type, double start, double end,
                    std::optional<size_t> preferred) {
    auto& tracks = project.activeSequence().tracks;
    if (preferred && *preferred < tracks.size()) {
        const auto& track = tracks[*preferred];
        if (track.type == type && !track.locked && trackRangeFree(track, start, end)) return *preferred;
    }
    for (size_t i = 0; i < tracks.size(); ++i) {
        const auto& track = tracks[i];
        if (track.type == type && !track.locked && trackRangeFree(track, start, end)) return i;
    }
    return insertTrackOfType(project, type);
}

constexpr double kMinProjectFps = 1.0;
constexpr double kMaxProjectFps = 120.0;

bool isValidProjectFps(double fps) {
    return std::isfinite(fps) && fps >= kMinProjectFps && fps <= kMaxProjectFps;
}

core::Rational fpsToRational(double fps) {
    if (!isValidProjectFps(fps)) {
        return core::Rational(30, 1);
    }
    if (std::abs(fps - std::round(fps)) < 0.005) {
        return core::Rational(static_cast<int64_t>(std::round(fps)), 1);
    }
    const double ntsc = fps * 1001.0 / 1000.0;
    if (std::abs(ntsc - std::round(ntsc)) < 0.01) {
        const int64_t n = static_cast<int64_t>(std::round(ntsc));
        if (n > 0) {
            return core::Rational(n * 1000, 1001);
        }
    }
    return core::Rational(static_cast<int64_t>(std::llround(fps * 1000.0)), 1000);
}

QVariantMap noSnapResult(double candidateTime, bool clampToZero = false) {
    QVariantMap result;
    double safeTime = std::isfinite(candidateTime) ? candidateTime : 0.0;
    if (clampToZero) {
        safeTime = std::max(0.0, safeTime);
    }
    result["snappedTime"] = safeTime;
    result["snapLine"] = -1.0;
    result["snapped"] = false;
    return result;
}

}

namespace {
quint64 historySerial(const core::UndoStack& stack) {
    const auto* command = dynamic_cast<const ProjectSnapshotCommand*>(stack.top());
    return command ? command->serial() : 0;
}
}

void ProjectViewModel::markHistoryClean() {
    m_cleanHistorySerial = historySerial(m_undoStack);
    m_untrackedChanges = false;
    m_undoStack.breakCoalescing();
}

void ProjectViewModel::refreshDirtyFromHistory() {
    if (m_projectDirty && !m_untrackedChanges && historySerial(m_undoStack) == m_cleanHistorySerial) {
        m_projectDirty = false;
        m_autosavePending = false;
        emit unsavedChangesChanged();
    }
}

void ProjectViewModel::pushUndoSnapshot(const timeline::Project& beforeState, const std::string& desc,
                                         const std::string& mergeKey) {
    const bool merged = !mergeKey.empty() && m_undoStack.tryCoalesce(
        mergeKey, [this, &beforeState](core::ICommand& c) {
            static_cast<ProjectSnapshotCommand&>(c).updateAfter(beforeState, m_project);
        });
    if (!merged) {
        auto cmd = std::make_unique<ProjectSnapshotCommand>(this, beforeState, m_project, desc, mergeKey);
        m_undoStack.push(std::move(cmd));
    } else {
        emit historyChanged();
    }
    markProjectDirty(true);
}

void ProjectViewModel::setPrioritizePreviewFluency(bool enabled) {
    const bool changed = m_prioritizePreviewFluency != enabled;
    m_prioritizePreviewFluency = enabled;
    if (m_decodeWorker) m_decodeWorker->setAllowFrameDrop(enabled);
#ifndef EDITOR_TEST_BUILD
    if (changed) {
        auto settings = editorSettings();
        settings->setValue("previewPrioritizeFluency", enabled);
    }
#else
    (void)changed;
#endif
    emit playbackBufferingChanged();
}

QSize ProjectViewModel::previewCanvasSize(int divisor) const {
    const auto& seq = m_project.activeSequence();
    const QSize limit = (m_gpuPreviewEnabled && divisor == 1) ? QSize(3840, 2160) : QSize(1920, 1080);
    return TimelineCompositor::previewSize(seq.width, seq.height, divisor, limit);
}

void ProjectViewModel::revalidateSelection() {
    if (m_selectedClipId.isEmpty()) return;
    ClipLoc loc;
    if (findClipLoc(m_project, m_selectedClipId.toStdString(), loc)) {
        selectClip(m_selectedClipId);
    } else {
        selectClip(QString());
    }
}

void ProjectViewModel::restoreProjectState(const timeline::Project& state) {
    std::unordered_map<std::string, std::pair<bool, bool>> trackFlags;
    std::unordered_set<std::string> previousClips;
    for (const auto& track : m_project.activeSequence().tracks) {
        trackFlags[track.id] = {track.muted, track.locked};
        for (const auto& clip : track.clips) previousClips.insert(clip.id);
    }
    QString reappearedClip;
    for (const auto& track : state.activeSequence().tracks) {
        for (const auto& clip : track.clips) {
            if (!previousClips.contains(clip.id)) { reappearedClip = QString::fromStdString(clip.id); break; }
        }
        if (!reappearedClip.isEmpty()) break;
    }
    m_project = state;
    for (auto& track : m_project.activeSequence().tracks) {
        const auto flags = trackFlags.find(track.id);
        if (flags == trackFlags.end()) continue;
        track.muted = flags->second.first;
        track.locked = flags->second.second;
    }
    markProjectDirty(true);
    refreshModelLists();

     
    const double totalSecs = totalDurationSeconds();
    if (m_currentTime.toSeconds() > totalSecs) {
        seek(totalSecs);
    }

     
    if (!m_selectedClipId.isEmpty()) {
        ClipLoc loc;
        if (findClipLoc(m_project, m_selectedClipId.toStdString(), loc)) {
            selectClip(m_selectedClipId);
        } else if (!reappearedClip.isEmpty()) {
            selectClip(reappearedClip);
        } else {
            m_selectedClipId.clear();
            m_selectedLinkedClipId.clear();
            m_selectedClipProps.clear();
            emit selectionChanged();
        }
    } else if (!reappearedClip.isEmpty()) {
        selectClip(reappearedClip);
    }

    requestFrameDecode(true);
    emit assetsChanged();
    emit projectChanged();
}

ProjectViewModel::ProjectViewModel(VideoFrameProvider* frameProvider, QObject* parent)
    : QObject(parent), m_frameProvider(frameProvider) {
    qRegisterMetaType<PreviewScene>(); qRegisterMetaType<NativePreviewFrame>();
    qRegisterMetaType<PreparedPreviewFrame>();
    m_ioPool.setMaxThreadCount(2); m_proxyPool.setMaxThreadCount(1); m_savePool.setMaxThreadCount(1);
    m_thumbnailPool.setMaxThreadCount(1); m_thumbnailPool.setThreadPriority(QThread::LowestPriority);
    m_compositePool.setMaxThreadCount(1);
    m_ioPool.setThreadPriority(QThread::LowPriority); m_proxyPool.setThreadPriority(QThread::LowestPriority);
#ifdef EDITOR_TEST_BUILD
    m_automaticMediaJobs = false;
#endif
    m_proxyTimer.setInterval(1000);
    connect(&m_proxyTimer,&QTimer::timeout,this,&ProjectViewModel::startNextProxy);
    m_idlePrefetchTimer.setSingleShot(true); m_idlePrefetchTimer.setInterval(150);
    connect(&m_idlePrefetchTimer,&QTimer::timeout,this,[this] {
        if (m_shutdown || m_isPlaying || m_textTransformBefore || m_fadeBefore || !m_decodeWorker || totalDurationSeconds() <= 0) return;
        requestCurrentMediaDerivatives();
        const auto& seq = m_project.activeSequence();
        const auto size = previewCanvasSize(m_previewQuality == "half" ? 2 : m_previewQuality == "quarter" ? 4 : 1);
        m_decodeWorker->preparePlayback(m_project,m_currentTime.toSeconds(),size.width(),size.height());
    });
    m_audioPrefetchTimer.setInterval(250);
    connect(&m_audioPrefetchTimer,&QTimer::timeout,this,[this] {
        if(m_shutdown || !m_isPlaying || m_playbackBuffering || !m_audioPlayer) return;
        const auto sources=TimelineCompositor::collectAudioWindow(m_project,m_currentTime);
        if(sources.empty()) return;
        if(m_audioPlayer->isPlaying()) {
            m_audioPlayer->queueClips(sources,m_currentTime.toSeconds());
            m_audioPlayer->updateEnvelopes(sources);
        } else m_audioPlayer->playClips(sources,m_currentTime.toSeconds());
    });
    m_resourceTimer.setInterval(1000);
    connect(&m_resourceTimer,&QTimer::timeout,this,[this] {
        bool pressure=false;
#ifdef _WIN32
        MEMORYSTATUSEX memory{}; memory.dwLength=sizeof(memory);
        pressure=GlobalMemoryStatusEx(&memory) && memory.ullAvailPhys<2ULL*1024*1024*1024;
#endif
        m_backgroundPaused.store(m_isPlaying || m_isExporting || pressure);
        if(m_decodeWorker) m_decodeWorker->setMemoryPressure(pressure);
    });
    m_resourceTimer.start();

    auto settings = editorSettings();
    const QString savedTheme = settings->value("themeMode", QStringLiteral("dark")).toString();
    m_themeMode = savedTheme == QStringLiteral("light") ? QStringLiteral("light") : QStringLiteral("dark");
#ifdef EDITOR_TEST_BUILD
    m_prioritizePreviewFluency = true;
#else
    m_prioritizePreviewFluency = settings->value("previewPrioritizeFluency", true).toBool();
#endif
    int defW = settings->value("defaultWidth", 1920).toInt();
    int defH = settings->value("defaultHeight", 1080).toInt();
    double defFps = settings->value("defaultFps", 60.0).toDouble();
    int defBr = settings->value("defaultBitrate", 50).toInt();
    int defaultRamMb = 512;
#ifdef _WIN32
    MEMORYSTATUSEX memory{}; memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) defaultRamMb = static_cast<int>(std::clamp<quint64>(
        std::min(memory.ullTotalPhys / 8, memory.ullAvailPhys / 4) / (1024*1024),512,4096));
#endif
    m_ramLimitMb = std::clamp(settings->value("defaultRamCacheMb", defaultRamMb).toInt(),64,16384);

    auto& seq = m_project.activeSequence();
    seq.width = defW;
    seq.height = defH;
    seq.fps = fpsToRational(defFps);
    seq.defaultBitrateMbps = defBr;

    m_decodeThread = new QThread(this);
    m_decodeWorker = new FrameDecodeWorker();
    m_decodeWorker->setAllowFrameDrop(m_prioritizePreviewFluency);
    m_decodeWorker->setRamLimitMb(m_ramLimitMb);
    m_decodeWorker->moveToThread(m_decodeThread);

    connect(m_decodeThread, &QThread::started, m_decodeWorker, &FrameDecodeWorker::run);
    connect(m_decodeThread, &QThread::finished, m_decodeWorker, &QObject::deleteLater);
    connect(m_decodeWorker, &FrameDecodeWorker::frameReady, this, &ProjectViewModel::onFrameReady);
    connect(m_decodeWorker, &FrameDecodeWorker::framesReady, this, &ProjectViewModel::onFramesReady);
    connect(m_decodeWorker, &FrameDecodeWorker::ramCacheUpdated, this, &ProjectViewModel::onRamCacheUpdated);

    m_decodeThread->start();

     
     
    m_playbackClock.start();
    m_ramPollClock.start();

    m_undoStack.setOnChanged([this]() { emit historyChanged(); });

    m_audioPlayer = std::make_unique<media::AudioPlayer>();
    m_playbackPreparationTimer.setInterval(15);
    connect(&m_playbackPreparationTimer,&QTimer::timeout,this,&ProjectViewModel::pollPlaybackPreparation);

     
    m_autosaveTimer.setInterval(60000);
    m_autosaveTimer.setSingleShot(false);
    connect(&m_autosaveTimer, &QTimer::timeout, this, &ProjectViewModel::performAutosaveAsync);
    m_autosaveTimer.start();

    detectAutosaveRecovery();
    refreshModelLists();
    requestFrameDecode();
}

void ProjectViewModel::markProjectDirty(bool tracked) {
    if (!tracked) m_untrackedChanges = true;
    ++m_projectRevision;
    const bool wasDirty = m_projectDirty;
    m_projectDirty = true;
    m_autosavePending = true;
    if (!wasDirty) emit unsavedChangesChanged();
}

void ProjectViewModel::setStatusMessage(const QString& msg) {
    m_statusMessage = msg;
    emit statusMessageChanged();
}

void ProjectViewModel::setLastProjectPath(const QString& path) {
    if (m_lastProjectPath == path) return;
    m_lastProjectPath = path;
    if (!path.isEmpty()) {
        auto settings = editorSettings();
        settings->setValue("lastProjectPath", path);
    }
    emit projectPathChanged();
}

QString ProjectViewModel::unsavedAutosavePath() const {
#ifdef EDITOR_TEST_BUILD
    const QString testDirectory = editorTestSettingsDirectory();
    QDir().mkpath(testDirectory);
    return QDir(testDirectory).filePath("editor_unsaved.editorproj.autosave.editorproj");
#else
    QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dataDir.isEmpty()) dataDir = QDir::tempPath();
    QDir().mkpath(dataDir);
    return QDir(dataDir).filePath("editor_unsaved.editorproj.autosave.editorproj");
#endif
}

QString ProjectViewModel::legacyUnsavedAutosavePath() const {
    QString tempDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (tempDir.isEmpty()) tempDir = QDir::tempPath();
    return QDir(tempDir).filePath("editor_unsaved.editorproj.autosave.editorproj");
}

void ProjectViewModel::removeAutosaveFile(const QString& path) {
    if (path.isEmpty()) return;
    std::error_code removeError;
    std::filesystem::remove(std::filesystem::path(path.toStdU16String()), removeError);
}

void ProjectViewModel::detectAutosaveRecovery() {
    struct Candidate {
        QString autosavePath;
        QString projectPath;
        QDateTime modified;
    };
    QList<Candidate> candidates;

    auto addCandidate = [&candidates](const QString& autosavePath, const QString& projectPath) {
        const QFileInfo autosaveInfo(autosavePath);
        if (!autosaveInfo.isFile()) return;

        const QFileInfo projectInfo(projectPath);
        if (!projectPath.isEmpty() && projectInfo.isFile()
            && autosaveInfo.lastModified() < projectInfo.lastModified()) {
            return;
        }

        const std::filesystem::path fsPath(autosavePath.toStdU16String());
        const auto loaded = timeline::Project::loadFromFile(fsPath);
        if (!loaded) return;

        candidates.push_back({autosavePath, projectPath, autosaveInfo.lastModified()});
    };

    auto settings = editorSettings();
    const QString previousProjectPath = settings->value("lastProjectPath").toString();
    if (!previousProjectPath.isEmpty()) {
        addCandidate(previousProjectPath + ".autosave.editorproj", previousProjectPath);
    }
    addCandidate(unsavedAutosavePath(), {});
     
     
    if (!isEditorTestMode()) {
        const QString legacyPath = legacyUnsavedAutosavePath();
        if (legacyPath != unsavedAutosavePath()) addCandidate(legacyPath, {});
    }

    if (candidates.isEmpty()) return;
    const auto newest = std::max_element(candidates.begin(), candidates.end(),
        [](const Candidate& left, const Candidate& right) {
            return left.modified < right.modified;
        });
    m_autosaveRecoveryPath = newest->autosavePath;
    m_autosaveRecoveryProjectPath = newest->projectPath;
    m_autosaveRecoveryAvailable = true;
    emit autosaveRecoveryChanged();
}

void ProjectViewModel::discardRecoveryAfterSave(const QString& savedPath) {
    removeAutosaveFile(savedPath + ".autosave.editorproj");
    const bool otherDocument = m_autosaveRecoveryAvailable
        && (m_autosaveRecoveryProjectPath.isEmpty()
            || QFileInfo(m_autosaveRecoveryProjectPath).absoluteFilePath()
                   != QFileInfo(savedPath).absoluteFilePath());
    if (otherDocument) return;
    discardAutosaveRecovery();
}

void ProjectViewModel::discardAutosaveRecovery() {
    removeAutosaveFile(m_autosaveRecoveryPath);
    if (!m_lastProjectPath.isEmpty()) {
        removeAutosaveFile(m_lastProjectPath + ".autosave.editorproj");
    }
    if (!m_autosaveRecoveryProjectPath.isEmpty()) {
        removeAutosaveFile(m_autosaveRecoveryProjectPath + ".autosave.editorproj");
    }
    removeAutosaveFile(unsavedAutosavePath());
    if (!isEditorTestMode()) {
        removeAutosaveFile(legacyUnsavedAutosavePath());
    }

    const bool wasAvailable = m_autosaveRecoveryAvailable;
    m_autosaveRecoveryAvailable = false;
    m_autosaveRecoveryPath.clear();
    m_autosaveRecoveryProjectPath.clear();
    if (wasAvailable) emit autosaveRecoveryChanged();
}

void ProjectViewModel::performAutosave() {
    if (!m_autosavePending || m_isExporting || m_fadeBefore || m_textTransformBefore) return;
    const QString autosavePath = m_lastProjectPath.isEmpty()
        ? unsavedAutosavePath()
        : m_lastProjectPath + ".autosave.editorproj";
    std::filesystem::path fsPath(autosavePath.toStdU16String());
    auto res = m_project.saveToFile(fsPath);
    if (res) {
        m_autosavePending = false;
        m_autosaveStatus = "Autosave " + QDateTime::currentDateTime().toString("hh:mm:ss");
        emit autosaveChanged();
    } else {
        m_autosaveStatus = "Autosave falhou.";
        emit autosaveChanged();
    }
}

ProjectViewModel::~ProjectViewModel() {
    shutdown();
}

void ProjectViewModel::shutdown() {
    if (m_shutdown) return;
    m_shutdown = true;
    m_proxyCancellation->store(true); m_backgroundPaused.store(false);
    m_rangeCancellation->store(true);
    m_thumbnailCancellation->store(true);
    m_proxyTimer.stop(); m_idlePrefetchTimer.stop(); m_audioPrefetchTimer.stop(); m_resourceTimer.stop();
    m_pendingCpuComposite.reset();
    m_ioPool.waitForDone(); m_proxyPool.waitForDone(); m_savePool.waitForDone(); m_thumbnailPool.waitForDone();
    m_compositePool.waitForDone();

    m_autosaveTimer.stop();
    m_playbackPreparationTimer.stop();
    stopPlaybackClock();
    m_isPlaying = false;

     
     
     
    if (m_isExporting) {
        m_exportCancel.store(true);
        finishExport(false, "Exportação cancelada");
    }
    if (m_exportThread) {
        m_exportCancel.store(true);
        while (!m_exportThread->wait(100)) {
            m_exportCancel.store(true);
        }
        delete m_exportThread;
        m_exportThread = nullptr;
    }

    if (m_audioPlayer) m_audioPlayer->stop();
    if (m_audioWaveformWorker) {
        m_audioWaveformWorker->requestStop();
        m_audioWaveformWorker->wait();
        m_audioWaveformWorker = nullptr;
    }
    if (m_decodeWorker) m_decodeWorker->stop();
    if (m_decodeThread) {
        m_decodeThread->quit();
         
         
        while (!m_decodeThread->wait(50)) {
            if (m_decodeWorker) m_decodeWorker->stop();
        }
        m_decodeWorker = nullptr;
    }
}

QString ProjectViewModel::projectName() const {
    return QString::fromStdString(m_project.name());
}

double ProjectViewModel::totalDurationSeconds() const {
    return m_cachedDurationSeconds;
}

QVariantMap ProjectViewModel::previewStatistics() const {
    auto result = m_decodeWorker ? m_decodeWorker->playbackStatistics() : QVariantMap{};
    result["startupMs"] = m_lastStartupMs;
    result["allowFrameDrop"] = m_prioritizePreviewFluency;
    result["actuallyPresented"]=QVariant::fromValue(m_actuallyPresented);
    return result;
}

QString ProjectViewModel::currentTimecode() const {
    return QString::fromStdString(
        m_currentTime.toTimecode(m_project.activeSequence().fps));
}

QString ProjectViewModel::totalTimecode() const {
    return QString::fromStdString(
        core::RationalTime::fromSeconds(m_cachedDurationSeconds,m_project.activeSequence().fps.inverted()).toTimecode(m_project.activeSequence().fps));
}

QString ProjectViewModel::cleanUrl(const QString& pathOrUrl) const {
    QString p = pathOrUrl;
    if (p.startsWith("file:///") || p.startsWith("file://")) {
        p = QUrl(pathOrUrl).toLocalFile();
    }
    return p;
}

int ProjectViewModel::projectWidth() const {
    return m_project.activeSequence().width;
}

namespace {
int normalizedProjectDimension(int value, int minimum) {
    return std::clamp(value, minimum, 7680) & ~1;
}
}

void ProjectViewModel::setProjectWidth(int w) {
    if (w > 0) w = normalizedProjectDimension(w, 320);
    if (w > 0 && w != projectWidth()) {
        m_project.activeSequence().width = w;
        markProjectDirty();
        emit projectSettingsChanged();
        requestFrameDecode(true);
    }
}

int ProjectViewModel::projectHeight() const {
    return m_project.activeSequence().height;
}

void ProjectViewModel::setProjectHeight(int h) {
    if (h > 0) h = normalizedProjectDimension(h, 240);
    if (h > 0 && h != projectHeight()) {
        m_project.activeSequence().height = h;
        markProjectDirty();
        emit projectSettingsChanged();
        requestFrameDecode(true);
    }
}

double ProjectViewModel::projectFps() const {
    return m_project.activeSequence().fps.toDouble();
}

void ProjectViewModel::setProjectFps(double fps) {
    if (isValidProjectFps(fps)) {
        const auto nextFps = fpsToRational(fps);
        auto& currentFps = m_project.activeSequence().fps;
        if (currentFps != nextFps) {
            currentFps = nextFps;
            m_project.activeSequence().timeBase = nextFps.inverted();
            markProjectDirty();
            emit projectSettingsChanged();
        }
    }
}

int ProjectViewModel::projectBitrateMbps() const {
    return m_project.activeSequence().defaultBitrateMbps;
}

void ProjectViewModel::setProjectBitrateMbps(int mbps) {
    if (mbps > 0 && mbps != projectBitrateMbps()) {
        m_project.activeSequence().defaultBitrateMbps = mbps;
        markProjectDirty();
        emit projectSettingsChanged();
    }
}

void ProjectViewModel::applyProjectSettings(int width, int height, double fps, int bitrateMbps, bool saveAsDefault) {
    auto& seq = m_project.activeSequence();
    seq.width = normalizedProjectDimension(width, 320);
    seq.height = normalizedProjectDimension(height, 240);
    seq.fps = fpsToRational(fps);
    seq.timeBase = seq.fps.inverted();
    seq.defaultBitrateMbps = std::max(1, bitrateMbps);
    markProjectDirty();

    if (saveAsDefault) {
        auto settings = editorSettings();
        settings->setValue("defaultWidth", seq.width);
        settings->setValue("defaultHeight", seq.height);
        settings->setValue("defaultFps", seq.fps.toDouble());
        settings->setValue("defaultBitrate", seq.defaultBitrateMbps);
        settings->sync();
    }

    emit projectSettingsChanged();
    requestFrameDecode(true);
}

void ProjectViewModel::loadDefaultProjectSettings() {
    auto settings = editorSettings();
    int defW = settings->value("defaultWidth", 1920).toInt();
    int defH = settings->value("defaultHeight", 1080).toInt();
    double defFps = settings->value("defaultFps", 60.0).toDouble();
    int defBr = settings->value("defaultBitrate", 50).toInt();
    applyProjectSettings(defW, defH, defFps, defBr, false);
}

void ProjectViewModel::setThemeMode(const QString& mode) {
    const QString normalized = mode == QStringLiteral("light") ? QStringLiteral("light") : QStringLiteral("dark");
    if (m_themeMode == normalized) return;
    m_themeMode = normalized;
    auto settings = editorSettings();
    settings->setValue("themeMode", m_themeMode);
    settings->sync();
    emit themeModeChanged();
}

void ProjectViewModel::setPreviewQuality(const QString& q) {
    const QString normalized = (q == "half" || q == "quarter") ? q : QStringLiteral("full");
    if (m_previewQuality != normalized) {
        m_previewQuality = normalized;
        emit previewQualityChanged();
        emit preparedPreviewRangesChanged();
        if(m_isPlaying) { pause(); play(); } else requestFrameDecode(true);
    }
}

int ProjectViewModel::ramCacheUsedMb() const {
    return m_ramUsedMb;
}

int ProjectViewModel::ramCacheLimitMb() const {
    return m_ramLimitMb;
}

void ProjectViewModel::setRamCacheLimitMb(int mb) {
    mb=std::clamp(mb,64,16384);
    if (mb >= 64 && mb != m_ramLimitMb) {
        m_ramLimitMb = mb;
        if (m_decodeWorker) {
            updatePreviewMemoryBudget();
        }
        auto settings = editorSettings();
        settings->setValue("defaultRamCacheMb", mb);
        settings->sync();
        emit ramCacheChanged();
        if(m_isPlaying) { pause(); play(); }
    }
}

void ProjectViewModel::clearRamCache() {
    const bool resume=m_isPlaying;
    if(resume) pause();
    if (m_decodeWorker) {
        m_decodeWorker->clearRamCache();
    }
    m_ramUsedMb = 0;
    emit ramCacheChanged();
    if(resume) play();
}

void ProjectViewModel::onRamCacheUpdated(int usedMb, int ) {
    qint64 bytes=0; for(const auto& range:m_preparedRanges) bytes+=range.bytes();
    m_ramUsedMb = usedMb+static_cast<int>(bytes/(1024*1024));
    emit ramCacheChanged();
}

void ProjectViewModel::toggleTrackMute(int trackIndex) {
    core::PerformanceSpan performanceSpan("ui.toggleTrackMute");
    auto& seq = m_project.activeSequence();
    if (trackIndex >= 0 && trackIndex < static_cast<int>(seq.tracks.size())) {
        seq.tracks[trackIndex].muted = !seq.tracks[trackIndex].muted;
        markProjectDirty();
        refreshModelLists();
        requestFrameDecode(true);
        if (m_isPlaying) {
            updateAudioPlayback(true);  
        }
    }
}

void ProjectViewModel::toggleTrackLock(int trackIndex) {
    core::PerformanceSpan performanceSpan("ui.toggleTrackLock");
    auto& seq = m_project.activeSequence();
    if (trackIndex >= 0 && trackIndex < static_cast<int>(seq.tracks.size())) {
        seq.tracks[trackIndex].locked = !seq.tracks[trackIndex].locked;
        markProjectDirty();
        refreshModelLists(false);
    }
}

double ProjectViewModel::selectedClipFadeIn() const {
    return m_selectedClipProps.value("fadeIn", 0.0).toDouble();
}

void ProjectViewModel::setSelectedClipFadeIn(double sec) {
    if (!m_selectedClipId.isEmpty()) {
        setClipFadeIn(m_selectedClipId, sec);
    }
}

double ProjectViewModel::selectedClipFadeOut() const {
    return m_selectedClipProps.value("fadeOut", 0.0).toDouble();
}

void ProjectViewModel::setSelectedClipFadeOut(double sec) {
    if (!m_selectedClipId.isEmpty()) {
        setClipFadeOut(m_selectedClipId, sec);
    }
}

void ProjectViewModel::beginFadeEdit(const QString& clipId, bool fadeIn) {
    invalidatePreparedClip(clipId);
    finishFadeEdit(true);
    ClipLoc loc;
    if (!findClipLoc(m_project, clipId.toStdString(), loc)
        || m_project.activeSequence().tracks[loc.trackIdx].locked) return;
    m_fadeBefore = m_project;
    m_fadeClipId = clipId;
    m_fadeIn = fadeIn;
    m_fadeChanged = false;
}

QVariantList ProjectViewModel::previewTextItems(double width, double height) const {
    QVariantList result;
    if (!m_hasTextClips || !std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0) return result;
    const auto& seq = m_project.activeSequence();
    const int divisor = m_previewQuality == "half" ? 2 : (m_previewQuality == "quarter" ? 4 : 1);
    const QSize size = previewCanvasSize(divisor);
    const double fit = std::min(width / size.width(), height / size.height());
    const QPointF offset((width - size.width() * fit) / 2, (height - size.height() * fit) / 2);
    for (const auto& layer : TimelineCompositor::collectVideoLayers(m_project, m_currentTime)) {
        const auto& clip = *layer.clip;
        if (!clip.isText || clip.textContent.empty() || clip.opacityAt(m_currentTime) <= 0.002) continue;
        bool locked = false;
        for (const auto& track : seq.tracks)
            for (const auto& candidate : track.clips)
                if (&candidate == &clip) locked = track.locked;
        if (locked) continue;
        const double local = (m_currentTime - clip.timelineStart).toSeconds();
        if (TimelineCompositor::textDrawState(clip, local, size.width(), size.height()).alpha <= 0.002) continue;
        const auto bounds = TimelineCompositor::textBounds(QRectF(QPointF(), size), clip, local, QSize(seq.width, seq.height));
        result.append(QVariantMap{{"id", QString::fromStdString(clip.id)},
            {"x", offset.x() + bounds.x() * fit}, {"y", offset.y() + bounds.y() * fit},
            {"width", bounds.width() * fit}, {"height", bounds.height() * fit},
            {"positionX", clip.positionX}, {"positionY", clip.positionY}, {"scale", clip.scale},
            {"pixelsPerX", size.width() * fit / std::max(1, seq.width)},
            {"pixelsPerY", size.height() * fit / std::max(1, seq.height)}});
    }
    return result;
}

bool ProjectViewModel::beginTextTransform(const QString& clipId) {
    invalidatePreparedClip(clipId);
    core::PerformanceSpan performanceSpan("ui.beginTextTransform");
    finishTextTransform(false);
    finishFadeEdit(false);
    ClipLoc loc;
    if (!findClipLoc(m_project, clipId.toStdString(), loc)) return false;
    const auto& track = m_project.activeSequence().tracks[loc.trackIdx];
    if (track.locked || track.muted || !track.clips[loc.clipIdx].isText
        || !track.clips[loc.clipIdx].contains(m_currentTime)) return false;
    pause();
    selectClip(clipId);
    m_textTransformBefore = m_project;
    m_textTransformId = clipId;
    m_textTransformChanged = false;
    m_textTransformBackground = QImage();
    requestFrameDecode(false);
    return true;
}

void ProjectViewModel::previewTextTransform(double x, double y, double scale) {
    core::PerformanceSpan performanceSpan("ui.previewTextTransform");
    if (!m_textTransformBefore || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(scale)) return;
    ClipLoc loc;
    if (!findClipLoc(m_project, m_textTransformId.toStdString(), loc)) return;
    auto& clip = m_project.activeSequence().tracks[loc.trackIdx].clips[loc.clipIdx];
    x = std::clamp(x, -10000.0, 10000.0);
    y = std::clamp(y, -10000.0, 10000.0);
    scale = std::clamp(scale, 0.05, 10.0);
    if (clip.positionX == x && clip.positionY == y && clip.scale == scale) return;
    clip.positionX = x;
    clip.positionY = y;
    clip.scale = scale;
    m_textTransformChanged = true;
    m_selectedClipProps["positionX"] = x;
    m_selectedClipProps["positionY"] = y;
    m_selectedClipProps["scale"] = scale;
    emit selectionChanged();
    requestFrameDecode(false);
}

void ProjectViewModel::finishTextTransform(bool cancel) {
    core::PerformanceSpan performanceSpan("ui.finishTextTransform");
    if (!m_textTransformBefore) return;
    auto before = std::move(*m_textTransformBefore);
    m_textTransformBefore.reset();
    m_textTransformBackground = QImage();
    m_textTransformId.clear();
    if (!m_textTransformChanged) return;
    m_textTransformChanged = false;
    if (cancel) m_project = std::move(before);
    else {
        markProjectDirty();
        m_undoStack.push(std::make_unique<ProjectSnapshotCommand>(this, std::move(before), m_project,
            "Mover/redimensionar texto"));
    }
    refreshModelLists(false);
    if (!m_selectedClipId.isEmpty()) selectClip(m_selectedClipId);
    requestFrameDecode(false);
}

void ProjectViewModel::previewFadeEdit(double seconds) {
    if (!m_fadeBefore || !std::isfinite(seconds)) return;
    ClipLoc loc;
    if (!findClipLoc(m_project, m_fadeClipId.toStdString(), loc)) return;
    auto& seq = m_project.activeSequence();
    auto& clip = seq.tracks[loc.trackIdx].clips[loc.clipIdx];
    const double value = std::clamp(seconds, 0.0, clip.duration.toSeconds());
    double& current = m_fadeIn ? clip.fadeInSeconds : clip.fadeOutSeconds;
    if (std::abs(current - value) < 1e-6) return;
    current = value;
    if (m_selectedClipId == m_fadeClipId) {
        m_selectedClipProps[m_fadeIn ? "fadeIn" : "fadeOut"] = value;
        emit selectedClipFadeChanged();
    }
    m_fadeChanged = true;
    if (!clip.linkId.empty()) {
        for (const auto& mate : findLinkedLocs(m_project, clip.linkId, clip.id)) {
            auto& track = seq.tracks[mate.trackIdx];
            if (track.locked) continue;
            auto& linked = track.clips[mate.clipIdx];
            (m_fadeIn ? linked.fadeInSeconds : linked.fadeOutSeconds) =
                std::clamp(value, 0.0, linked.duration.toSeconds());
        }
    }
    if (m_audioPlayer && m_isPlaying)
        m_audioPlayer->updateEnvelopes(TimelineCompositor::collectAudioWindow(m_project, m_currentTime));
    requestFrameDecode(false);
}

void ProjectViewModel::finishFadeEdit(bool cancel) {
    if (!m_fadeBefore) return;
    auto before = std::move(*m_fadeBefore);
    m_fadeBefore.reset();
    const bool changed = m_fadeChanged;
    m_fadeClipId.clear();
    m_fadeChanged = false;
    if (!changed) return;
    if (cancel) m_project = std::move(before);
    else {
        markProjectDirty();
        m_undoStack.push(std::make_unique<ProjectSnapshotCommand>(this, std::move(before), m_project,
            m_fadeIn ? "Arrastar Fade In" : "Arrastar Fade Out"));
    }
    refreshModelLists(false);
    if (!m_selectedClipId.isEmpty()) selectClip(m_selectedClipId);
    if (m_audioPlayer && m_isPlaying)
        m_audioPlayer->updateEnvelopes(TimelineCompositor::collectAudioWindow(m_project, m_currentTime));
    requestFrameDecode(false);
}

void ProjectViewModel::setClipFadeIn(const QString& clipId, double seconds) {
    invalidatePreparedClip(clipId);
    std::string idStr = clipId.toStdString();
    auto before = m_project;
    ClipLoc loc;
    if (!findClipLoc(m_project, idStr, loc)) return;
    auto& seq = m_project.activeSequence();
    if (seq.tracks[loc.trackIdx].locked) return;
    auto& cl = seq.tracks[loc.trackIdx].clips[loc.clipIdx];
    cl.fadeInSeconds = std::clamp(seconds, 0.0, cl.duration.toSeconds());
    const std::string link = cl.linkId;
    if (!link.empty()) {
        for (const auto& p : findLinkedLocs(m_project, link, idStr)) {
            auto& t = m_project.activeSequence().tracks[p.trackIdx];
            if (t.locked) continue;
            auto& pc = t.clips[p.clipIdx];
            pc.fadeInSeconds = std::clamp(seconds, 0.0, pc.duration.toSeconds());
        }
    }
    if (m_selectedClipId == clipId) {
        m_selectedClipProps["fadeIn"] = cl.fadeInSeconds;
        emit selectedClipFadeChanged();
    }
    if (m_isPlaying && m_audioPlayer) m_audioPlayer->updateEnvelopes(TimelineCompositor::collectAudioWindow(m_project,m_currentTime));
    pushUndoSnapshot(before, "Ajustar Fade In", "fadeIn:" + idStr);
    refreshModelLists(false);
    requestFrameDecode(true);
}

void ProjectViewModel::setClipFadeOut(const QString& clipId, double seconds) {
    invalidatePreparedClip(clipId);
    std::string idStr = clipId.toStdString();
    auto before = m_project;
    ClipLoc loc;
    if (!findClipLoc(m_project, idStr, loc)) return;
    auto& seq = m_project.activeSequence();
    if (seq.tracks[loc.trackIdx].locked) return;
    auto& cl = seq.tracks[loc.trackIdx].clips[loc.clipIdx];
    cl.fadeOutSeconds = std::clamp(seconds, 0.0, cl.duration.toSeconds());
    const std::string link = cl.linkId;
    if (!link.empty()) {
        for (const auto& p : findLinkedLocs(m_project, link, idStr)) {
            auto& t = m_project.activeSequence().tracks[p.trackIdx];
            if (t.locked) continue;
            auto& pc = t.clips[p.clipIdx];
            pc.fadeOutSeconds = std::clamp(seconds, 0.0, pc.duration.toSeconds());
        }
    }
    if (m_selectedClipId == clipId) {
        m_selectedClipProps["fadeOut"] = cl.fadeOutSeconds;
        emit selectedClipFadeChanged();
    }
    if (m_isPlaying && m_audioPlayer) m_audioPlayer->updateEnvelopes(TimelineCompositor::collectAudioWindow(m_project,m_currentTime));
    pushUndoSnapshot(before, "Ajustar Fade Out", "fadeOut:" + idStr);
    refreshModelLists(false);
    requestFrameDecode(true);
}

void ProjectViewModel::setCrossDissolve(const QString& clipId, double seconds) {
    core::PerformanceSpan performanceSpan("ui.setCrossDissolve");
    if (!std::isfinite(seconds)) {
        setStatusMessage("A duração do dissolve precisa ser um número válido.");
        return;
    }
    const std::string id = clipId.toStdString();
    auto before = m_project;
    ClipLoc incomingLoc;
    if (!findClipLoc(m_project, id, incomingLoc)) return;
    auto& seq = m_project.activeSequence();
    auto& incomingTrack = seq.tracks[incomingLoc.trackIdx];
    if (incomingTrack.type != timeline::TrackType::Video
        || incomingTrack.locked
        || incomingTrack.clips[incomingLoc.clipIdx].isText) {
        setStatusMessage("Selecione um clipe de vídeo desbloqueado para aplicar o dissolve.");
        return;
    }

    auto& incoming = incomingTrack.clips[incomingLoc.clipIdx];
    const double fps = std::max(1.0, seq.fps.toDouble());
    const double frameTolerance = 1.5 / fps;
    auto collectDownstreamChain = [&](std::vector<ClipLoc>& chain) {
        chain.clear();
        std::unordered_set<std::string> visited{id};
        const timeline::ClipInstance* previous = &incoming;
        std::string nextId = incoming.transitionToClipId;
        while (!nextId.empty()) {
            if (!visited.insert(nextId).second) {
                setStatusMessage("A cadeia de dissolves contém uma referência circular.");
                return false;
            }
            ClipLoc nextLoc;
            if (!findClipLoc(m_project, nextId, nextLoc)
                || nextLoc.trackIdx != incomingLoc.trackIdx) {
                setStatusMessage("A cadeia de dissolves aponta para um clipe inválido.");
                return false;
            }
            const auto& next = seq.tracks[nextLoc.trackIdx].clips[nextLoc.clipIdx];
            const double expectedStart = previous->timelineEnd().toSeconds()
                - previous->transitionOutSeconds;
            if (std::abs(next.timelineStart.toSeconds() - expectedStart) > frameTolerance
                || next.transitionFromClipId != previous->id) {
                setStatusMessage("A cadeia de dissolves está desalinhada; remova e recrie a transição.");
                return false;
            }
            chain.push_back(nextLoc);
            previous = &next;
            nextId = next.transitionToClipId;
        }
        return true;
    };
    auto collectShiftLocations = [&](const std::vector<ClipLoc>& clips) {
        std::vector<ClipLoc> locations;
        std::unordered_set<std::string> included;
        auto append = [&](const ClipLoc& loc) {
            const auto& clip = seq.tracks[loc.trackIdx].clips[loc.clipIdx];
            if (included.insert(clip.id).second) locations.push_back(loc);
        };
        for (const auto& loc : clips) {
            const auto& clip = seq.tracks[loc.trackIdx].clips[loc.clipIdx];
            append(loc);
            for (const auto& partner : findLinkedLocs(m_project, clip.linkId, clip.id)) {
                append(partner);
            }
        }
        return locations;
    };
    auto canShiftLocations = [&](const std::vector<ClipLoc>& locations, double shift) {
        for (const auto& loc : locations) {
            const auto& track = seq.tracks[loc.trackIdx];
            const auto& clip = track.clips[loc.clipIdx];
            if (track.locked) {
                setStatusMessage("Desbloqueie as faixas dos clipes seguintes para preservar a cadeia de dissolves.");
                return false;
            }
            if (clip.timelineStart.toSeconds() + shift < -1e-9) {
                setStatusMessage("A alteração da transição levaria um clipe seguinte para antes do início da sequência.");
                return false;
            }
        }
        return true;
    };
    auto shiftLocations = [&](const std::vector<ClipLoc>& locations, double shift) {
        if (std::abs(shift) < 1e-12) return;
        for (const auto& loc : locations) {
            auto& clip = seq.tracks[loc.trackIdx].clips[loc.clipIdx];
            clip.timelineStart = core::RationalTime::fromSeconds(
                clip.timelineStart.toSeconds() + shift, clip.timelineStart.timeBase());
        }
    };

    const double oldDuration = (!incoming.transitionFromClipId.empty())
        ? std::max(0.0, incoming.transitionInSeconds) : 0.0;
    if (seconds <= 0.0) {
        if (oldDuration <= 0.0) return;
        std::vector<ClipLoc> downstreamChain;
        if (!collectDownstreamChain(downstreamChain)) return;
        const std::vector<ClipLoc> downstreamLocations = collectShiftLocations(downstreamChain);
        if (!canShiftLocations(downstreamLocations, oldDuration)) return;
        const std::string incomingLink = incoming.linkId;
        std::vector<ClipLoc> incomingPartners = findLinkedLocs(m_project, incomingLink, id);
        ClipLoc outgoingLoc;
        const bool hasOutgoing = !incoming.transitionFromClipId.empty()
            && findClipLoc(m_project, incoming.transitionFromClipId, outgoingLoc);
        if (hasOutgoing && seq.tracks[outgoingLoc.trackIdx].locked) {
            setStatusMessage("Desbloqueie a faixa de vídeo vinculada para remover o dissolve.");
            return;
        }
        for (const auto& partner : incomingPartners) {
            if (seq.tracks[partner.trackIdx].locked) {
                setStatusMessage("Desbloqueie a faixa vinculada para remover o dissolve.");
                return;
            }
        }
        if (hasOutgoing) {
            const auto& outgoingClip = seq.tracks[outgoingLoc.trackIdx].clips[outgoingLoc.clipIdx];
            for (const auto& partner : findLinkedLocs(m_project, outgoingClip.linkId, outgoingClip.id)) {
                if (seq.tracks[partner.trackIdx].locked) {
                    setStatusMessage("Desbloqueie a faixa de áudio vinculada para remover o dissolve.");
                    return;
                }
            }
        }
        auto clearIncomingSide = [](timeline::ClipInstance& clip) {
            clip.transitionFromClipId.clear();
            clip.transitionInSeconds = 0.0;
        };
        auto clearOutgoingSide = [](timeline::ClipInstance& clip) {
            clip.transitionToClipId.clear();
            clip.transitionOutSeconds = 0.0;
        };
        const std::string outgoingClipId = incoming.transitionFromClipId;
        clearIncomingSide(incoming);
        if (hasOutgoing) {
            auto& outgoing = seq.tracks[outgoingLoc.trackIdx].clips[outgoingLoc.clipIdx];
            if (outgoing.transitionToClipId == id) clearOutgoingSide(outgoing);
            std::vector<ClipLoc> outgoingPartners =
                findLinkedLocs(m_project, outgoing.linkId, outgoing.id);
            for (const auto& partner : outgoingPartners) {
                auto& clip = seq.tracks[partner.trackIdx].clips[partner.clipIdx];
                if (clip.transitionToClipId == id) {
                    clearOutgoingSide(clip);
                }
            }
        }
        for (const auto& partner : incomingPartners) {
            auto& clip = seq.tracks[partner.trackIdx].clips[partner.clipIdx];
            if (!outgoingClipId.empty() && clip.transitionFromClipId == outgoingClipId) {
                clearIncomingSide(clip);
            }
        }
        auto& updatedIncoming = seq.tracks[incomingLoc.trackIdx].clips[incomingLoc.clipIdx];
        updatedIncoming.timelineStart = core::RationalTime::fromSeconds(
            updatedIncoming.timelineStart.toSeconds() + oldDuration,
            updatedIncoming.timelineStart.timeBase());
        for (const auto& partner : incomingPartners) {
            auto& clip = seq.tracks[partner.trackIdx].clips[partner.clipIdx];
            clip.timelineStart = core::RationalTime::fromSeconds(
                clip.timelineStart.toSeconds() + oldDuration, clip.timelineStart.timeBase());
        }
        shiftLocations(downstreamLocations, oldDuration);

        refreshModelLists();
        selectClip(clipId);
        pushUndoSnapshot(before, "Remover Dissolve Cruzado");
        if (m_isPlaying) updateAudioPlayback(true);
        requestFrameDecode(true);
        setStatusMessage("Dissolve cruzado removido.");
        return;
    }

    const double baseStart = incoming.timelineStart.toSeconds() + oldDuration;
    ClipLoc outgoingLoc;
    bool hasOutgoing = false;
    if (!incoming.transitionFromClipId.empty()) {
        hasOutgoing = findClipLoc(m_project, incoming.transitionFromClipId, outgoingLoc);
    } else {
        double bestEndDistance = frameTolerance;
        for (size_t ci = 0; ci < incomingTrack.clips.size(); ++ci) {
            if (ci == incomingLoc.clipIdx) continue;
            const auto& candidate = incomingTrack.clips[ci];
            const double distance = std::abs(candidate.timelineEnd().toSeconds() - baseStart);
            if (distance <= bestEndDistance) {
                bestEndDistance = distance;
                outgoingLoc = {incomingLoc.trackIdx, ci};
                hasOutgoing = true;
            }
        }
    }
    if (!hasOutgoing || outgoingLoc.trackIdx != incomingLoc.trackIdx) {
        setStatusMessage("Encoste um clipe anterior na mesma faixa para aplicar o dissolve.");
        return;
    }
    auto& outgoingTrack = seq.tracks[outgoingLoc.trackIdx];
    auto& outgoing = outgoingTrack.clips[outgoingLoc.clipIdx];
    if (outgoingTrack.locked || outgoing.isText
        || std::abs(outgoing.timelineEnd().toSeconds() - baseStart) > frameTolerance) {
        setStatusMessage("O clipe anterior precisa estar desbloqueado e encostado ao selecionado.");
        return;
    }

    auto findAudioMate = [&](const timeline::ClipInstance& clip) -> std::optional<ClipLoc> {
        if (clip.linkId.empty()) return std::nullopt;
        for (const auto& partner : findLinkedLocs(m_project, clip.linkId, clip.id)) {
            if (seq.tracks[partner.trackIdx].type == timeline::TrackType::Audio) return partner;
        }
        return std::nullopt;
    };
    const std::optional<ClipLoc> incomingAudioLoc = findAudioMate(incoming);
    const std::optional<ClipLoc> outgoingAudioLoc = findAudioMate(outgoing);
    if ((incomingAudioLoc && seq.tracks[incomingAudioLoc->trackIdx].locked)
        || (outgoingAudioLoc && seq.tracks[outgoingAudioLoc->trackIdx].locked)) {
        setStatusMessage("Desbloqueie as faixas de áudio vinculadas para aplicar o dissolve.");
        return;
    }

    const bool hasExistingTransition = oldDuration > 0.0;
    if ((!incoming.transitionFromClipId.empty()
         && incoming.transitionFromClipId != outgoing.id)
        || (!outgoing.transitionToClipId.empty()
            && outgoing.transitionToClipId != incoming.id)) {
        setStatusMessage("Um dos clipes já está ligado a outra transição deste mesmo lado.");
        return;
    }
    if (hasExistingTransition
        && outgoing.transitionToClipId != incoming.id) {
        setStatusMessage("A relação entre os clipes mudou; remova o dissolve antes de reaplicar.");
        return;
    }
    if (incomingAudioLoc) {
        const auto& audio = seq.tracks[incomingAudioLoc->trackIdx].clips[incomingAudioLoc->clipIdx];
        if (!audio.transitionFromClipId.empty()
            && audio.transitionFromClipId != outgoing.id) {
            setStatusMessage("A faixa de áudio vinculada já participa de outro dissolve.");
            return;
        }
    }
    if (outgoingAudioLoc) {
        const auto& audio = seq.tracks[outgoingAudioLoc->trackIdx].clips[outgoingAudioLoc->clipIdx];
        if (!audio.transitionToClipId.empty()
            && audio.transitionToClipId != incoming.id) {
            setStatusMessage("A faixa de áudio vinculada já participa de outro dissolve.");
            return;
        }
    }

    if (incomingAudioLoc && outgoingAudioLoc) {
        const auto& incomingAudio = seq.tracks[incomingAudioLoc->trackIdx].clips[incomingAudioLoc->clipIdx];
        const auto& outgoingAudio = seq.tracks[outgoingAudioLoc->trackIdx].clips[outgoingAudioLoc->clipIdx];
        if (std::abs((incomingAudio.timelineStart.toSeconds() + oldDuration)
                     - outgoingAudio.timelineEnd().toSeconds()) > frameTolerance) {
            setStatusMessage("Os áudios vinculados precisam estar encostados para cruzar o som.");
            return;
        }
    }

    const double outgoingReserved = !outgoing.transitionFromClipId.empty()
        ? std::max(0.0, outgoing.transitionInSeconds) : 0.0;
    const double incomingReserved = !incoming.transitionToClipId.empty()
        ? std::max(0.0, incoming.transitionOutSeconds) : 0.0;
    double maxDuration = std::min({outgoing.duration.toSeconds() - outgoingReserved,
                                   incoming.duration.toSeconds() - incomingReserved,
                                   baseStart});
    if (incomingAudioLoc) {
        const auto& audio = seq.tracks[incomingAudioLoc->trackIdx].clips[incomingAudioLoc->clipIdx];
        const double reserved = !audio.transitionToClipId.empty()
            ? std::max(0.0, audio.transitionOutSeconds) : 0.0;
        maxDuration = std::min(maxDuration, audio.duration.toSeconds() - reserved);
    }
    if (outgoingAudioLoc) {
        const auto& audio = seq.tracks[outgoingAudioLoc->trackIdx].clips[outgoingAudioLoc->clipIdx];
        const double reserved = !audio.transitionFromClipId.empty()
            ? std::max(0.0, audio.transitionInSeconds) : 0.0;
        maxDuration = std::min(maxDuration, audio.duration.toSeconds() - reserved);
    }
    const int64_t maxFrames = static_cast<int64_t>(std::floor(maxDuration * fps + 1e-6));
    const int64_t requestedFrames = static_cast<int64_t>(std::llround(seconds * fps));
    const int64_t transitionFrames = std::min(maxFrames, requestedFrames);
    if (transitionFrames <= 0) {
        setStatusMessage("A duração do dissolve precisa ter ao menos um quadro.");
        return;
    }
    const double duration = static_cast<double>(transitionFrames) / fps;
    const double shift = oldDuration - duration;
    const double newStart = incoming.timelineStart.toSeconds() + shift;
    if (newStart < -1e-9) {
        setStatusMessage("Não há espaço antes do clipe para essa duração de dissolve.");
        return;
    }
    std::vector<ClipLoc> downstreamChain;
    if (!collectDownstreamChain(downstreamChain)) return;
    const std::vector<ClipLoc> downstreamLocations = collectShiftLocations(downstreamChain);
    if (!canShiftLocations(downstreamLocations, shift)) return;

    const std::string incomingLink = incoming.linkId;
    std::vector<ClipLoc> incomingPartners = findLinkedLocs(m_project, incomingLink, id);
    for (const auto& partner : incomingPartners) {
        if (seq.tracks[partner.trackIdx].locked) {
            setStatusMessage("Desbloqueie a faixa vinculada para aplicar o dissolve.");
            return;
        }
    }

    incoming.timelineStart = core::RationalTime::fromSeconds(
        std::max(0.0, newStart), incoming.timelineStart.timeBase());
    for (const auto& partner : incomingPartners) {
        auto& clip = seq.tracks[partner.trackIdx].clips[partner.clipIdx];
        clip.timelineStart = core::RationalTime::fromSeconds(
            clip.timelineStart.toSeconds() + shift, clip.timelineStart.timeBase());
    }
    shiftLocations(downstreamLocations, shift);
    auto setOutgoing = [&](timeline::ClipInstance& clip) {
        clip.transitionToClipId = incoming.id;
        clip.transitionOutSeconds = duration;
    };
    auto setIncoming = [&](timeline::ClipInstance& clip) {
        clip.transitionFromClipId = outgoing.id;
        clip.transitionInSeconds = duration;
    };
    setOutgoing(outgoing);
    setIncoming(incoming);
    if (outgoingAudioLoc) {
        setOutgoing(seq.tracks[outgoingAudioLoc->trackIdx].clips[outgoingAudioLoc->clipIdx]);
    }
    if (incomingAudioLoc) {
        setIncoming(seq.tracks[incomingAudioLoc->trackIdx].clips[incomingAudioLoc->clipIdx]);
    }

    refreshModelLists();
    selectClip(clipId);
    pushUndoSnapshot(before, "Aplicar Dissolve Cruzado", "dissolve:" + id);
    if (m_isPlaying) updateAudioPlayback(true);
    requestFrameDecode(true);
    setStatusMessage(QString("Dissolve cruzado aplicado: %1 s.").arg(duration, 0, 'f', 2));
}

void ProjectViewModel::clearSelection() {
    selectClip("");
}

void ProjectViewModel::moveClip(const QString& clipId, double newStartSeconds) {
    core::PerformanceSpan performanceSpan("ui.moveClip");
    moveClipGroup(clipId, newStartSeconds, -1);
}

void ProjectViewModel::moveClipToTrack(const QString& clipId, double newStartSeconds, int targetTrackIndex) {
    core::PerformanceSpan performanceSpan("ui.moveClipToTrack");
    const auto& seq = m_project.activeSequence();
    if (targetTrackIndex < 0 || targetTrackIndex >= static_cast<int>(seq.tracks.size())) return;
    moveClipGroup(clipId, newStartSeconds, targetTrackIndex);
}

void ProjectViewModel::moveClipGroup(const QString& clipId, double newStartSeconds, int targetTrackIndex) {
    if (!std::isfinite(newStartSeconds)) return;
    const std::string idStr = clipId.toStdString();
    ClipLoc loc;
    if (!findClipLoc(m_project, idStr, loc)) return;
    auto& seq = m_project.activeSequence();
    const size_t sourceTrack = loc.trackIdx;
    size_t target = sourceTrack;
    if (targetTrackIndex >= 0) {
        if (targetTrackIndex >= static_cast<int>(seq.tracks.size())) return;
        target = static_cast<size_t>(targetTrackIndex);
    }
    if (target != sourceTrack) {
        if (seq.tracks[target].type != seq.tracks[sourceTrack].type) {
            setStatusMessage("Áudio só pode ir para faixas de áudio e vídeo para faixas de vídeo.");
            return;
        }
        if (seq.tracks[target].locked) return;
    }
    if (seq.tracks[sourceTrack].locked) return;

    const auto& primaryClip = seq.tracks[sourceTrack].clips[loc.clipIdx];
    const std::string link = primaryClip.linkId;
    const auto partners = findLinkedLocs(m_project, link, idStr);
    double earliest = primaryClip.timelineStart.toSeconds();
    std::vector<std::string> groupIds{idStr};
    for (const auto& p : partners) {
        const auto& partnerTrack = seq.tracks[p.trackIdx];
        if (partnerTrack.locked) {
            setStatusMessage("Desbloqueie a faixa vinculada para mover este clipe.");
            return;
        }
        const auto& partner = partnerTrack.clips[p.clipIdx];
        earliest = std::min(earliest, partner.timelineStart.toSeconds());
        groupIds.push_back(partner.id);
    }
    double targetStart = std::max(0.0, newStartSeconds);
    {
        const double halfFrame = 0.5 / std::max(1.0, seq.fps.toDouble());
        const double clipLength = primaryClip.duration.toSeconds();
        std::vector<double> anchors{0.0, m_currentTime.toSeconds()};
        const std::unordered_set<std::string> group(groupIds.begin(), groupIds.end());
        for (const auto& track : seq.tracks) {
            for (const auto& other : track.clips) {
                if (group.contains(other.id)) continue;
                anchors.push_back(other.timelineStart.toSeconds());
                anchors.push_back(other.timelineEnd().toSeconds());
            }
        }
        std::optional<double> snapped;
        double bestDistance = halfFrame;
        for (const double anchor : anchors) {
            if (std::abs(targetStart - anchor) < bestDistance) {
                bestDistance = std::abs(targetStart - anchor); snapped = anchor;
            }
            if (std::abs(targetStart + clipLength - anchor) < bestDistance) {
                bestDistance = std::abs(targetStart + clipLength - anchor); snapped = anchor - clipLength;
            }
        }
        targetStart = std::max(0.0, snapped ? *snapped : snapToFrame(targetStart, seq.fps));
    }
    double delta = targetStart - primaryClip.timelineStart.toSeconds();
    if (earliest + delta < 0.0) delta = -earliest;
    if (std::abs(delta) < 1e-4 && target == sourceTrack) return;

    auto before = m_project;
    clearTransitionsTouching(m_project, groupIds, EdgeBoth);
    auto shift = [delta](timeline::ClipInstance& clip) {
        clip.timelineStart = core::RationalTime::fromSeconds(
            std::max(0.0, clip.timelineStart.toSeconds() + delta), clip.timelineStart.timeBase());
    };
    for (const auto& p : partners) shift(seq.tracks[p.trackIdx].clips[p.clipIdx]);
    shift(seq.tracks[sourceTrack].clips[loc.clipIdx]);
    if (target != sourceTrack) {
        auto moving = std::move(seq.tracks[sourceTrack].clips[loc.clipIdx]);
        seq.tracks[sourceTrack].clips.erase(seq.tracks[sourceTrack].clips.begin()
                                            + static_cast<std::ptrdiff_t>(loc.clipIdx));
        seq.tracks[target].clips.push_back(std::move(moving));
    }

    const std::unordered_set<std::string> keep(groupIds.begin(), groupIds.end());
    std::unordered_map<std::string, std::string> rightLinks;
    for (const auto& id : groupIds) {
        ClipLoc moved;
        if (!findClipLoc(m_project, id, moved)) continue;
        const auto& clip = seq.tracks[moved.trackIdx].clips[moved.clipIdx];
        const double start = clip.timelineStart.toSeconds();
        const double end = clip.timelineEnd().toSeconds();
        carveTrackRange(seq.tracks[moved.trackIdx], start, end, keep, rightLinks);
    }
    resolveResidualOverlaps(m_project);
    clearDanglingLinks();

    if (m_decodeWorker) m_decodeWorker->clearPrefetch();
    m_lastRenderedClipId.clear();
    m_currentPlayingAudioClipId.clear();
    refreshModelLists();
    revalidateSelection();
    pushUndoSnapshot(before, target != sourceTrack ? "Mover Clipe entre Faixas" : "Mover Clipe");
    if (m_isPlaying) updateAudioPlayback(true);
    requestFrameDecode(true);
}

namespace {

std::pair<double, double> neighborBounds(const timeline::Track& track,
                                         const timeline::ClipInstance& clip) {
    const double cs = clip.timelineStart.toSeconds();
    const double ce = clip.timelineEnd().toSeconds();
    double previousEnd = 0.0;
    double nextStart = std::numeric_limits<double>::infinity();
    for (const auto& other : track.clips) {
        if (other.id == clip.id || isTransitionPair(other, clip)) continue;
        const double os = other.timelineStart.toSeconds();
        const double oe = other.timelineEnd().toSeconds();
        if (os < cs - kEditEpsilon) {
            previousEnd = std::max(previousEnd, std::min(oe, cs));
        } else {
            nextStart = std::min(nextStart, std::max(os, ce));
        }
    }
    return {previousEnd, nextStart};
}

}

void ProjectViewModel::trimClipStart(const QString& clipId, double newStartSeconds) {
    core::PerformanceSpan performanceSpan("ui.trimClipStart");
    if (!std::isfinite(newStartSeconds)) return;
    std::string idStr = clipId.toStdString();
    auto before = m_project;
    ClipLoc loc;
    if (!findClipLoc(m_project, idStr, loc)) return;
    auto& seq = m_project.activeSequence();
    if (seq.tracks[loc.trackIdx].locked) return;
    auto& cl = seq.tracks[loc.trackIdx].clips[loc.clipIdx];
    const std::string link = cl.linkId;
    const auto partners = findLinkedLocs(m_project, link, idStr);
    for (const auto& p : partners) {
        if (seq.tracks[p.trackIdx].locked) {
            setStatusMessage("Desbloqueie a faixa vinculada para ajustar este clipe.");
            return;
        }
    }
    bool transitionAtEdge = hasTransitionAtEdge(cl, EdgeStart);
    for (const auto& p : partners) {
        transitionAtEdge = transitionAtEdge
            || hasTransitionAtEdge(seq.tracks[p.trackIdx].clips[p.clipIdx], EdgeStart);
    }
    if (transitionAtEdge) {
        setStatusMessage("Remova o dissolve desta borda antes de ajustar o início do clipe.");
        return;
    }
    double currentStart = cl.timelineStart.toSeconds();
    double currentEnd = cl.timelineEnd().toSeconds();
    double targetStart = std::max(0.0, std::min(snapToFrame(newStartSeconds, seq.fps), currentEnd - 0.1));
    double deltaSec = targetStart - currentStart;
    if (std::abs(deltaSec) < 1e-9) return;

    auto deltaRangeFor = [this, &seq](size_t trackIdx, const timeline::ClipInstance& c) {
        const double cs = c.timelineStart.toSeconds();
        const double ce = c.timelineEnd().toSeconds();
        const double speed = (c.speed > 0.001) ? c.speed : 1.0;
        double lo = -cs;
        double hi = ce - 0.1 - cs;
        const auto* asset = c.isText ? nullptr : m_project.findAsset(c.assetId);
        const bool stillOrText = c.isText || (asset && timeline::isStillImagePath(asset->filePath));
        if (asset && !stillOrText) {
            hi = std::min(hi, std::max(0.0, asset->duration.toSeconds() - c.sourceIn.toSeconds()) / speed);
        }
        if (!stillOrText) lo = std::max(lo, -c.sourceIn.toSeconds() / speed);
        const auto bounds = neighborBounds(seq.tracks[trackIdx], c);
        lo = std::max(lo, bounds.first - cs);
        return std::pair<double, double>(lo, hi);
    };

    auto range = deltaRangeFor(loc.trackIdx, cl);
    double lo = range.first;
    double hi = range.second;
    for (const auto& p : partners) {
        auto pRange = deltaRangeFor(p.trackIdx, seq.tracks[p.trackIdx].clips[p.clipIdx]);
        lo = std::max(lo, pRange.first);
        hi = std::min(hi, pRange.second);
    }
    const double effectiveDelta = (lo <= hi) ? std::clamp(deltaSec, lo, hi) : 0.0;
    if (std::abs(effectiveDelta) < 1e-9) return;

    auto applyLeft = [](timeline::ClipInstance& c, double dSec) {
        double cs = c.timelineStart.toSeconds();
        double ce = c.timelineEnd().toSeconds();
        double ts = std::max(0.0, std::min(cs + dSec, ce - 0.1));
        double d = ts - cs;
        const double speed = (c.speed > 0.001) ? c.speed : 1.0;
        double newDuration = std::max(0.1, c.duration.toSeconds() - d);
        c.timelineStart = core::RationalTime::fromSeconds(ts, c.timelineStart.timeBase());
        c.duration = core::RationalTime::fromSeconds(newDuration, c.duration.timeBase());
        double newSourceIn = std::max(0.0, c.sourceIn.toSeconds() + d * speed);
        c.sourceIn = core::RationalTime::fromSeconds(newSourceIn, c.sourceIn.timeBase());
        if (c.fadeInSeconds > newDuration) c.fadeInSeconds = newDuration;
        if (c.fadeOutSeconds > newDuration) c.fadeOutSeconds = newDuration;
    };
    applyLeft(cl, effectiveDelta);
    for (const auto& p : partners) applyLeft(seq.tracks[p.trackIdx].clips[p.clipIdx], effectiveDelta);
    resolveResidualOverlaps(m_project);
    if (m_decodeWorker) {
        m_decodeWorker->clearPrefetch();
    }
    m_lastRenderedClipId.clear();
    m_currentPlayingAudioClipId.clear();
    refreshModelLists();
    revalidateSelection();
    pushUndoSnapshot(before, "Ajustar Início");
    requestFrameDecode(true);
}

void ProjectViewModel::trimClipEnd(const QString& clipId, double newDurationSeconds) {
    core::PerformanceSpan performanceSpan("ui.trimClipEnd");
    if (!std::isfinite(newDurationSeconds)) return;
    std::string idStr = clipId.toStdString();
    auto before = m_project;
    ClipLoc loc;
    if (!findClipLoc(m_project, idStr, loc)) return;
    auto& seq = m_project.activeSequence();
    if (seq.tracks[loc.trackIdx].locked) return;
    auto& cl = seq.tracks[loc.trackIdx].clips[loc.clipIdx];
    const std::string link = cl.linkId;
    const auto partners = findLinkedLocs(m_project, link, idStr);
    for (const auto& p : partners) {
        if (seq.tracks[p.trackIdx].locked) {
            setStatusMessage("Desbloqueie a faixa vinculada para ajustar este clipe.");
            return;
        }
    }
    bool transitionAtEdge = hasTransitionAtEdge(cl, EdgeEnd);
    for (const auto& p : partners) {
        transitionAtEdge = transitionAtEdge
            || hasTransitionAtEdge(seq.tracks[p.trackIdx].clips[p.clipIdx], EdgeEnd);
    }
    if (transitionAtEdge) {
        setStatusMessage("Remova o dissolve desta borda antes de ajustar o fim do clipe.");
        return;
    }
    auto maxDurFor = [this, &seq](size_t trackIdx, const timeline::ClipInstance& c) {
        double maxDur = 36000.0;
        if (!c.isText) {
            const auto* asset = m_project.findAsset(c.assetId);
            if (asset && !timeline::isStillImagePath(asset->filePath)) {
                const double speed = (c.speed > 0.001) ? c.speed : 1.0;
                maxDur = std::max(0.1, (asset->duration.toSeconds() - c.sourceIn.toSeconds()) / speed);
            }
        }
        const auto bounds = neighborBounds(seq.tracks[trackIdx], c);
        maxDur = std::min(maxDur, std::max(c.duration.toSeconds(),
                                           bounds.second - c.timelineStart.toSeconds()));
        return maxDur;
    };
    double maxDelta = maxDurFor(loc.trackIdx, cl) - cl.duration.toSeconds();
    double minDelta = 0.1 - cl.duration.toSeconds();
    for (const auto& p : partners) {
        const auto& partner = seq.tracks[p.trackIdx].clips[p.clipIdx];
        maxDelta = std::min(maxDelta, maxDurFor(p.trackIdx, partner) - partner.duration.toSeconds());
        minDelta = std::max(minDelta, 0.1 - partner.duration.toSeconds());
    }
    const double clipStart = cl.timelineStart.toSeconds();
    const double snappedDuration = snapToFrame(clipStart + newDurationSeconds, seq.fps) - clipStart;
    const double requestedDelta = snappedDuration - cl.duration.toSeconds();
    const double appliedDelta = (minDelta <= maxDelta) ? std::clamp(requestedDelta, minDelta, maxDelta) : 0.0;
    double targetDuration = cl.duration.toSeconds() + appliedDelta;
    if (std::abs(targetDuration - cl.duration.toSeconds()) < 1e-9) return;
    auto applyDuration = [](timeline::ClipInstance& c, double dur) {
        c.duration = core::RationalTime::fromSeconds(dur, c.duration.timeBase());
        if (c.fadeInSeconds > dur) c.fadeInSeconds = dur;
        if (c.fadeOutSeconds > dur) c.fadeOutSeconds = dur;
    };
    const double delta = targetDuration - cl.duration.toSeconds();
    applyDuration(cl, targetDuration);
    for (const auto& p : partners) {
        auto& partner = seq.tracks[p.trackIdx].clips[p.clipIdx];
        applyDuration(partner, std::max(0.1, partner.duration.toSeconds() + delta));
    }
    resolveResidualOverlaps(m_project);
    if (m_decodeWorker) {
        m_decodeWorker->clearPrefetch();
    }
    m_lastRenderedClipId.clear();
    m_currentPlayingAudioClipId.clear();
    refreshModelLists();
    revalidateSelection();
    pushUndoSnapshot(before, "Ajustar Fim");
    requestFrameDecode(true);
}

QVariantMap ProjectViewModel::snapClipMove(double candidateStartSec, double durationSec, const QString& clipId, double pixelsPerSecond) {
    if (!std::isfinite(candidateStartSec) || !std::isfinite(durationSec) || durationSec < 0.0
        || !std::isfinite(pixelsPerSecond) || pixelsPerSecond <= 0.0) {
        return noSnapResult(candidateStartSec, true);
    }
    QVariantMap result;
    const double thresholdPx = 26.0;
    const double thresholdSec = thresholdPx / std::max(1.0, pixelsPerSecond);

    std::vector<double> anchors;
    anchors.push_back(0.0);
    anchors.push_back(m_currentTime.toSeconds());

    std::string idStr = clipId.toStdString();
    const auto& seq = m_project.activeSequence();
    for (const auto& trk : seq.tracks) {
        for (const auto& cl : trk.clips) {
            if (!idStr.empty() && cl.id == idStr) {
                continue;
            }
            anchors.push_back(cl.timelineStart.toSeconds());
            anchors.push_back(cl.timelineEnd().toSeconds());
        }
    }

    double bestSnappedStart = candidateStartSec;
    double bestSnapLine = -1.0;
    double bestDiff = thresholdSec;

    for (double a : anchors) {
        double diffStart = std::abs(candidateStartSec - a);
        if (diffStart < bestDiff) {
            bestDiff = diffStart;
            bestSnappedStart = a;
            bestSnapLine = a;
        }

        double candidateEndSec = candidateStartSec + durationSec;
        double diffEnd = std::abs(candidateEndSec - a);
        if (diffEnd < bestDiff) {
            bestDiff = diffEnd;
            bestSnappedStart = a - durationSec;
            bestSnapLine = a;
        }
    }

    if (bestSnappedStart < 0.0) {
        bestSnappedStart = 0.0;
    }

    result["snappedTime"] = bestSnappedStart;
    result["snapLine"] = bestSnapLine;
    result["snapped"] = (bestSnapLine >= 0.0);
    return result;
}

QVariantMap ProjectViewModel::snapTrimLeft(double candidateStartSec, double originalEndSec, const QString& clipId, double pixelsPerSecond) {
    if (!std::isfinite(candidateStartSec) || !std::isfinite(originalEndSec)
        || !std::isfinite(pixelsPerSecond) || pixelsPerSecond <= 0.0) {
        return noSnapResult(candidateStartSec, true);
    }
    QVariantMap result;
    const double thresholdPx = 26.0;
    const double thresholdSec = thresholdPx / std::max(1.0, pixelsPerSecond);

    std::vector<double> anchors;
    anchors.push_back(0.0);
    anchors.push_back(m_currentTime.toSeconds());

    std::string idStr = clipId.toStdString();
    const auto& seq = m_project.activeSequence();
    for (const auto& trk : seq.tracks) {
        for (const auto& cl : trk.clips) {
            if (!idStr.empty() && cl.id == idStr) {
                continue;
            }
            anchors.push_back(cl.timelineStart.toSeconds());
            anchors.push_back(cl.timelineEnd().toSeconds());
        }
    }

    double bestSnapped = candidateStartSec;
    double bestSnapLine = -1.0;
    double bestDiff = thresholdSec;

    for (double a : anchors) {
        if (a >= originalEndSec - 0.05) {
            continue;
        }
        double diff = std::abs(candidateStartSec - a);
        if (diff < bestDiff) {
            bestDiff = diff;
            bestSnapped = a;
            bestSnapLine = a;
        }
    }

    if (bestSnapped < 0.0) {
        bestSnapped = 0.0;
    }

    result["snappedTime"] = bestSnapped;
    result["snapLine"] = bestSnapLine;
    result["snapped"] = (bestSnapLine >= 0.0);
    return result;
}

QVariantMap ProjectViewModel::snapTrimRight(double candidateEndSec, double originalStartSec, const QString& clipId, double pixelsPerSecond) {
    if (!std::isfinite(candidateEndSec) || !std::isfinite(originalStartSec)
        || !std::isfinite(pixelsPerSecond) || pixelsPerSecond <= 0.0) {
        return noSnapResult(candidateEndSec);
    }
    QVariantMap result;
    const double thresholdPx = 26.0;
    const double thresholdSec = thresholdPx / std::max(1.0, pixelsPerSecond);

    std::vector<double> anchors;
    anchors.push_back(m_currentTime.toSeconds());

    std::string idStr = clipId.toStdString();
    const auto& seq = m_project.activeSequence();
    for (const auto& trk : seq.tracks) {
        for (const auto& cl : trk.clips) {
            if (!idStr.empty() && cl.id == idStr) {
                continue;
            }
            anchors.push_back(cl.timelineStart.toSeconds());
            anchors.push_back(cl.timelineEnd().toSeconds());
        }
    }

    double bestSnapped = candidateEndSec;
    double bestSnapLine = -1.0;
    double bestDiff = thresholdSec;

    for (double a : anchors) {
        if (a <= originalStartSec + 0.05) {
            continue;
        }
        double diff = std::abs(candidateEndSec - a);
        if (diff < bestDiff) {
            bestDiff = diff;
            bestSnapped = a;
            bestSnapLine = a;
        }
    }

    result["snappedTime"] = bestSnapped;
    result["snapLine"] = bestSnapLine;
    result["snapped"] = (bestSnapLine >= 0.0);
    return result;
}

QVariantMap ProjectViewModel::snapPlayhead(double candidateSec, double pixelsPerSecond) {
    if (!std::isfinite(candidateSec) || !std::isfinite(pixelsPerSecond) || pixelsPerSecond <= 0.0) {
        return noSnapResult(candidateSec, true);
    }
    QVariantMap result;
    const double thresholdPx = 18.0;
    const double thresholdSec = thresholdPx / std::max(1.0, pixelsPerSecond);

    std::vector<double> anchors;
    anchors.push_back(0.0);

    const auto& seq = m_project.activeSequence();
    for (const auto& trk : seq.tracks) {
        for (const auto& cl : trk.clips) {
            anchors.push_back(cl.timelineStart.toSeconds());
            anchors.push_back(cl.timelineEnd().toSeconds());
        }
    }

    double bestSnapped = candidateSec;
    double bestSnapLine = -1.0;
    double bestDiff = thresholdSec;

    for (double a : anchors) {
        double diff = std::abs(candidateSec - a);
        if (diff < bestDiff) {
            bestDiff = diff;
            bestSnapped = a;
            bestSnapLine = a;
        }
    }

    if (bestSnapped < 0.0) {
        bestSnapped = 0.0;
    }

    result["snappedTime"] = bestSnapped;
    result["snapLine"] = bestSnapLine;
    result["snapped"] = (bestSnapLine >= 0.0);
    return result;
}

bool ProjectViewModel::isSelectedClipText() const {
    return m_selectedClipProps.value("isText", false).toBool();
}

QString ProjectViewModel::selectedClipTextContent() const {
    return m_selectedClipProps.value("textContent", "").toString();
}

void ProjectViewModel::setSelectedClipTextContent(const QString& txt) {
    if (!m_selectedClipId.isEmpty()) {
        updateClipText(m_selectedClipId, txt);
    }
}

int ProjectViewModel::selectedClipTextFontSize() const {
    return m_selectedClipProps.value("textFontSize", 48).toInt();
}

void ProjectViewModel::setSelectedClipTextFontSize(int size) {
    if (!m_selectedClipId.isEmpty()) {
        updateClipTextFontSize(m_selectedClipId, size);
    }
}

QString ProjectViewModel::selectedClipTextFontFamily() const {
    return m_selectedClipProps.value("textFontFamily", "Segoe UI").toString();
}

void ProjectViewModel::setSelectedClipTextFontFamily(const QString& family) {
    if (!m_selectedClipId.isEmpty()) {
        updateClipTextFontFamily(m_selectedClipId, family);
    }
}

int ProjectViewModel::selectedClipTextInAnimation() const {
    return m_selectedClipProps.value("textInAnimation", 0).toInt();
}

void ProjectViewModel::setSelectedClipTextInAnimation(int anim) {
    if (!m_selectedClipId.isEmpty()) {
        updateClipTextInAnimation(m_selectedClipId, anim);
    }
}

int ProjectViewModel::selectedClipTextOutAnimation() const {
    return m_selectedClipProps.value("textOutAnimation", 0).toInt();
}

void ProjectViewModel::setSelectedClipTextOutAnimation(int anim) {
    if (!m_selectedClipId.isEmpty()) {
        updateClipTextOutAnimation(m_selectedClipId, anim);
    }
}

QStringList ProjectViewModel::availableFontFamilies() const {
    if (!m_availableFontsLoaded) {
        m_availableFontsLoaded = true;
        m_availableFontFamilies = QFontDatabase::families();
        const int preferredIdx = m_availableFontFamilies.indexOf("Segoe UI");
        if (preferredIdx > 0) {
            m_availableFontFamilies.move(preferredIdx, 0);
        }
    }
    return m_availableFontFamilies;
}

void ProjectViewModel::addTextClip(const QString& text, double durationSec) {
    addTextClipAtTime(text, durationSec, m_currentTime.toSeconds());
}

void ProjectViewModel::addTextClipAtTime(const QString& text, double durationSec, double startSeconds,
                                          int trackIndex) {
    core::PerformanceSpan performanceSpan("ui.addTextClipAtTime");
    if (!std::isfinite(startSeconds) || !std::isfinite(durationSec)) return;
    auto& seq = m_project.activeSequence();
    if (seq.tracks.empty()) return;

    std::optional<size_t> preferred;
    if (trackIndex >= 0 && trackIndex < static_cast<int>(seq.tracks.size())
        && seq.tracks[static_cast<size_t>(trackIndex)].type == timeline::TrackType::Video
        && !seq.tracks[static_cast<size_t>(trackIndex)].locked) {
        preferred = static_cast<size_t>(trackIndex);
    } else {
        for (size_t i = 0; i < seq.tracks.size(); ++i) {
            if (seq.tracks[i].type == timeline::TrackType::Video && !seq.tracks[i].locked) {
                preferred = i;
                break;
            }
        }
    }

    auto before = m_project;
    const double start = trackIndex >= 0 ? snapToFrame(std::max(0.0, startSeconds), seq.fps)
                                         : std::max(0.0, startSeconds);
    double duration = std::max(1.0, durationSec);
    const bool explicitTrack = preferred && trackIndex >= 0 && *preferred == static_cast<size_t>(trackIndex);
    if (explicitTrack && !trackRangeFree(seq.tracks[*preferred], start, start + duration)) {
        double gapEnd = std::numeric_limits<double>::infinity();
        bool startFree = true;
        for (const auto& clip : seq.tracks[*preferred].clips) {
            const double cs = clip.timelineStart.toSeconds();
            const double ce = clip.timelineEnd().toSeconds();
            if (cs <= start + kEditEpsilon && ce > start + kEditEpsilon) startFree = false;
            if (cs > start + kEditEpsilon) gapEnd = std::min(gapEnd, cs);
        }
        if (startFree && gapEnd - start >= 1.0) duration = gapEnd - start;
    }
    const size_t videoTrkIdx = freeTrackFor(m_project, timeline::TrackType::Video,
                                            start, start + duration, preferred);

    timeline::ClipInstance clip;
    clip.id = core::Uuid::generate();
    clip.name = "Texto: " + (text.isEmpty() ? "Título" : text.left(14).toStdString());
    clip.isText = true;
    clip.textContent = text.isEmpty() ? "SEU TÍTULO AQUI" : text.toStdString();
    clip.textFontSize = 54;
    clip.textColor = "#FFFFFF";
    clip.textFontFamily = "Segoe UI";
    clip.textInAnimation = 0;
    clip.textOutAnimation = 0;
    clip.timelineStart = core::RationalTime::fromSeconds(start, m_currentTime.timeBase());
    clip.duration = core::RationalTime::fromSeconds(duration, core::Rational(1, 120000));
    clip.sourceIn = core::RationalTime(0, core::Rational(1, 120000));
    clip.fadeInSeconds = std::min(0.5, duration / 2.0);
    clip.fadeOutSeconds = std::min(0.5, duration / 2.0);

    std::string newId = clip.id;
    m_project.addClipToTrack(videoTrkIdx, std::move(clip));

    pushUndoSnapshot(before, "Adicionar Texto");
    refreshModelLists();
    selectClip(QString::fromStdString(newId));
    requestFrameDecode(true);
}

void ProjectViewModel::editTextClip(const QString& clipId,const char* description,
                                  const std::function<void(timeline::ClipInstance&)>& edit) {
    ClipLoc location;
    if(!findClipLoc(m_project,clipId.toStdString(),location)) return;
    auto& track=m_project.activeSequence().tracks[location.trackIdx];
    if(track.locked || !track.clips[location.clipIdx].isText) return;
    auto candidate=track.clips[location.clipIdx]; edit(candidate);
    if(candidate==track.clips[location.clipIdx]) return;
    invalidatePreparedClip(clipId);
    auto before=m_project; track.clips[location.clipIdx]=std::move(candidate);
    pushUndoSnapshot(before,description,std::string(description)+":"+clipId.toStdString());
    if(m_selectedClipId==clipId) selectClip(clipId);
    refreshModelLists(false); requestFrameDecode(false);
}
void ProjectViewModel::updateClipText(const QString& clipId,const QString& text) {
    core::PerformanceSpan performanceSpan("ui.updateClipText");
    editTextClip(clipId,"Editar Texto",[&](auto& clip) {
        clip.textContent=text.toStdString(); clip.name="Texto: "+(text.isEmpty()?std::string("Título"):text.left(14).toStdString());
    });
}
void ProjectViewModel::updateClipTextFontSize(const QString& clipId,int size) {
    core::PerformanceSpan performanceSpan("ui.updateClipTextFontSize");
    editTextClip(clipId,"Tamanho da Fonte",[&](auto& clip) { clip.textFontSize=std::clamp(size,12,200); });
}
void ProjectViewModel::updateClipTextFontFamily(const QString& clipId,const QString& family) {
    core::PerformanceSpan performanceSpan("ui.updateClipTextFontFamily");
    const auto resolved=family.trimmed(); if(!availableFontFamilies().contains(resolved)) return;
    editTextClip(clipId,"Fonte do Texto",[&](auto& clip) { clip.textFontFamily=resolved.toStdString(); });
}
void ProjectViewModel::updateClipTextColor(const QString& clipId,const QString& color) {
    core::PerformanceSpan performanceSpan("ui.updateClipTextColor");
    auto resolved=color.trimmed(); if(!resolved.startsWith('#')) resolved.prepend('#');
    const QColor validated(resolved);
    if(!validated.isValid() || validated.spec()!=QColor::Rgb || resolved.size()!=7) return;
    editTextClip(clipId,"Cor do Texto",[&](auto& clip) { clip.textColor=resolved.toStdString(); });
}
void ProjectViewModel::updateClipTextInAnimation(const QString& clipId,int animation) {
    editTextClip(clipId,"Animação de Entrada do Texto",[&](auto& clip) { clip.textInAnimation=std::clamp(animation,0,6); });
}
void ProjectViewModel::updateClipTextOutAnimation(const QString& clipId,int animation) {
    editTextClip(clipId,"Animação de Saída do Texto",[&](auto& clip) { clip.textOutAnimation=std::clamp(animation,0,6); });
}
void ProjectViewModel::newProject() {
    resetBackgroundWork();
    finishTextTransform(true);
    finishFadeEdit(true);
    discardAutosaveRecovery();
    stopPlaybackClock();
    m_isPlaying = false;
    if (m_audioPlayer) {
        m_audioPlayer->stop();
    }
    m_currentPlayingAudioFile.clear();
    emit playingChanged();

    m_project = timeline::Project("Novo Projeto");
    clearAudioWaveforms();
    setLastProjectPath(QString());
    loadDefaultProjectSettings();
    const bool hadUnsavedChanges = m_projectDirty;
    m_projectDirty = false;
    m_autosavePending = false;
    if (hadUnsavedChanges) emit unsavedChangesChanged();

    clearRamCache();
    m_undoStack.clear();
    m_cleanHistorySerial = 0;
    m_untrackedChanges = false;
    m_currentTime = core::RationalTime(0, core::Rational(1, 30));
    m_selectedClipId.clear();
    m_selectedLinkedClipId.clear();
    m_selectedClipProps.clear();
    m_lastRenderedClipId.clear();
    m_lastPreviewLayerSignature.clear();
     
    m_clipboard.reset();
    m_clipboardLinked.reset();
    m_clipboardTrackType = "video";
    m_clipboardLinkedTrackType = "audio";
    m_clipboardTrackId.clear();
    m_clipboardLinkedTrackId.clear();
    setStatusMessage("Novo projeto criado.");

    refreshModelLists();
    requestFrameDecode();
    emit projectChanged();
    emit assetsChanged();
    emit selectionChanged();
    emit positionChanged();
    emit historyChanged();
}

void ProjectViewModel::importMedia(const QString& fileUrlOrPath) {
    auto result = probeMediaAsset(cleanUrl(fileUrlOrPath));
    if (!result) { setStatusMessage("Falha ao importar: " + QString::fromStdString(result.error())); return; }
    acceptImportedAsset(std::move(result.value()));
}
void ProjectViewModel::addClip(const QString& assetId, int trackIndex, double startSeconds) {
    const auto* asset = m_project.findAsset(assetId.toStdString());
    if (!asset || !std::isfinite(startSeconds)) return;

    auto before = m_project;
    auto& seq = m_project.activeSequence();
    if (trackIndex < 0 || trackIndex >= static_cast<int>(seq.tracks.size())) return;

    const timeline::MediaAsset assetCopy = *asset;
    const core::RationalTime assetDur =
        (assetCopy.duration.toSeconds() > 0.0)
            ? assetCopy.duration
            : core::RationalTime::fromSeconds(5.0, core::Rational(1, 120000));
    const double start = std::max(0.0, startSeconds);
    const double end = start + assetDur.toSeconds();
    timeline::TrackType type = seq.tracks[static_cast<size_t>(trackIndex)].type;
    if (!assetCopy.hasVideo && assetCopy.hasAudio) type = timeline::TrackType::Audio;
    if (assetCopy.hasVideo && !assetCopy.hasAudio) type = timeline::TrackType::Video;
    const std::optional<size_t> preferred = (seq.tracks[static_cast<size_t>(trackIndex)].type == type)
        ? std::optional<size_t>(static_cast<size_t>(trackIndex)) : std::nullopt;
    const size_t trk = freeTrackFor(m_project, type, start, end, preferred);

    timeline::ClipInstance clip;
    clip.id = core::Uuid::generate();
    const QString insertedClipId = QString::fromStdString(clip.id);
    clip.assetId = assetCopy.id;
    clip.name = assetCopy.fileName;
    clip.timelineStart = core::RationalTime::fromSeconds(start, assetDur.timeBase());
    clip.duration = assetDur;
    clip.sourceIn = core::RationalTime(0, assetDur.timeBase());
    clip.fadeInSeconds = 0.0;
    clip.fadeOutSeconds = 0.0;

    const bool wantsLinkedAudio = assetCopy.hasAudio && type == timeline::TrackType::Video;
    std::string newLink;
    if (wantsLinkedAudio) {
        newLink = core::Uuid::generate();
        clip.linkId = newLink;
    }
    m_project.addClipToTrack(trk, std::move(clip));

    if (wantsLinkedAudio) {
        std::optional<size_t> audioPreferred;
        const auto& tracks = m_project.activeSequence().tracks;
        for (size_t i = 0; i < tracks.size(); ++i) {
            if (tracks[i].type == timeline::TrackType::Audio && !tracks[i].locked) {
                audioPreferred = i;
                break;
            }
        }
        const size_t linkedAudioTrack = freeTrackFor(m_project, timeline::TrackType::Audio,
                                                     start, end, audioPreferred);
        timeline::ClipInstance audioClip;
        audioClip.id = core::Uuid::generate();
        audioClip.assetId = assetCopy.id;
        audioClip.name = assetCopy.fileName;
        audioClip.linkId = newLink;
        audioClip.timelineStart = core::RationalTime::fromSeconds(start, assetDur.timeBase());
        audioClip.duration = assetDur;
        audioClip.sourceIn = core::RationalTime(0, assetDur.timeBase());
        m_project.addClipToTrack(linkedAudioTrack, std::move(audioClip));
    }

    pushUndoSnapshot(before, "Adicionar Clipe");
    refreshModelLists();
    selectClip(insertedClipId);
    requestFrameDecode(true);
}

void ProjectViewModel::splitAtPlayhead() {
    core::PerformanceSpan performanceSpan("ui.splitAtPlayhead");
    auto& seq = m_project.activeSequence();
    const auto splitTime = m_currentTime;
    auto splitAt = [&](size_t trkIdx, const std::string& id) {
        auto before = m_project;
        if (!splitClipPair(trkIdx, id, splitTime)) return;
        if (m_decodeWorker) m_decodeWorker->clearPrefetch();
        m_lastRenderedClipId.clear();
        m_currentPlayingAudioClipId.clear();
        refreshModelLists();
        revalidateSelection();
        pushUndoSnapshot(before, "Dividir Clipe");
        requestFrameDecode(true);
    };
    if (!m_selectedClipId.isEmpty()) {
        ClipLoc loc;
        if (findClipLoc(m_project, m_selectedClipId.toStdString(), loc)) {
            const auto& track = seq.tracks[loc.trackIdx];
            const auto& clip = track.clips[loc.clipIdx];
            if (track.locked) {
                setStatusMessage("A faixa do clipe selecionado está bloqueada.");
                return;
            }
            if (!clip.contains(splitTime) || splitTime == clip.timelineStart) {
                setStatusMessage("Posicione o pino sobre o clipe selecionado para dividi-lo.");
                return;
            }
            splitAt(loc.trackIdx, clip.id);
            return;
        }
    }
    for (size_t trkIdx = 0; trkIdx < seq.tracks.size(); ++trkIdx) {
        if (seq.tracks[trkIdx].locked) continue;
        for (const auto& clip : seq.tracks[trkIdx].clips) {
            if (clip.contains(splitTime) && splitTime != clip.timelineStart) {
                splitAt(trkIdx, clip.id);
                return;
            }
        }
    }
}

void ProjectViewModel::splitClipAtTime(const QString& clipId, double seconds) {
    core::PerformanceSpan performanceSpan("ui.splitClipAtTime");
    if (!std::isfinite(seconds) || seconds <= 0.0) return;
    std::string idStr = clipId.toStdString();
    auto& seq = m_project.activeSequence();
    ClipLoc loc;
    if (!findClipLoc(m_project, idStr, loc)) return;
    const auto& clip = seq.tracks[loc.trackIdx].clips[loc.clipIdx];
    const core::RationalTime clipStart = clip.timelineStart;
    const core::RationalTime clipEnd = clip.timelineEnd();
    auto splitTime = core::RationalTime::fromSeconds(snapToFrame(seconds, seq.fps), clipStart.timeBase());
    if (splitTime <= clipStart || splitTime >= clipEnd) return;
    auto before = m_project;
    if (!splitClipPair(loc.trackIdx, idStr, splitTime)) return;
    if (m_decodeWorker) m_decodeWorker->clearPrefetch();
    m_lastRenderedClipId.clear();
    m_currentPlayingAudioClipId.clear();
    refreshModelLists();
    revalidateSelection();
    pushUndoSnapshot(before, "Recortar Clipe");
    requestFrameDecode(true);
}

void ProjectViewModel::clearDanglingLinks() {
    auto& seq = m_project.activeSequence();
    std::map<std::string, int> counts;
    for (const auto& trk : seq.tracks) {
        for (const auto& cl : trk.clips) {
            if (!cl.linkId.empty()) counts[cl.linkId]++;
        }
    }
    for (auto& trk : seq.tracks) {
        for (auto& cl : trk.clips) {
            if (!cl.linkId.empty() && counts[cl.linkId] < 2) {
                cl.linkId.clear();
            }
        }
    }
}

bool ProjectViewModel::splitClipPair(size_t trackIndex, const std::string& clipId,
                                     const core::RationalTime& splitTime) {
     
     
     
    const std::string clipIdCopy = clipId;
    auto& seq = m_project.activeSequence();
    if (trackIndex >= seq.tracks.size()) return false;
    if (seq.tracks[trackIndex].locked) return false;
    ClipLoc primaryLoc{trackIndex, 0};
    bool found = false;
    for (size_t c = 0; c < seq.tracks[trackIndex].clips.size(); ++c) {
        if (seq.tracks[trackIndex].clips[c].id == clipIdCopy) {
            primaryLoc.clipIdx = c;
            found = true;
            break;
        }
    }
    if (!found) return false;
    const std::string oldLink =
        seq.tracks[trackIndex].clips[primaryLoc.clipIdx].linkId;
    const std::string primaryAsset =
        seq.tracks[trackIndex].clips[primaryLoc.clipIdx].assetId;
    std::vector<std::string> partnerIds;
    if (!oldLink.empty()) {
        for (size_t t = 0; t < seq.tracks.size(); ++t) {
            if (t == trackIndex || seq.tracks[t].locked) continue;
            for (const auto& cl : seq.tracks[t].clips) {
                if (cl.id != clipIdCopy && cl.linkId == oldLink && cl.contains(splitTime)) {
                    partnerIds.push_back(cl.id);
                }
            }
        }
    }

    if (m_project.splitClip(trackIndex, clipIdCopy, splitTime).isError()) return false;

     
    std::string primaryRightId;
    {
        const auto& clips = m_project.activeSequence().tracks[trackIndex].clips;
        for (const auto& cl : clips) {
            if (cl.id != clipIdCopy && cl.assetId == primaryAsset &&
                cl.linkId == oldLink && cl.timelineStart == splitTime) {
                primaryRightId = cl.id;
                break;
            }
        }
    }

    std::vector<std::string> leftIds{clipIdCopy};
    std::vector<std::string> rightIds;
    if (!primaryRightId.empty()) rightIds.push_back(primaryRightId);
    bool allSplit = !primaryRightId.empty() || oldLink.empty();
    for (const auto& pid : partnerIds) {
        ClipLoc pl;
        if (!findClipLoc(m_project, pid, pl)) {
            allSplit = false;
            continue;
        }
        if (m_project.splitClip(pl.trackIdx, pid, splitTime).isError()) {
            allSplit = false;
            continue;
        }
        const auto& clips = m_project.activeSequence().tracks[pl.trackIdx].clips;
        bool foundRight = false;
        for (const auto& cl : clips) {
            if (cl.id != pid && cl.linkId == oldLink && cl.timelineStart == splitTime) {
                rightIds.push_back(cl.id);
                foundRight = true;
                break;
            }
        }
        if (!foundRight) allSplit = false;
        leftIds.push_back(pid);
    }

     
    if (!oldLink.empty() && allSplit) {
        const std::string linkA = core::Uuid::generate();
        const std::string linkB = core::Uuid::generate();
        for (const auto& lid : leftIds) {
            ClipLoc loc;
            if (findClipLoc(m_project, lid, loc)) {
                m_project.activeSequence().tracks[loc.trackIdx].clips[loc.clipIdx].linkId = linkA;
            }
        }
        for (const auto& rid : rightIds) {
            ClipLoc loc;
            if (findClipLoc(m_project, rid, loc)) {
                m_project.activeSequence().tracks[loc.trackIdx].clips[loc.clipIdx].linkId = linkB;
            }
        }
    } else if (!oldLink.empty()) {
         
         
         
        auto& s = m_project.activeSequence();
        for (auto& trk : s.tracks) {
            for (auto& c : trk.clips) {
                if (c.linkId == oldLink) {
                    c.linkId.clear();
                }
            }
        }
    }
     
     
    clearDanglingLinks();
    return true;
}

void ProjectViewModel::unlinkSelectedClip() {
    if (m_selectedClipId.isEmpty()) return;
    const std::string clipId = m_selectedClipId.toStdString();
    ClipLoc loc;
    if (!findClipLoc(m_project, clipId, loc)) return;
    const std::string link =
        m_project.activeSequence().tracks[loc.trackIdx].clips[loc.clipIdx].linkId;
    if (link.empty()) return;
    auto before = m_project;
    auto& seq = m_project.activeSequence();
    for (auto& trk : seq.tracks) {
        if (trk.locked) continue;  
        for (auto& cl : trk.clips) {
            if (cl.linkId == link) {
                cl.linkId.clear();
            }
        }
    }
    m_selectedLinkedClipId.clear();
    m_selectedClipProps["linkId"] = "";
    refreshModelLists();
    pushUndoSnapshot(before, "Desvincular Áudio/Vídeo");
    emit selectionChanged();
    requestFrameDecode(true);
}

namespace {

std::optional<size_t> trackIndexById(const timeline::Project& project, const std::string& trackId) {
    const auto& tracks = project.activeSequence().tracks;
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (tracks[i].id == trackId) return i;
    }
    return std::nullopt;
}

}

bool ProjectViewModel::selectedGroupIds(std::vector<std::string>& ids) {
    ids.clear();
    if (m_selectedClipId.isEmpty()) return false;
    const std::string clipId = m_selectedClipId.toStdString();
    ClipLoc loc;
    if (!findClipLoc(m_project, clipId, loc)) return false;
    const auto& seq = m_project.activeSequence();
    if (seq.tracks[loc.trackIdx].locked) {
        setStatusMessage("A faixa do clipe selecionado está bloqueada.");
        return false;
    }
    ids.push_back(clipId);
    const std::string link = seq.tracks[loc.trackIdx].clips[loc.clipIdx].linkId;
    for (const auto& p : findLinkedLocs(m_project, link, clipId)) {
        if (seq.tracks[p.trackIdx].locked) {
            setStatusMessage("Desbloqueie a faixa vinculada para alterar este clipe.");
            ids.clear();
            return false;
        }
        ids.push_back(seq.tracks[p.trackIdx].clips[p.clipIdx].id);
    }
    return true;
}

void ProjectViewModel::deleteSelectedClip() {
    core::PerformanceSpan performanceSpan("ui.deleteSelectedClip");
    std::vector<std::string> idsToDelete;
    if (!selectedGroupIds(idsToDelete)) return;
    auto before = m_project;
    clearTransitionsTouching(m_project, idsToDelete, EdgeBoth);
    bool removed = false;
    auto& seq = m_project.activeSequence();
    for (auto& trk : seq.tracks) {
        const size_t beforeCount = trk.clips.size();
        std::erase_if(trk.clips, [&](const timeline::ClipInstance& c) {
            return std::find(idsToDelete.begin(), idsToDelete.end(), c.id) != idsToDelete.end();
        });
        if (trk.clips.size() != beforeCount) removed = true;
    }
    if (!removed) return;
    clearDanglingLinks();
    m_selectedClipId.clear();
    m_selectedLinkedClipId.clear();
    m_selectedClipProps.clear();
    if (m_decodeWorker) {
        m_decodeWorker->clearPrefetch();
    }
    m_lastRenderedClipId.clear();
    m_currentPlayingAudioClipId.clear();
    refreshModelLists();
    pushUndoSnapshot(before, "Excluir Clipe");
    emit selectionChanged();
    requestFrameDecode(true);
}

void ProjectViewModel::duplicateSelectedClip() {
    core::PerformanceSpan performanceSpan("ui.duplicateSelectedClip");
    std::vector<std::string> groupIds;
    if (!selectedGroupIds(groupIds)) return;
    auto before = m_project;

    struct PendingDup {
        std::string trackId;
        timeline::TrackType type;
        timeline::ClipInstance clip;
        bool isPrimary{false};
    };
    std::vector<PendingDup> pending;
    double groupStart = std::numeric_limits<double>::infinity();
    double groupEnd = 0.0;
    for (const auto& id : groupIds) {
        ClipLoc loc;
        if (!findClipLoc(m_project, id, loc)) continue;
        const auto& track = m_project.activeSequence().tracks[loc.trackIdx];
        const auto& clip = track.clips[loc.clipIdx];
        pending.push_back({track.id, track.type, clip, id == groupIds.front()});
        groupStart = std::min(groupStart, clip.timelineStart.toSeconds());
        groupEnd = std::max(groupEnd, clip.timelineEnd().toSeconds());
    }
    if (pending.empty()) return;
    const std::string newLink = pending.size() > 1 ? core::Uuid::generate() : "";
    const double offset = groupEnd - groupStart;
    std::string newPrimaryId;
    for (auto& pd : pending) {
        timeline::ClipInstance copy = pd.clip;
        copy.id = core::Uuid::generate();
        copy.name = pd.clip.name + " (cópia)";
        clearTransitionFields(copy);
        copy.linkId = newLink;
        const double start = pd.clip.timelineStart.toSeconds() + offset;
        copy.timelineStart = core::RationalTime::fromSeconds(start, copy.timelineStart.timeBase());
        const double end = copy.timelineEnd().toSeconds();
        const size_t trk = freeTrackFor(m_project, pd.type, start, end,
                                        trackIndexById(m_project, pd.trackId));
        if (pd.isPrimary) newPrimaryId = copy.id;
        m_project.activeSequence().tracks[trk].clips.push_back(std::move(copy));
    }
    refreshModelLists();
    pushUndoSnapshot(before, "Duplicar Clipe");
    if (!newPrimaryId.empty()) selectClip(QString::fromStdString(newPrimaryId));
    requestFrameDecode(true);
}

void ProjectViewModel::rippleDeleteSelectedClip() {
    core::PerformanceSpan performanceSpan("ui.rippleDeleteSelectedClip");
    std::vector<std::string> ids;
    if (!selectedGroupIds(ids)) return;
    auto before = m_project;
    clearTransitionsTouching(m_project, ids, EdgeBoth);

    struct RippleGap { double start; double end; };
    std::vector<RippleGap> gaps;
    auto& seq = m_project.activeSequence();
    for (const auto& id : ids) {
        ClipLoc l;
        if (!findClipLoc(m_project, id, l)) continue;
        const auto& c = seq.tracks[l.trackIdx].clips[l.clipIdx];
        gaps.push_back({c.timelineStart.toSeconds(), c.timelineEnd().toSeconds()});
    }
    if (gaps.empty()) return;
    for (auto& trk : seq.tracks) {
        std::erase_if(trk.clips, [&](const timeline::ClipInstance& c) {
            return std::find(ids.begin(), ids.end(), c.id) != ids.end();
        });
    }
    clearDanglingLinks();

    std::sort(gaps.begin(), gaps.end(),
              [](const RippleGap& a, const RippleGap& b) { return a.start < b.start; });
    std::vector<RippleGap> merged;
    for (const auto& g : gaps) {
        if (!merged.empty() && g.start <= merged.back().end + 1e-6) {
            merged.back().end = std::max(merged.back().end, g.end);
        } else {
            merged.push_back(g);
        }
    }

    std::unordered_set<std::string> lockedLinks;
    for (const auto& trk : seq.tracks) {
        if (!trk.locked) continue;
        for (const auto& c : trk.clips) {
            if (!c.linkId.empty()) lockedLinks.insert(c.linkId);
        }
    }
    bool limited = false;
    for (auto g = merged.rbegin(); g != merged.rend(); ++g) {
        double shift = g->end - g->start;
        for (const auto& trk : seq.tracks) {
            if (trk.locked) continue;
            for (const auto& c : trk.clips) {
                const double cs = c.timelineStart.toSeconds();
                const double ce = c.timelineEnd().toSeconds();
                if (cs < g->end - kEditEpsilon) {
                    if (ce > g->start + kEditEpsilon) {
                        shift = std::min(shift, std::max(0.0, g->end - ce));
                    }
                } else if (!c.linkId.empty() && lockedLinks.contains(c.linkId)) {
                    shift = 0.0;
                }
            }
        }
        if (shift < (g->end - g->start) - kEditEpsilon) limited = true;
        if (shift <= kEditEpsilon) continue;
        for (auto& trk : seq.tracks) {
            if (trk.locked) continue;
            for (auto& c : trk.clips) {
                const double start = c.timelineStart.toSeconds();
                if (start >= g->end - kEditEpsilon) {
                    c.timelineStart = core::RationalTime::fromSeconds(
                        std::max(0.0, start - shift), c.timelineStart.timeBase());
                }
            }
        }
    }
    resolveResidualOverlaps(m_project);
    m_selectedClipId.clear();
    m_selectedLinkedClipId.clear();
    m_selectedClipProps.clear();
    if (m_decodeWorker) m_decodeWorker->clearPrefetch();
    m_lastRenderedClipId.clear();
    m_currentPlayingAudioClipId.clear();
    refreshModelLists();
    pushUndoSnapshot(before, "Exclusão Ripple");
    emit selectionChanged();
    requestFrameDecode(true);
    if (limited) {
        setStatusMessage("Parte do espaço não foi fechada para não sobrepor clipes de outras faixas.");
    }
}

void ProjectViewModel::copySelectedClip() {
    if (m_selectedClipId.isEmpty()) return;
    const std::string clipId = m_selectedClipId.toStdString();
    const auto& seq = m_project.activeSequence();
    for (const auto& trk : seq.tracks) {
        for (const auto& cl : trk.clips) {
            if (cl.id == clipId) {
                m_clipboard = cl;
                m_clipboardTrackType =
                    (trk.type == timeline::TrackType::Audio) ? "audio" : "video";
                m_clipboardTrackId = trk.id;
                m_clipboardLinked.reset();
                m_clipboardLinkedTrackId.clear();
                if (!cl.linkId.empty()) {
                    for (const auto& trk2 : seq.tracks) {
                        for (const auto& cl2 : trk2.clips) {
                            if (cl2.id != clipId && cl2.linkId == cl.linkId) {
                                m_clipboardLinked = cl2;
                                m_clipboardLinkedTrackType =
                                    (trk2.type == timeline::TrackType::Audio) ? "audio" : "video";
                                m_clipboardLinkedTrackId = trk2.id;
                                break;
                            }
                        }
                        if (m_clipboardLinked.has_value()) break;
                    }
                }
                return;
            }
        }
    }
}

static bool trackMatchesType(const timeline::Track& track,
                             const QString& trackType) {
    return trackType == "audio"
        ? track.type == timeline::TrackType::Audio
        : track.type == timeline::TrackType::Video;
}

static timeline::Track* unlockedTrackByIdOfType(timeline::Project& project,
                                                const std::string& trackId,
                                                const QString& trackType) {
    if (trackId.empty()) return nullptr;
    auto& seq = project.activeSequence();
    for (auto& track : seq.tracks) {
        if (!track.locked && track.id == trackId
            && trackMatchesType(track, trackType)) {
            return &track;
        }
    }
    return nullptr;
}

static timeline::Track* firstUnlockedTrackOfType(timeline::Project& project,
                                                 const QString& trackType) {
    auto& seq = project.activeSequence();
    for (auto& trk : seq.tracks) {
        if (!trk.locked && trackMatchesType(trk, trackType)) return &trk;
    }
    return nullptr;
}

void ProjectViewModel::pasteClipAtPlayhead() {
    core::PerformanceSpan performanceSpan("ui.pasteClipAtPlayhead");
    if (!m_clipboard.has_value()) return;
     
     
    auto assetValid = [this](const timeline::ClipInstance& c) {
        if (c.isText || c.assetId.empty()) return true;
        return m_project.findAsset(c.assetId) != nullptr;
    };
    if (!assetValid(*m_clipboard)) return;
    if (m_clipboardLinked.has_value() && !assetValid(*m_clipboardLinked)) return;

    auto before = m_project;
    const bool pasteLinked = m_clipboardLinked.has_value();
    auto& seq = m_project.activeSequence();
    ClipLoc selectedLoc;
    const bool hasSelectedClip = !m_selectedClipId.isEmpty()
        && findClipLoc(m_project, m_selectedClipId.toStdString(), selectedLoc);

    timeline::Track* target = nullptr;
    timeline::Track* linkedTarget = nullptr;
    if (hasSelectedClip) {
        auto& selectedTrack = seq.tracks[selectedLoc.trackIdx];
        const auto& selectedClip = selectedTrack.clips[selectedLoc.clipIdx];
        if (!selectedTrack.locked
            && trackMatchesType(selectedTrack, m_clipboardTrackType)) {
            target = &selectedTrack;
        }
        if (pasteLinked && !selectedTrack.locked
            && trackMatchesType(selectedTrack, m_clipboardLinkedTrackType)) {
            linkedTarget = &selectedTrack;
        }
        if (!selectedClip.linkId.empty()) {
            for (const auto& partner : findLinkedLocs(
                     m_project, selectedClip.linkId, selectedClip.id)) {
                auto& partnerTrack = seq.tracks[partner.trackIdx];
                if (partnerTrack.locked) continue;
                if (!target && trackMatchesType(partnerTrack, m_clipboardTrackType)) {
                    target = &partnerTrack;
                }
                if (pasteLinked && !linkedTarget
                    && trackMatchesType(partnerTrack, m_clipboardLinkedTrackType)) {
                    linkedTarget = &partnerTrack;
                }
            }
        }
    }
    if (!target) {
        target = unlockedTrackByIdOfType(
            m_project, m_clipboardTrackId, m_clipboardTrackType);
    }
    if (!target) target = firstUnlockedTrackOfType(m_project, m_clipboardTrackType);
    if (!target) return;

    if (pasteLinked && !linkedTarget) {
        linkedTarget = unlockedTrackByIdOfType(
            m_project, m_clipboardLinkedTrackId, m_clipboardLinkedTrackType);
    }
    if (pasteLinked && !linkedTarget) {
        linkedTarget = firstUnlockedTrackOfType(m_project, m_clipboardLinkedTrackType);
    }
    const std::string newLink =
        (pasteLinked && linkedTarget) ? core::Uuid::generate() : "";
    const std::string targetTrackId = target->id;
    const timeline::TrackType targetType = target->type;
    const std::string linkedTrackId = linkedTarget ? linkedTarget->id : std::string();
    const timeline::TrackType linkedType = linkedTarget ? linkedTarget->type : timeline::TrackType::Audio;

    const double pasteStart = m_currentTime.toSeconds();
    timeline::ClipInstance copy = *m_clipboard;
    copy.id = core::Uuid::generate();
    clearTransitionFields(copy);
    copy.linkId = newLink;
    copy.timelineStart = core::RationalTime::fromSeconds(pasteStart, copy.timelineStart.timeBase());
    const std::string newId = copy.id;
    {
        const double end = copy.timelineEnd().toSeconds();
        const size_t trk = freeTrackFor(m_project, targetType, pasteStart, end,
                                        trackIndexById(m_project, targetTrackId));
        m_project.activeSequence().tracks[trk].clips.push_back(std::move(copy));
    }
    if (!newLink.empty() && m_clipboardLinked.has_value()) {
        timeline::ClipInstance copy2 = *m_clipboardLinked;
        copy2.id = core::Uuid::generate();
        clearTransitionFields(copy2);
        copy2.linkId = newLink;
        const double offset = m_clipboardLinked->timelineStart.toSeconds()
            - m_clipboard->timelineStart.toSeconds();
        const double start = std::max(0.0, pasteStart + offset);
        copy2.timelineStart = core::RationalTime::fromSeconds(start, copy2.timelineStart.timeBase());
        const double end = copy2.timelineEnd().toSeconds();
        const size_t trk = freeTrackFor(m_project, linkedType, start, end,
                                        trackIndexById(m_project, linkedTrackId));
        m_project.activeSequence().tracks[trk].clips.push_back(std::move(copy2));
    }
    refreshModelLists();
    pushUndoSnapshot(before, "Colar Clipe");
    selectClip(QString::fromStdString(newId));
    requestFrameDecode(true);
}

void ProjectViewModel::addVideoTrack() {
    core::PerformanceSpan performanceSpan("ui.addVideoTrack");
    auto before = m_project;
    insertTrackOfType(m_project, timeline::TrackType::Video);
    refreshModelLists();
    revalidateSelection();
    pushUndoSnapshot(before, "Adicionar Trilha de Vídeo");
}

void ProjectViewModel::addAudioTrack() {
    core::PerformanceSpan performanceSpan("ui.addAudioTrack");
    auto before = m_project;
    insertTrackOfType(m_project, timeline::TrackType::Audio);
    refreshModelLists();
    revalidateSelection();
    pushUndoSnapshot(before, "Adicionar Trilha de Áudio");
}

void ProjectViewModel::removeTrack(int trackIndex) {
    core::PerformanceSpan performanceSpan("ui.removeTrack");
    auto& seq = m_project.activeSequence();
    if (trackIndex < 0 || trackIndex >= static_cast<int>(seq.tracks.size())) return;
    if (seq.tracks.size() <= 1) return;
    if (seq.tracks[static_cast<size_t>(trackIndex)].locked) {
        setStatusMessage("Desbloqueie a faixa antes de removê-la.");
        return;
    }
    auto before = m_project;
    std::vector<std::string> removedClipIds;
    for (const auto& clip : seq.tracks[static_cast<size_t>(trackIndex)].clips) {
        removedClipIds.push_back(clip.id);
    }
    clearTransitionsTouching(m_project, removedClipIds, EdgeBoth);
    seq.tracks.erase(seq.tracks.begin() + trackIndex);
    clearDanglingLinks();
    m_selectedClipId.clear();
    m_selectedLinkedClipId.clear();
    m_selectedClipProps.clear();
    refreshModelLists();
    pushUndoSnapshot(before, "Remover Trilha");
    emit selectionChanged();
    requestFrameDecode(true);
}

void ProjectViewModel::moveTrack(int fromIndex, int toIndex) {
    core::PerformanceSpan performanceSpan("ui.moveTrack");
    auto& seq = m_project.activeSequence();
    const int count = static_cast<int>(seq.tracks.size());
    if (fromIndex < 0 || fromIndex >= count) return;

    const auto type = seq.tracks[static_cast<size_t>(fromIndex)].type;
    int lo = count;
    int hi = -1;
    for (int i = 0; i < count; ++i) {
        if (seq.tracks[static_cast<size_t>(i)].type == type) {
            lo = std::min(lo, i);
            hi = std::max(hi, i);
        }
    }
    const int target = std::clamp(toIndex, lo, hi);
    if (target == fromIndex) return;

    auto before = m_project;
    auto moved = std::move(seq.tracks[static_cast<size_t>(fromIndex)]);
    seq.tracks.erase(seq.tracks.begin() + fromIndex);
    seq.tracks.insert(seq.tracks.begin() + target, std::move(moved));

    m_lastRenderedClipId.clear();
    refreshModelLists();
    pushUndoSnapshot(before, "Reordenar Trilha");
    requestFrameDecode(true);
}

void ProjectViewModel::cancelExport() {
    m_exportCancel.store(true);
}

QString ProjectViewModel::toLocalPath(const QUrl& url) const {
    return url.toLocalFile();
}

int ProjectViewModel::firstAvailableTrackIndex(bool videoTrack) const {
    const auto& seq = m_project.activeSequence();
    for (size_t i = 0; i < seq.tracks.size(); ++i) {
        const auto& trk = seq.tracks[i];
        if (trk.locked) continue;
        const bool isVideo = (trk.type == timeline::TrackType::Video);
        if (isVideo == videoTrack) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void ProjectViewModel::selectClip(const QString& clipId) {
    core::PerformanceSpan performanceSpan("ui.selectClip");
    m_selectedClipId = clipId;
    m_selectedLinkedClipId.clear();
    m_selectedClipProps.clear();

    std::string linkOfSelected;
    const auto& seq = m_project.activeSequence();
    for (const auto& trk : seq.tracks) {
        const bool videoTrack = (trk.type == timeline::TrackType::Video);
        for (const auto& cl : trk.clips) {
            if (QString::fromStdString(cl.id) == clipId) {
                const auto* asset = cl.isText ? nullptr : m_project.findAsset(cl.assetId);
                m_selectedClipProps["name"]        = QString::fromStdString(cl.name);
                m_selectedClipProps["opacity"]     = cl.opacity;
                m_selectedClipProps["speed"]       = cl.speed;
                m_selectedClipProps["volume"]      = cl.volume;
                m_selectedClipProps["fadeIn"]      = cl.fadeInSeconds;
                m_selectedClipProps["fadeOut"]     = cl.fadeOutSeconds;
                m_selectedClipProps["crossDissolveSeconds"] = cl.transitionInSeconds;
                m_selectedClipProps["hasCrossDissolve"] =
                    !cl.transitionFromClipId.empty() && cl.transitionInSeconds > 0.0;
                m_selectedClipProps["transitionFromClipId"] =
                    QString::fromStdString(cl.transitionFromClipId);
                double dissolveMax = 0.0;
                const double fps = std::max(1.0, seq.fps.toDouble());
                const double tolerance = 1.5 / fps;
                const double baseStart = cl.timelineStart.toSeconds()
                    + ((!cl.transitionFromClipId.empty()) ? cl.transitionInSeconds : 0.0);
                const timeline::ClipInstance* previous = nullptr;
                if (videoTrack && !cl.isText && !cl.transitionFromClipId.empty()) {
                    for (const auto& candidate : trk.clips) {
                        if (candidate.id == cl.transitionFromClipId) {
                            previous = &candidate;
                            break;
                        }
                    }
                } else if (videoTrack && !cl.isText) {
                    double nearest = tolerance;
                    for (const auto& candidate : trk.clips) {
                        if (candidate.id == cl.id) continue;
                        const double distance = std::abs(candidate.timelineEnd().toSeconds() - baseStart);
                        if (distance <= nearest) {
                            nearest = distance;
                            previous = &candidate;
                        }
                    }
                }
                bool canDissolve = previous && !trk.locked && !previous->isText
                    && (previous->transitionToClipId.empty()
                        || previous->transitionToClipId == cl.id)
                    && (cl.transitionFromClipId.empty()
                        || cl.transitionFromClipId == previous->id)
                    && std::abs(previous->timelineEnd().toSeconds() - baseStart) <= tolerance;
                if (previous) {
                    const auto* previousAsset = previous->isText
                        ? nullptr : m_project.findAsset(previous->assetId);
                    canDissolve = canDissolve
                        && (asset ? asset->hasVideo : true)
                        && (previousAsset ? previousAsset->hasVideo : true);
                    const double previousReserved = !previous->transitionFromClipId.empty()
                        ? std::max(0.0, previous->transitionInSeconds) : 0.0;
                    const double selectedReserved = !cl.transitionToClipId.empty()
                        ? std::max(0.0, cl.transitionOutSeconds) : 0.0;
                    dissolveMax = std::min({previous->duration.toSeconds() - previousReserved,
                                             cl.duration.toSeconds() - selectedReserved,
                                             baseStart});
                    auto audioMate = [&](const timeline::ClipInstance& video) -> const timeline::ClipInstance* {
                        if (video.linkId.empty()) return nullptr;
                        for (const auto& partner : findLinkedLocs(m_project, video.linkId, video.id)) {
                            if (seq.tracks[partner.trackIdx].type == timeline::TrackType::Audio) {
                                if (seq.tracks[partner.trackIdx].locked) canDissolve = false;
                                return &seq.tracks[partner.trackIdx].clips[partner.clipIdx];
                            }
                        }
                        return nullptr;
                    };
                    const auto* previousAudio = audioMate(*previous);
                    const auto* selectedAudio = audioMate(cl);
                    if (previousAudio && !previousAudio->transitionToClipId.empty()
                        && previousAudio->transitionToClipId != cl.id) {
                        canDissolve = false;
                    }
                    if (selectedAudio && !selectedAudio->transitionFromClipId.empty()
                        && selectedAudio->transitionFromClipId != previous->id) {
                        canDissolve = false;
                    }
                    if (previousAudio) {
                        const double reserved = !previousAudio->transitionFromClipId.empty()
                            ? std::max(0.0, previousAudio->transitionInSeconds) : 0.0;
                        dissolveMax = std::min(dissolveMax,
                            previousAudio->duration.toSeconds() - reserved);
                    }
                    if (selectedAudio) {
                        const double reserved = !selectedAudio->transitionToClipId.empty()
                            ? std::max(0.0, selectedAudio->transitionOutSeconds) : 0.0;
                        dissolveMax = std::min(dissolveMax,
                            selectedAudio->duration.toSeconds() - reserved);
                    }
                    if (previousAudio && selectedAudio
                        && std::abs((selectedAudio->timelineStart.toSeconds() + cl.transitionInSeconds)
                                    - previousAudio->timelineEnd().toSeconds()) > tolerance) {
                        canDissolve = false;
                    }
                    std::unordered_set<std::string> visited{cl.id};
                    const timeline::ClipInstance* chainClip = &cl;
                    std::string nextId = cl.transitionToClipId;
                    while (canDissolve && !nextId.empty()) {
                        if (!visited.insert(nextId).second) {
                            canDissolve = false;
                            break;
                        }
                        const auto nextIt = std::find_if(trk.clips.begin(), trk.clips.end(),
                            [&](const auto& candidate) { return candidate.id == nextId; });
                        if (nextIt == trk.clips.end()
                            || nextIt->transitionFromClipId != chainClip->id
                            || std::abs(nextIt->timelineStart.toSeconds()
                                - (chainClip->timelineEnd().toSeconds()
                                   - chainClip->transitionOutSeconds)) > tolerance) {
                            canDissolve = false;
                            break;
                        }
                        (void)audioMate(*nextIt);
                        chainClip = &*nextIt;
                        nextId = chainClip->transitionToClipId;
                    }
                } else {
                    canDissolve = false;
                }
                if (dissolveMax > 0.0) {
                    const auto maxFrames = static_cast<int64_t>(std::floor(dissolveMax * fps + 1e-6));
                    dissolveMax = static_cast<double>(maxFrames) / fps;
                }
                m_selectedClipProps["canCrossDissolve"] = canDissolve;
                m_selectedClipProps["crossDissolveMaxSeconds"] = dissolveMax;
                m_selectedClipProps["positionX"]   = cl.positionX;
                m_selectedClipProps["positionY"]   = cl.positionY;
                m_selectedClipProps["scale"]       = cl.scale;
                m_selectedClipProps["zoomStart"] = cl.zoomStart;
                m_selectedClipProps["zoomEnd"] = cl.zoomEnd;
                m_selectedClipProps["zoomEasing"] = cl.zoomEasing;
                m_selectedClipProps["effectPreset"] = cl.effectPreset;
                m_selectedClipProps["vignette"] = cl.vignette;
                m_selectedClipProps["rotationDegrees"] = cl.rotationDegrees;
                m_selectedClipProps["cropLeft"]    = cl.cropLeft;
                m_selectedClipProps["cropTop"]     = cl.cropTop;
                m_selectedClipProps["cropRight"]   = cl.cropRight;
                m_selectedClipProps["cropBottom"]  = cl.cropBottom;
                m_selectedClipProps["flipHorizontal"] = cl.flipHorizontal;
                m_selectedClipProps["flipVertical"] = cl.flipVertical;
                m_selectedClipProps["colorExposure"] = cl.colorExposure;
                m_selectedClipProps["colorContrast"] = cl.colorContrast;
                m_selectedClipProps["colorSaturation"] = cl.colorSaturation;
                m_selectedClipProps["colorTemperature"] = cl.colorTemperature;
                m_selectedClipProps["isText"]      = cl.isText;
                m_selectedClipProps["linkId"]      = QString::fromStdString(cl.linkId);
                m_selectedClipProps["textContent"] = QString::fromStdString(cl.textContent);
                m_selectedClipProps["textFontSize"]= cl.textFontSize;
                m_selectedClipProps["textFontFamily"] = QString::fromStdString(cl.textFontFamily);
                m_selectedClipProps["textInAnimation"] = cl.textInAnimation;
                m_selectedClipProps["textOutAnimation"] = cl.textOutAnimation;
                m_selectedClipProps["textColor"]   = QString::fromStdString(cl.textColor);
                 
                m_selectedClipProps["hasVideo"]    = videoTrack && !cl.isText
                    && (asset ? asset->hasVideo : true);
                m_selectedClipProps["hasAudio"]    = !cl.isText
                    && ((asset ? asset->hasAudio : !videoTrack)
                        || hasLinkedAudioMate(m_project, cl));
                m_selectedClipProps["duration"]    = cl.duration.toSeconds();
                m_selectedClipProps["locked"] = trk.locked;
                linkOfSelected = cl.linkId;
                break;
            }
        }
    }
     
    if (!linkOfSelected.empty()) {
        for (const auto& trk : seq.tracks) {
            for (const auto& cl : trk.clips) {
                if (cl.id != clipId.toStdString() && cl.linkId == linkOfSelected) {
                    m_selectedLinkedClipId = QString::fromStdString(cl.id);
                    break;
                }
            }
            if (!m_selectedLinkedClipId.isEmpty()) break;
        }
    }
    emit selectionChanged();
    emit selectedClipFadeChanged();
}

void ProjectViewModel::updateClipProperty(const QString& clipId, const QString& prop, double val) {
    core::PerformanceSpan performanceSpan("ui.updateClipProperty");
    if (!std::isfinite(val)) return;
    ClipLoc loc;
    if (!findClipLoc(m_project, clipId.toStdString(), loc)) return;
    auto& seq = m_project.activeSequence();
    auto& selectedTrack = seq.tracks[loc.trackIdx];
    if (selectedTrack.locked) return;

    const bool transformProperty = prop == "positionX" || prop == "positionY"
        || prop == "scale" || prop == "rotationDegrees";
    const bool cropProperty = prop == "cropLeft" || prop == "cropTop"
        || prop == "cropRight" || prop == "cropBottom";
    const bool flipProperty = prop == "flipHorizontal" || prop == "flipVertical";
    const bool colorProperty = prop == "colorExposure" || prop == "colorContrast"
        || prop == "colorSaturation" || prop == "colorTemperature";
    const bool effectsProperty = prop == "zoomStart" || prop == "zoomEnd" || prop == "zoomEasing" || prop == "effectPreset" || prop == "vignette";
    const bool visualProperty = transformProperty || cropProperty || flipProperty || colorProperty || effectsProperty;

    auto applyProp = [](timeline::ClipInstance& cl, const QString& p, double v) -> double {
        if (p == "opacity") { cl.opacity = std::clamp(v, 0.0, 1.0); return cl.opacity; }
        if (p == "speed")   { cl.speed   = std::clamp(v, 0.25, 4.0); return cl.speed; }
        if (p == "volume")  { cl.volume  = std::clamp(v, 0.0, 2.0); return cl.volume; }
        if (p == "fadeIn")  { cl.fadeInSeconds = std::clamp(v, 0.0, cl.duration.toSeconds()); return cl.fadeInSeconds; }
        if (p == "fadeOut") { cl.fadeOutSeconds = std::clamp(v, 0.0, cl.duration.toSeconds()); return cl.fadeOutSeconds; }
        if (p == "positionX") { cl.positionX = std::clamp(v, -10000.0, 10000.0); return cl.positionX; }
        if (p == "positionY") { cl.positionY = std::clamp(v, -10000.0, 10000.0); return cl.positionY; }
        if (p == "scale") { cl.scale = std::clamp(v, 0.05, 10.0); return cl.scale; }
        if (p == "zoomStart") { cl.zoomStart = std::clamp(v, 0.05, 10.0); return cl.zoomStart; }
        if (p == "zoomEnd") { cl.zoomEnd = std::clamp(v, 0.05, 10.0); return cl.zoomEnd; }
        if (p == "zoomEasing") { cl.zoomEasing = static_cast<int>(std::clamp(v, 0.0, 1.0)); return cl.zoomEasing; }
        if (p == "effectPreset") { cl.effectPreset = static_cast<int>(std::clamp(v, 0.0, 3.0)); return cl.effectPreset; }
        if (p == "vignette") { cl.vignette = std::clamp(v, 0.0, 1.0); return cl.vignette; }
        if (p == "rotationDegrees") { cl.rotationDegrees = std::clamp(v, -360.0, 360.0); return cl.rotationDegrees; }
        if (p == "cropLeft") { cl.cropLeft = std::clamp(v, 0.0, 0.45); return cl.cropLeft; }
        if (p == "cropTop") { cl.cropTop = std::clamp(v, 0.0, 0.45); return cl.cropTop; }
        if (p == "cropRight") { cl.cropRight = std::clamp(v, 0.0, 0.45); return cl.cropRight; }
        if (p == "cropBottom") { cl.cropBottom = std::clamp(v, 0.0, 0.45); return cl.cropBottom; }
        if (p == "flipHorizontal") { cl.flipHorizontal = v >= 0.5; return cl.flipHorizontal ? 1.0 : 0.0; }
        if (p == "flipVertical") { cl.flipVertical = v >= 0.5; return cl.flipVertical ? 1.0 : 0.0; }
        if (p == "colorExposure") { cl.colorExposure = std::clamp(v, -2.0, 2.0); return cl.colorExposure; }
        if (p == "colorContrast") { cl.colorContrast = std::clamp(v, -1.0, 1.0); return cl.colorContrast; }
        if (p == "colorSaturation") { cl.colorSaturation = std::clamp(v, -1.0, 1.0); return cl.colorSaturation; }
        if (p == "colorTemperature") { cl.colorTemperature = std::clamp(v, -1.0, 1.0); return cl.colorTemperature; }
        return v;
    };

    auto& primary = seq.tracks[loc.trackIdx].clips[loc.clipIdx];
    const auto* primaryAsset = primary.isText ? nullptr : m_project.findAsset(primary.assetId);
    const bool selectedHasVideo = selectedTrack.type == timeline::TrackType::Video
        && !primary.isText && (primaryAsset ? primaryAsset->hasVideo : true);
    const bool selectedHasAudio = !primary.isText
        && ((primaryAsset ? primaryAsset->hasAudio
                          : selectedTrack.type == timeline::TrackType::Audio)
            || hasLinkedAudioMate(m_project, primary));
    const bool opacitySupported = selectedTrack.type == timeline::TrackType::Video
        && (primary.isText || selectedHasVideo);
    if (prop == "opacity" && !opacitySupported) return;
    if (prop == "speed" && (!selectedHasVideo || selectedHasAudio)) return;
    if (prop == "volume" && !selectedHasAudio) return;
    if (visualProperty && !selectedHasVideo) return;
    if(prop!="opacity" && prop!="speed" && prop!="volume" && prop!="fadeIn" && prop!="fadeOut" && !visualProperty) return;
    auto candidate=primary;
    const double applied=applyProp(candidate,prop,val);
    if(candidate==primary) return;
    std::optional<timeline::Project> before;
    if (!m_propertyGestureBefore) before = m_project;
    if (prop == "speed") {
        const double oldSpeed = (primary.speed > 1e-3) ? primary.speed : 1.0;
        const double newSpeed = (candidate.speed > 1e-3) ? candidate.speed : 1.0;
        double newDuration = primary.duration.toSeconds() * oldSpeed / newSpeed;
        if (primaryAsset && !timeline::isStillImagePath(primaryAsset->filePath)
            && primaryAsset->duration.toSeconds() > 0.0) {
            newDuration = std::min(newDuration,
                std::max(0.1, (primaryAsset->duration.toSeconds() - primary.sourceIn.toSeconds()) / newSpeed));
        }
        const auto bounds = neighborBounds(selectedTrack, primary);
        newDuration = std::min(newDuration, bounds.second - primary.timelineStart.toSeconds());
        newDuration = std::max(0.1, newDuration);
        if (std::abs(newDuration - primary.duration.toSeconds()) > 1e-9) {
            clearTransitionsTouching(m_project, {primary.id}, EdgeEnd);
            candidate.transitionToClipId.clear();
            candidate.transitionOutSeconds = 0.0;
            candidate.duration = core::RationalTime::fromSeconds(newDuration, candidate.duration.timeBase());
            candidate.fadeInSeconds = std::min(candidate.fadeInSeconds, newDuration);
            candidate.fadeOutSeconds = std::min(candidate.fadeOutSeconds, newDuration);
        }
    }
    if(visualProperty || prop=="opacity" || prop=="fadeIn" || prop=="fadeOut") invalidatePreparedClip(clipId);
    const std::string link = primary.linkId;
    primary=std::move(candidate);
    if (!visualProperty && !link.empty()) {
        for (const auto& p : findLinkedLocs(m_project, link, clipId.toStdString())) {
            auto& t = m_project.activeSequence().tracks[p.trackIdx];
            if (t.locked) continue;
            applyProp(t.clips[p.clipIdx], prop, val);
        }
    }
    if (prop != "opacity" && prop != "speed" && prop != "volume" &&
        prop != "fadeIn" && prop != "fadeOut" && !visualProperty) {
        return;
    }
    m_selectedClipProps[prop] = flipProperty ? QVariant(applied >= 0.5) : QVariant(applied);
    emit selectionChanged();
     
     
    std::string undoDescription = "Ajustar Propriedade";
    if (prop == "zoomStart") undoDescription = "Ajustar zoom inicial";
    else if (prop == "zoomEnd") undoDescription = "Ajustar zoom final";
    else if (prop == "zoomEasing") undoDescription = "Ajustar suavidade do zoom";
    else if (prop == "effectPreset") undoDescription = "Alterar efeito visual";
    else if (prop == "vignette") undoDescription = "Ajustar vinheta";
    if (before) {
        pushUndoSnapshot(*before, undoDescription, "prop:" + prop.toStdString() + ":" + clipId.toStdString());
    } else {
        m_propertyGestureDescription = undoDescription;
        markProjectDirty(true);
    }
    refreshModelLists(prop == "speed");
    requestFrameDecode(prop == "speed");
    if (m_isPlaying && (prop == "volume" || prop == "fadeIn" || prop == "fadeOut")) {
        if(m_audioPlayer) m_audioPlayer->updateEnvelopes(TimelineCompositor::collectAudioWindow(m_project,m_currentTime));
    }
}

void ProjectViewModel::play() {
    core::PerformanceSpan performanceSpan("ui.play");
    if (m_isPlaying || !m_decodeWorker || totalDurationSeconds() <= 0) return;
    if(m_presentationFeedback && !m_presentationActive) { m_resumeWhenVisible=true; return; }
    if (m_currentTime.toSeconds() >= totalDurationSeconds()) seek(0);
    m_isPlaying = true;
    m_backgroundPaused.store(true);
    m_idlePrefetchTimer.stop();
    m_playRequestClock.restart();
    m_decodeWorker->setPlaying(false);
    ++m_frameGen;
    m_seekPending.store(false);
    m_hasBufferedFrame = false;
    m_lastBufferedFrames.clear();
    const auto& seq=m_project.activeSequence();
    const int divisor=m_previewQuality=="half"?2:m_previewQuality=="quarter"?4:1;
    const QSize size=previewCanvasSize(divisor);
    m_decodeWorker->preparePlayback(m_project,m_currentTime.toSeconds(),size.width(),size.height());
    enterPlaybackBuffering();
    emit playingChanged();
}

void ProjectViewModel::enterPlaybackBuffering() {
    stopPlaybackClock();
    if (m_audioPlayer) m_audioPlayer->pause();
    m_playbackBuffering=true;
    m_preparationAudioRequested=false;
    m_playbackBufferProgress=0;
    m_preparationElapsed.restart();
    if(m_decodeWorker && !m_decodeWorker->playbackProducerActive()) {
        const auto& seq=m_project.activeSequence();
        const auto size=previewCanvasSize(m_previewQuality=="half"?2:m_previewQuality=="quarter"?4:1);
        m_decodeWorker->preparePlayback(m_project,m_currentTime.toSeconds(),size.width(),size.height());
    }
    const auto sources = TimelineCompositor::collectAudioSources(m_project, m_currentTime);
    m_preparationAudioExpected = !sources.empty();
    m_preparationAudioRequested = true;
    m_currentPlayingAudioClipId = TimelineCompositor::signatureOfActiveAudio(m_project, m_currentTime).toStdString();
    if (m_audioPlayer && m_preparationAudioExpected)
        m_audioPlayer->prepareClips(sources, m_currentTime.toSeconds());
    m_playbackPreparationTimer.start();
    emit playbackBufferingChanged();
}

void ProjectViewModel::pollPlaybackPreparation() {
    if (!m_isPlaying || !m_playbackBuffering || !m_decodeWorker) return;
    if(m_presentationFeedback && m_presentationPending && !m_prioritizePreviewFluency) return;
    const QString error=m_decodeWorker->playbackBufferError();
    if (!error.isEmpty() || m_preparationElapsed.elapsed()>20000) {
        pause();
        setStatusMessage(error.isEmpty()?QStringLiteral("A preparação da prévia demorou demais. Reduza a resolução da prévia ou verifique a mídia."):error);
        return;
    }
    const int used=m_decodeWorker->ramUsedMb();
    if(used!=m_ramUsedMb) { m_ramUsedMb=used; emit ramCacheChanged(); }
    m_playbackBufferProgress=.9*m_decodeWorker->playbackBufferProgress();
    emit playbackBufferingChanged();
    if (!m_decodeWorker->playbackBufferReady()) return;
    if (m_preparationAudioExpected && m_audioPlayer) {
        if (!m_audioPlayer->isPrepared()) return;
        if (!m_audioPlayer->startPrepared()) return;
    }
    m_playbackPreparationTimer.stop();
    m_playbackBuffering=false;
    m_playbackBufferProgress=1;
    m_playbackStartSec=m_currentTime.toSeconds();
    m_playbackClock.restart();
    const int interval=static_cast<int>(std::round(1000.0/std::max(1.0,projectFps())));
    m_tickIntervalMs.store(std::clamp(interval,4,33));
    m_tickPeriodNs.store(static_cast<int64_t>(1e9 / std::max(1.0, projectFps())));
    m_lastStartupMs = m_playRequestClock.isValid() ? m_playRequestClock.nsecsElapsed() / 1e6 : 0;
    QVariantMap initial; double initialTime=m_currentTime.toSeconds(); bool buffering=false;
    if(m_decodeWorker->takePlaybackFrame(initialTime,initial,initialTime,buffering)) presentBufferedFrame(initial,initialTime);
    emit playbackBufferingChanged();
    startPlaybackClock();
    m_audioPrefetchTimer.start();
    QMetaObject::invokeMethod(&m_audioPrefetchTimer,"timeout",Qt::QueuedConnection);
}

void ProjectViewModel::presentBufferedFrame(const QVariantMap& frames,double time) {
    const auto& seq=m_project.activeSequence();
    const auto at=core::RationalTime::fromSeconds(time,seq.fps.inverted());
    const int divisor=m_previewQuality=="half"?2:m_previewQuality=="quarter"?4:1;
    const QSize size=previewCanvasSize(divisor);
    publishPreviewComposition(frames,at,size);
}

void ProjectViewModel::pause() {
    m_presentationPending=false; m_resumeWhenVisible=false;
    m_audioPrefetchTimer.stop();
    core::PerformanceSpan performanceSpan("ui.pause");
    m_playbackPreparationTimer.stop();
    m_playbackBuffering=false;
    m_playbackBufferProgress=0;
    if (m_decodeWorker) {
        m_decodeWorker->suspendPlaybackBuffer();
        m_ramUsedMb=m_decodeWorker->ramUsedMb();
        emit ramCacheChanged();
    }
    emit playbackBufferingChanged();
    m_isPlaying = false;
    m_backgroundPaused.store(m_isExporting);
    stopPlaybackClock();
    m_seekPending.store(false);
    if (m_decodeWorker) {
        m_decodeWorker->setPlaying(false);
    }
    if (m_audioPlayer) {
        m_audioPlayer->pause();
    }
    m_currentPlayingAudioFile.clear();
    m_currentPlayingAudioClipId.clear();
    m_lastRenderedClipId.clear();
    emit playingChanged();
}

void ProjectViewModel::togglePlay() {
    if (m_isPlaying) pause(); else play();
}

void ProjectViewModel::seek(double seconds) {
    core::PerformanceSpan performanceSpan("ui.seek");
    finishTextTransform(false);
    m_idlePrefetchTimer.stop();
    if(m_decodeWorker) m_decodeWorker->cancelPlaybackBuffer();
    const bool resume=m_isPlaying;
    if(resume) pause();
    m_currentTime = core::RationalTime::fromSeconds(
        std::max(0.0, seconds), core::Rational(1, 120000));
    m_playbackStartSec = m_currentTime.toSeconds();
    m_playbackClock.restart();
    m_seekPending.store(true);
    requestFrameDecode(true);
    if (m_isPlaying) {
        updateAudioPlayback(true);  
    } else if (m_audioPlayer) {
        m_audioPlayer->pause();
        m_currentPlayingAudioFile.clear();
        m_currentPlayingAudioClipId.clear();
    }
    emit positionChanged();
    if(resume) play();
}

void ProjectViewModel::stepFrame(int frameDelta) {
    core::PerformanceSpan performanceSpan("ui.stepFrame");
    const core::Rational rate = m_project.activeSequence().fps;
    const int64_t frame=std::max<int64_t>(0,m_currentTime.toFrameIndex(rate)+frameDelta);
    seek(core::RationalTime::fromFrames(frame,rate).toSeconds());
}

void ProjectViewModel::startPlaybackClock() {
    stopPlaybackClock();
    m_tickRun.store(true);
    m_tickThread = std::thread(&ProjectViewModel::playbackTickLoop, this);
}

void ProjectViewModel::stopPlaybackClock() {
    m_tickRun.store(false);
    if (m_tickThread.joinable()) {
        m_tickThread.join();
    }
    m_tickScheduled.store(false);
}

 
 
 
 
void ProjectViewModel::playbackTickLoop() {
    using Clock = std::chrono::steady_clock;
    auto next = Clock::now();
#ifdef _WIN32
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
#endif
    while (m_tickRun.load()) {
        next += std::chrono::nanoseconds(m_tickPeriodNs.load());
        if (next < Clock::now() - std::chrono::milliseconds(100)) next = Clock::now();
#ifdef _WIN32
        if (timer) {
            const auto remaining = std::chrono::duration_cast<std::chrono::nanoseconds>(next - Clock::now()).count();
            LARGE_INTEGER due;
            due.QuadPart = -std::max<int64_t>(1, remaining / 100);
            SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
            WaitForSingleObject(timer, 100);
        } else std::this_thread::sleep_until(next);
#else
        std::this_thread::sleep_until(next);
#endif
        if (!m_tickRun.load()) break;
        if (!m_tickScheduled.exchange(true)) {
            QMetaObject::invokeMethod(this, [this]() {
                m_tickScheduled.store(false);
                if (m_isPlaying) onPlaybackTimerTick();
            }, Qt::QueuedConnection);
        }
    }
#ifdef _WIN32
    if (timer) { CancelWaitableTimer(timer); CloseHandle(timer); }
#endif
}
void ProjectViewModel::onPlaybackTimerTick() {
    TickProf profile;
    if (!m_isPlaying || m_playbackBuffering) return;
    if(m_presentationFeedback && m_presentationPending && !m_prioritizePreviewFluency) {
        if(m_presentationWait.isValid() && m_presentationWait.elapsed()>100) enterPlaybackBuffering();
        return;
    }
    double target=m_playbackStartSec+m_playbackClock.nsecsElapsed()/1e9;
    if (m_audioPlayer && m_audioPlayer->isPlaying()) {
        const double audioTime=m_audioPlayer->currentPlaybackTimeSec();
        if(std::abs(target-audioTime)>.08) {
            m_playbackStartSec=audioTime; m_playbackClock.restart(); target=audioTime;
        }
    }
    if(target>=totalDurationSeconds() && (m_prioritizePreviewFluency || m_decodeWorker->playbackAtEnd())) {
        const double end=std::max(0.0,totalDurationSeconds()-1.0/std::max(1.0,projectFps())); pause(); seek(end); return;
    }
    QVariantMap frames; double time=target;
    bool needsBuffering=false;
    if (!m_decodeWorker->takePlaybackFrame(target,frames,time,needsBuffering)) {
        if(needsBuffering) {
            
            enterPlaybackBuffering();
        }
        else {
            m_currentTime=core::RationalTime::fromSeconds(target,m_project.activeSequence().fps.inverted());
            emit positionChanged();
        }
        return;
    }
    m_currentTime=core::RationalTime::fromSeconds(target,m_project.activeSequence().fps.inverted());
    if (!m_ramPollClock.isValid() || m_ramPollClock.elapsed() >= 300) {
        m_ramPollClock.restart();
        const int used=m_decodeWorker->ramUsedMb();
        if(used!=m_ramUsedMb) { m_ramUsedMb=used; emit ramCacheChanged(); }
    }
    presentBufferedFrame(frames,time);
    emit positionChanged();
    if (!m_prioritizePreviewFluency && !m_decodeWorker->playbackAtEnd() && target - time > 2.0 / std::max(1.0, projectFps())) {
        m_currentTime = core::RationalTime::fromSeconds(time + 1.0 / projectFps(), m_project.activeSequence().fps.inverted());
        enterPlaybackBuffering();
        return;
    }
    const std::string signature=TimelineCompositor::signatureOfActiveAudio(m_project,m_currentTime).toStdString();
    if(signature!=m_currentPlayingAudioClipId) {
        const auto sources=TimelineCompositor::collectAudioSources(m_project,m_currentTime);
        if(sources.empty()) {
            m_currentPlayingAudioClipId.clear();
        } else if(m_audioPlayer && m_audioPlayer->isPlaying() && m_audioPlayer->hasSources(sources)) {
            m_currentPlayingAudioClipId=signature;
            m_audioPlayer->updateEnvelopes(TimelineCompositor::collectAudioWindow(m_project,m_currentTime));
        } else enterPlaybackBuffering();
    }
}

double ProjectViewModel::previewVolume() const {
    return m_audioPlayer ? m_audioPlayer->masterVolume() : 1.0;
}

void ProjectViewModel::setPreviewVolume(double vol) {
    if (m_audioPlayer) {
        m_audioPlayer->setMasterVolume(vol);
        emit previewVolumeChanged();
    }
}

bool ProjectViewModel::isMuted() const {
    return m_audioPlayer ? m_audioPlayer->isMuted() : false;
}

void ProjectViewModel::setIsMuted(bool muted) {
    if (m_audioPlayer) {
        m_audioPlayer->setMuted(muted);
        emit mutedChanged();
    }
}

void ProjectViewModel::updateAudioPlayback(bool forceRestart) {
    if (!m_audioPlayer) return;
    if (!m_isPlaying) {
        m_audioPlayer->pause();
        m_currentPlayingAudioFile.clear();
        m_currentPlayingAudioClipId.clear();
        return;
    }

    auto activeSources = TimelineCompositor::collectAudioSources(m_project, m_currentTime);
    const std::string sig =
        TimelineCompositor::signatureOfActiveAudio(m_project, m_currentTime).toStdString();

    if (!activeSources.empty()) {
         
         
         
        const bool sameClip = (sig == m_currentPlayingAudioClipId);
        const bool playerRunning = m_audioPlayer->isPlaying();
        if (forceRestart || !sameClip || !playerRunning) {
            m_currentPlayingAudioFile = activeSources[0].filePath;
            m_currentPlayingAudioClipId = sig;
            m_audioPlayer->playClips(activeSources, m_currentTime.toSeconds());
        }
    } else {
        m_audioPlayer->pause();
        m_currentPlayingAudioFile.clear();
        m_currentPlayingAudioClipId.clear();
    }
}

void ProjectViewModel::requestFrameDecode(bool needsSeek) {
    m_idlePrefetchTimer.stop();
    core::PerformanceSpan performanceSpan("ui.requestFrameDecode");
    if (m_isPlaying) {
        if(m_hasBufferedFrame) presentBufferedFrame(m_lastBufferedFrames,m_lastDecodedTime);
        return;
    }
    const auto& seq = m_project.activeSequence();

    const int divisor = m_previewQuality == "half" ? 2 : (m_previewQuality == "quarter" ? 4 : 1);
    const QSize previewSize = previewCanvasSize(divisor);
    const int targetW = previewSize.width();
    const int targetH = previewSize.height();
    PreparedPreviewFrame prepared;
    if(m_decodeWorker && m_decodeWorker->tryGetPreparedRamFrame(m_currentTime.toSeconds(),targetW,targetH,prepared)) {
        publishPreviewComposition({{"__editor_composed",QVariant::fromValue(prepared)}},m_currentTime,previewSize);
        m_seekPending.store(false); return;
    }

    if (m_gpuPreviewEnabled && !needsSeek && m_hasBufferedFrame
        && std::abs(m_lastDecodedTime - m_currentTime.toSeconds()) < .5 / std::max(1.0,projectFps())) {
        publishPreviewComposition(m_lastBufferedFrames,m_currentTime,previewSize);
        return;
    }

    if (m_textTransformBefore && m_textTransformBackground.size() == previewSize) {
        QImage frame = m_textTransformBackground;
        TimelineCompositor::overlayTextLayers(frame, m_project, m_currentTime);
        emit frameUpdated(frame);
        return;
    }

    const auto activeLayers = TimelineCompositor::collectVideoLayers(m_project, m_currentTime);
    QString layerSignature;
    std::vector<FrameLayerRequest> layerRequests;
    const timeline::ClipInstance* activeClip = nullptr;
    for (const auto& layer : activeLayers) {
        if (!layer.clip) continue;
        layerSignature += QString::fromStdString(layer.clip->id) + QLatin1Char('|');
        if (layer.clip->isText || !layer.asset || !layer.asset->hasVideo) continue;

        if (!activeClip) activeClip = layer.clip;
        FrameLayerRequest request;
        request.clipId = QString::fromStdString(layer.clip->id);
        request.filePath = QString::fromStdString(layer.asset->filePath);
        request.sourceTime = TimelineCompositor::sourceTimeFor(*layer.clip, m_currentTime);
        request.sourceFps = layer.asset->fps.toDouble();
        request.sourceWidth = layer.asset->width;
        request.sourceHeight = layer.asset->height;
        layerRequests.push_back(std::move(request));
    }

    if (layerSignature != m_lastPreviewLayerSignature) {
        m_lastPreviewLayerSignature = layerSignature;
        needsSeek = true;
    }

    if (activeLayers.empty()) {
        ++m_frameGen;  
        m_lastRenderedClipId.clear();
        m_seekPending.store(false);
        QImage blank(targetW, targetH, QImage::Format_RGBA8888);
        blank.fill(QColor(14, 14, 14));
        QPainter p(&blank);
        p.setPen(QColor(70, 70, 70));
        p.setFont(QFont("Consolas", 12));
        QString blankLabel = QStringLiteral("NENHUM CLIPE SOB O PLAYHEAD\n");
        blankLabel.append(currentTimecode());
        p.drawText(blank.rect(), Qt::AlignCenter, blankLabel);
        p.end();

        emit frameUpdated(blank);
        return;
    }

    if (layerRequests.empty()) {
        ++m_frameGen;
        m_lastRenderedClipId.clear();
        m_seekPending.store(false);
        publishPreviewComposition({},m_currentTime,previewSize);
        return;
    }

     
     
    if (m_gpuPreviewEnabled || (m_decodeWorker && m_decodeWorker->hasPreparedRanges()) || (!layerRequests.empty() && m_proxyPaths.contains(layerRequests.front().filePath)) || layerRequests.size() > 1
        || timeline::isStillImagePath(layerRequests.front().filePath.toStdString())) {
        if (needsSeek) ++m_frameGen;
        m_lastRenderedClipId = layerRequests.front().clipId.toStdString();
        const quint64 gen = m_frameGen;
        if (m_decodeWorker) {
            m_decodeWorker->requestFrames(layerRequests, needsSeek || !m_isPlaying,
                                          targetW, targetH, gen,
                                          m_currentTime.toSeconds(), projectFps());
        }
        return;
    }

    const FrameLayerRequest& onlyLayer = layerRequests.front();
    activeClip = nullptr;
    for (const auto& layer : activeLayers) {
        if (layer.clip && QString::fromStdString(layer.clip->id) == onlyLayer.clipId) {
            activeClip = layer.clip;
            break;
        }
    }
    if (!activeClip) return;

    if (m_isPlaying && activeClip->id != m_lastRenderedClipId) {
        needsSeek = true;
    }
    m_lastRenderedClipId = activeClip->id;

     
     
     
     
    if (needsSeek) ++m_frameGen;
    const quint64 gen = m_frameGen;

    const QSize fit = TimelineCompositor::fitInside(onlyLayer.sourceWidth, onlyLayer.sourceHeight,
                                                    targetW, targetH);
    QImage instantFrame;
    if (!m_isPlaying && m_decodeWorker) {
        bool cacheHitIsExact = false;
        if (m_decodeWorker->tryGetNearestCachedFrame(onlyLayer.filePath, onlyLayer.sourceTime,
                                                     fit.width(), fit.height(), 0.14,
                                                     instantFrame, cacheHitIsExact)) {
            onFrameReady(instantFrame, gen, m_currentTime.toSeconds());
            if (cacheHitIsExact) return;
            needsSeek = true;
        }
    }

    if (!needsSeek && m_decodeWorker &&
        m_decodeWorker->tryGetCachedOrPrefetchedFrame(onlyLayer.filePath, onlyLayer.sourceTime,
                                                      fit.width(), fit.height(), instantFrame)) {
        onFrameReady(instantFrame, gen, m_currentTime.toSeconds());
        return;
    }

    if (m_decodeWorker) {
        m_decodeWorker->requestFrame(onlyLayer.filePath, onlyLayer.sourceTime,
                                     needsSeek || !m_isPlaying,
                                     fit.width(), fit.height(), gen,
                                     m_currentTime.toSeconds(), projectFps());
    }
}

void ProjectViewModel::onFrameReady(QImage frame, quint64 gen, double tSecs) {
    if (gen != m_frameGen) {
        return;  
    }
    if (m_seekPending.load()) {
        m_seekPending.store(false);
        if (m_isPlaying) {
            m_playbackStartSec = m_currentTime.toSeconds();
            m_playbackClock.restart();
        }
    }
     
     
    const core::RationalTime frameTime =
        core::RationalTime::fromSeconds(tSecs, m_project.activeSequence().fps.inverted());
    const auto& seq = m_project.activeSequence();
    const int divisor = m_previewQuality == "half" ? 2 : (m_previewQuality == "quarter" ? 4 : 1);
    const QSize previewSize = previewCanvasSize(divisor);
    if (frame.isNull()) {
        QImage err(previewSize, QImage::Format_RGBA8888);
        err.fill(QColor(20, 20, 20));
        emit frameUpdated(err);
    } else {
        publishPreviewComposition({{QString::fromStdString(m_lastRenderedClipId),frame}},frameTime,previewSize);
    }
    if (!m_isPlaying) m_idlePrefetchTimer.start();
}

void ProjectViewModel::onFramesReady(const QVariantMap& frames, quint64 gen, double tSecs) {
    if (gen != m_frameGen) return;
    if (m_seekPending.exchange(false) && m_isPlaying) {
        m_playbackStartSec=m_currentTime.toSeconds(); m_playbackClock.restart();
    }
    const auto& seq=m_project.activeSequence();
    const auto time=core::RationalTime::fromSeconds(tSecs,seq.fps.inverted());
    const auto size=previewCanvasSize(m_previewQuality == "half" ? 2 : m_previewQuality == "quarter" ? 4 : 1);
    publishPreviewComposition(frames,time,size);
    if (!m_isPlaying) m_idlePrefetchTimer.start();
}
void ProjectViewModel::beginPropertyGesture() {
    if (!m_propertyGestureBefore) {
        m_propertyGestureBefore = m_project;
        m_propertyGestureDescription = "Ajustar Propriedade";
    }
}

void ProjectViewModel::endPropertyGesture() {
    if (!m_propertyGestureBefore) return;
    auto before = std::move(*m_propertyGestureBefore);
    m_propertyGestureBefore.reset();
    if (before.toJson() != m_project.toJson()) pushUndoSnapshot(before, m_propertyGestureDescription);
}

void ProjectViewModel::undo() {
    core::PerformanceSpan performanceSpan("ui.undo");
    endPropertyGesture();
    finishTextTransform(true);
    finishFadeEdit(true);
    m_undoStack.undo();
    refreshDirtyFromHistory();
}

void ProjectViewModel::redo() {
    core::PerformanceSpan performanceSpan("ui.redo");
    endPropertyGesture();
    finishTextTransform(true);
    finishFadeEdit(true);
    m_undoStack.redo();
    refreshDirtyFromHistory();
}

void ProjectViewModel::saveProject(const QString& fileUrlOrPath) {
    core::PerformanceSpan performanceSpan("ui.saveProject");
    finishTextTransform(false);
    finishFadeEdit(false);
    QString cleanPath = cleanUrl(fileUrlOrPath);
    if (!cleanPath.endsWith(".editorproj", Qt::CaseInsensitive)
        && !cleanPath.endsWith(".json", Qt::CaseInsensitive)) {
        cleanPath += ".editorproj";
    }

    std::filesystem::path fsPath(cleanPath.toStdU16String());
    auto res = m_project.saveToFile(fsPath);
    if (!res) {
        std::cerr << "[ProjectViewModel] Falha ao salvar: " << res.error() << "\n";
        setStatusMessage("Falha ao salvar: " + QString::fromStdString(res.error()));
    } else {
        discardRecoveryAfterSave(cleanPath);
        markHistoryClean();
        setLastProjectPath(cleanPath);
        const bool hadUnsavedChanges = m_projectDirty;
        m_projectDirty = false;
        m_autosavePending = false;
        if (hadUnsavedChanges) emit unsavedChangesChanged();
        emit projectSaved();
        setStatusMessage("Projeto salvo: " + cleanPath);
    }
}

void ProjectViewModel::saveCurrentProject() {
    if (m_lastProjectPath.isEmpty()) {
        setStatusMessage("Escolha um local com Salvar como… antes de salvar o projeto.");
        return;
    }
    saveProject(m_lastProjectPath);
}

void ProjectViewModel::loadProject(const QString& fileUrlOrPath) {
    core::PerformanceSpan performanceSpan("ui.loadProject");
    finishTextTransform(true);
    finishFadeEdit(true);
    loadProjectFile(fileUrlOrPath, {}, false);
}

void ProjectViewModel::recoverAutosave() {
    if (!m_autosaveRecoveryAvailable || m_autosaveRecoveryPath.isEmpty()) return;
    if (!loadProjectFile(m_autosaveRecoveryPath, m_autosaveRecoveryProjectPath, true)) return;

    m_autosaveRecoveryAvailable = false;
    m_projectDirty = true;
    m_autosavePending = true;
    emit autosaveRecoveryChanged();
    emit unsavedChangesChanged();
    setStatusMessage("Autosave recuperado. Salve o projeto para manter as alterações.");
}

bool ProjectViewModel::loadProjectFile(const QString& fileUrlOrPath, const QString& projectPath, bool isRecovery) {
    QString cleanPath = cleanUrl(fileUrlOrPath);
    std::filesystem::path fsPath(cleanPath.toStdU16String());

    auto res = timeline::Project::loadFromFile(fsPath);
    if (!res) {
        std::cerr << "[ProjectViewModel] Falha ao carregar: " << res.error() << "\n";
        setStatusMessage("Falha ao abrir projeto: " + QString::fromStdString(res.error()));
        return false;
    }

    return adoptProject(std::move(res.value()),cleanPath,projectPath,isRecovery);
}

bool ProjectViewModel::adoptProject(timeline::Project project, const QString& cleanPath,
                                  const QString& projectPath, bool isRecovery) {
    resetBackgroundWork();
    stopPlaybackClock();
    m_isPlaying = false;
    if (m_audioPlayer) {
        m_audioPlayer->stop();
    }
    m_currentPlayingAudioFile.clear();
    emit playingChanged();

    m_project = std::move(project);
    clearAudioWaveforms();
    m_undoStack.clear();
    m_cleanHistorySerial = 0;
    m_untrackedChanges = false;
    m_currentTime = core::RationalTime(0, core::Rational(1, 30));
    m_selectedClipId.clear();
    m_selectedLinkedClipId.clear();
    m_selectedClipProps.clear();
    m_lastRenderedClipId.clear();
    m_lastPreviewLayerSignature.clear();
     
    m_clipboard.reset();
    m_clipboardLinked.reset();
    m_clipboardTrackType = "video";
    m_clipboardLinkedTrackType = "audio";
    m_clipboardTrackId.clear();
    m_clipboardLinkedTrackId.clear();
    m_lastRenderedClipId.clear();
    m_currentPlayingAudioClipId.clear();
    if (m_decodeWorker) {
        m_decodeWorker->clearPrefetch();
    }
    if (!isRecovery) {
        discardAutosaveRecovery();
        removeAutosaveFile(cleanPath + ".autosave.editorproj");
    }
    setLastProjectPath(isRecovery ? projectPath : cleanPath);
    const bool hadUnsavedChanges = m_projectDirty;
    m_projectDirty = false;
    m_autosavePending = false;
    if (hadUnsavedChanges) emit unsavedChangesChanged();

    m_assetMetadataSnapshot.clear();
    refreshModelLists();
    emit assetsChanged();
    requestAudioWaveforms();
    requestFrameDecode();
    emit projectChanged();
    emit projectSettingsChanged();
    emit selectionChanged();
    emit positionChanged();
    setStatusMessage(isRecovery ? "Autosave carregado." : "Projeto aberto: " + cleanPath);
    int missingMedia = 0;
    for (const auto& asset : m_project.assets()) {
        if (!QFileInfo(QString::fromStdString(asset.filePath)).isFile()) ++missingMedia;
    }
    if (missingMedia > 0) {
        setStatusMessage(QString("Projeto aberto, mas %1 mídia(s) não foram encontradas. "
                                 "Use Localizar no painel Mídia para religar.").arg(missingMedia));
    }
    discoverPreparedRanges();
    requestCurrentMediaDerivatives();
    return true;
}

bool ProjectViewModel::relinkAsset(const QString& assetId, const QString& fileUrlOrPath) {
    const std::string id = assetId.toStdString();
    auto& assets = m_project.assets();
    const auto found = std::find_if(assets.begin(), assets.end(),
                                    [&](const timeline::MediaAsset& asset) { return asset.id == id; });
    if (found == assets.end()) return false;
    auto probed = probeMediaAsset(cleanUrl(fileUrlOrPath));
    if (!probed) {
        setStatusMessage("Não foi possível usar o arquivo: " + QString::fromStdString(probed.error()));
        return false;
    }
    if (found->hasVideo && !probed.value().hasVideo) {
        setStatusMessage("O arquivo escolhido não tem vídeo; escolha a mesma mídia do projeto.");
        return false;
    }
    timeline::MediaAsset replacement = std::move(probed.value());
    replacement.id = found->id;
    *found = std::move(replacement);
    markProjectDirty();
    clearAudioWaveforms();
    requestAudioWaveforms();
    if (m_decodeWorker) m_decodeWorker->clearPrefetch();
    m_lastRenderedClipId.clear();
    refreshModelLists();
    emit assetsChanged();
    requestFrameDecode(true);
    setStatusMessage("Mídia religada: " + QString::fromStdString(found->fileName));
    return true;
}

QVariantList ProjectViewModel::trackSummaries() const {
    QVariantList result;
    for (const auto& track : m_project.activeSequence().tracks) {
        result.append(QVariantMap{{"type", track.type == timeline::TrackType::Video ? "video" : "audio"},
                                  {"locked", track.locked}});
    }
    return result;
}

bool ProjectViewModel::removeAsset(const QString& assetId) {
    const std::string id = assetId.toStdString();
    auto& assets = m_project.assets();
    const auto found = std::find_if(assets.begin(), assets.end(),
                                    [&](const timeline::MediaAsset& asset) { return asset.id == id; });
    if (found == assets.end()) return false;
    for (const auto& track : m_project.activeSequence().tracks) {
        for (const auto& clip : track.clips) {
            if (clip.assetId == id) {
                setStatusMessage("A mídia está em uso na timeline: remova os clipes antes de tirá-la da biblioteca.");
                return false;
            }
        }
    }
    auto before = m_project;
    const QString name = QString::fromStdString(found->fileName);
    assets.erase(found);
    refreshModelLists();
    emit assetsChanged();
    pushUndoSnapshot(before, "Remover Mídia");
    setStatusMessage("Mídia removida da biblioteca: " + name);
    return true;
}

QVariantList ProjectViewModel::tracks() const {
    if(m_legacyTracksDirty) const_cast<ProjectViewModel*>(this)->rebuildLegacyTrackList();
    return m_tracksList;
}
void ProjectViewModel::rebuildLegacyTrackList() {
    core::PerformanceSpan performanceSpan("ui.legacyTracks");
    m_tracksList.clear();
    std::unordered_map<std::string,const timeline::MediaAsset*> assets;
    for(const auto& asset:m_project.assets()) assets.emplace(asset.id,&asset);
    int index=0;
    for(const auto& track:m_project.activeSequence().tracks) {
        QVariantList clips;
        for(const auto& clip:track.clips) {
            const auto asset=assets.find(clip.assetId);
            clips.append(timelineClipMap(clip,track.type,asset==assets.end()?nullptr:asset->second));
        }
        m_tracksList.append(QVariantMap{{"index",index++},{"id",QString::fromStdString(track.id)},
            {"name",QString::fromStdString(track.name)},{"type",track.type==timeline::TrackType::Video?"video":"audio"},
            {"muted",track.muted},{"locked",track.locked},{"clips",clips}});
    }
    m_legacyTracksDirty=false;
}
void ProjectViewModel::refreshModelLists(bool invalidatePlayback) {
    core::PerformanceSpan performanceSpan("ui.refreshModelLists");
    m_cachedDurationSeconds=m_project.activeSequence().totalDuration().toSeconds();
    if(invalidatePlayback) validatePreparedRanges();
    if(invalidatePlayback && m_decodeWorker) m_decodeWorker->updatePlaybackProject(m_project);
    if(invalidatePlayback) { m_hasBufferedFrame=false; m_lastBufferedFrames.clear(); }
    if(m_assetMetadataSnapshot!=m_project.assets()) {
        m_assetMetadataSnapshot=m_project.assets(); m_assetsList.clear();
        for(const auto& asset:m_project.assets()) {
            m_assetsList.append(QVariantMap{{"id",QString::fromStdString(asset.id)},{"name",QString::fromStdString(asset.fileName)},
                {"filePath",QString::fromStdString(asset.filePath)},{"duration",asset.duration.toSeconds()},
                {"hasVideo",asset.hasVideo},{"hasAudio",asset.hasAudio},{"resolution",QString("%1x%2").arg(asset.width).arg(asset.height)},
                {"codec",QString::fromStdString(asset.videoCodec.empty()?asset.audioCodec:asset.videoCodec)},
                {"missing",!QFileInfo(QString::fromStdString(asset.filePath)).isFile()}});
        }
    }
    bool hasText = false;
    for (const auto& track : m_project.activeSequence().tracks) {
        for (const auto& clip : track.clips) {
            if (clip.isText && !clip.textContent.empty()) { hasText = true; break; }
        }
        if (hasText) break;
    }
    m_hasTextClips = hasText;
    m_legacyTracksDirty=true; ++m_timelineRevision;
    m_timelineModel.synchronizeProject(m_project);
    emit timelineChanged();
    if(invalidatePlayback && m_isPlaying && m_decodeWorker && !m_decodeWorker->playbackBufferReady()) enterPlaybackBuffering();
}
void ProjectViewModel::requestAudioWaveforms() {
    if (m_shutdown) return;
    const auto& assets = m_project.assets();
    const bool hasAudioAssets = std::any_of(assets.begin(), assets.end(), [](const auto& asset) {
        return asset.hasAudio && !asset.filePath.empty();
    });
    if (!hasAudioAssets) return;

    if (!m_audioWaveformWorker) {
        m_audioWaveformWorker = new AudioWaveformWorker(this);
        connect(m_audioWaveformWorker, &AudioWaveformWorker::waveformReady, this,
                [this](const QString& assetId, const QString& filePath, const QVariantList& peaks) {
            const auto* asset = m_project.findAsset(assetId.toStdString());
            if (!asset || QString::fromStdString(asset->filePath) != filePath) return;
            m_audioWaveforms.insert(assetId, peaks);
            QList<QVariantList> levels; levels.append(peaks);
            while (levels.last().size() > 256) {
                const auto& previous = levels.last(); QVariantList next; next.reserve((previous.size()+1)/2);
                for (qsizetype i = 0; i < previous.size(); i += 2)
                    next.append(std::max(previous[i].toDouble(), i+1 < previous.size() ? previous[i+1].toDouble() : 0.0));
                levels.append(next);
            }
            m_waveformLevels[assetId] = std::move(levels);
            ++m_audioWaveformRevision; emit audioWaveformsChanged();
        });
        m_audioWaveformWorker->start(QThread::LowPriority);
    }

    for (const auto& asset : assets) {
        if (!asset.hasAudio || asset.filePath.empty()) continue;
        const QString assetId = QString::fromStdString(asset.id);
        if (m_audioWaveforms.contains(assetId)) continue;
        m_audioWaveformWorker->request(assetId,
                                       QString::fromStdString(asset.filePath),
                                       std::clamp(static_cast<int>(std::min(131072.0,asset.duration.toSeconds()*100)),8192,131072),
                                       asset.duration.toSeconds());
    }
}

void ProjectViewModel::clearAudioWaveforms() {
    m_waveformLevels.clear();
    if (m_audioWaveformWorker) m_audioWaveformWorker->cancelPending();
    if (m_audioWaveforms.isEmpty()) return;
    m_audioWaveforms.clear();
    ++m_audioWaveformRevision; emit audioWaveformsChanged();
}

namespace {

 
 
 
struct ExportAudioState {
    AVFormatContext* fmt{nullptr};
    AVCodecContext* dec{nullptr};
    SwrContext* swr{nullptr};
    AVPacket* pkt{nullptr};
    AVFrame* frame{nullptr};
    int streamIdx{-1};
    std::vector<int16_t> fifo;
    bool eof{false};
    bool opened{false};
    double nextSourceSec{0.0};
    double discardUntilSourceSec{-1.0};
    int64_t leadingSilenceSamples{0};
    bool atBeginning{true};
    int outputSampleRate{48000};
    double originSec{0.0};

    ~ExportAudioState() { close(); }

    void close() {
        if (swr) { swr_free(&swr); swr = nullptr; }
        if (frame) { av_frame_free(&frame); frame = nullptr; }
        if (pkt) { av_packet_free(&pkt); pkt = nullptr; }
        if (dec) { avcodec_free_context(&dec); dec = nullptr; }
        if (fmt) { avformat_close_input(&fmt); fmt = nullptr; }
        fifo.clear();
        streamIdx = -1;
        eof = false;
        opened = false;
        discardUntilSourceSec = -1.0;
        leadingSilenceSamples = 0;
        atBeginning = true;
    }

    bool open(const std::string& path, int sampleRate) {
        close();
        outputSampleRate = sampleRate;
        if (media::openLocalMediaInput(&fmt, path.c_str()) < 0) return false;
        if (avformat_find_stream_info(fmt, nullptr) < 0) return false;
        const AVCodec* decoder = nullptr;
        streamIdx = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
        if (streamIdx < 0 || !decoder) return false;
        AVStream* stream = fmt->streams[streamIdx];
        dec = avcodec_alloc_context3(decoder);
        if (!dec) return false;
        if (avcodec_parameters_to_context(dec, stream->codecpar) < 0) return false;
        dec->pkt_timebase = stream->time_base;
        if (avcodec_open2(dec, decoder, nullptr) < 0) return false;
        AVChannelLayout outLayout = AV_CHANNEL_LAYOUT_STEREO;
        AVChannelLayout inLayout{};
        av_channel_layout_copy(&inLayout, &dec->ch_layout);
        if (inLayout.nb_channels <= 0) av_channel_layout_default(&inLayout, 2);
        if (swr_alloc_set_opts2(&swr, &outLayout, AV_SAMPLE_FMT_S16, outputSampleRate,
                                &inLayout, dec->sample_fmt, dec->sample_rate, 0, nullptr) < 0) {
            av_channel_layout_uninit(&inLayout);
            return false;
        }
        av_channel_layout_uninit(&inLayout);
        if (!swr || swr_init(swr) < 0) return false;
        pkt = av_packet_alloc();
        frame = av_frame_alloc();
        if (!pkt || !frame) return false;
        originSec = media::mediaOriginSeconds(fmt);
        opened = true;
        return true;
    }

    bool seekTo(double srcSec) {
        if (!opened) return false;
        if (atBeginning && srcSec <= 0) {
            atBeginning = false;
            nextSourceSec = 0;
            discardUntilSourceSec = originSec;
            return true;
        }
        atBeginning = false;
        AVStream* stream = fmt->streams[streamIdx];
        const int64_t targetPts = av_rescale_q(
            static_cast<int64_t>(std::max(0.0, srcSec + originSec - 0.1) * AV_TIME_BASE), AV_TIME_BASE_Q, stream->time_base);
        if (av_seek_frame(fmt, streamIdx, targetPts, AVSEEK_FLAG_BACKWARD) < 0) return false;
        avcodec_flush_buffers(dec);
        swr_close(swr);
        if (swr_init(swr) < 0) return false;
        fifo.clear();
        eof = false;
        nextSourceSec = srcSec;
        discardUntilSourceSec = srcSec + originSec;
        leadingSilenceSamples = 0;
        return true;
    }

    bool appendConvertedFrame() {
        const int rate = std::max(1, dec->sample_rate);
        const int64_t delay = swr_get_delay(swr, rate);
        const int maxOut = swr_get_out_samples(swr, frame->nb_samples);
        if (maxOut < 0) return false;
        std::vector<int16_t> converted(static_cast<size_t>(maxOut) * 2);
        uint8_t* output = reinterpret_cast<uint8_t*>(converted.data());
        const int got = swr_convert(swr, &output, maxOut,
            const_cast<const uint8_t**>(frame->data), frame->nb_samples);
        if (got < 0) return false;
        int skip = 0;
        if (discardUntilSourceSec >= 0 && got > 0) {
            const int64_t timestamp = frame->best_effort_timestamp != AV_NOPTS_VALUE
                ? frame->best_effort_timestamp : frame->pts;
            if (timestamp != AV_NOPTS_VALUE) {
                const double start = timestamp * av_q2d(fmt->streams[streamIdx]->time_base)
                    - static_cast<double>(delay) / rate;
                const int64_t offset = std::llround((discardUntilSourceSec - start) * outputSampleRate);
                skip = static_cast<int>(std::clamp<int64_t>(offset, 0, got));
                if (offset < 0) leadingSilenceSamples = -offset;
                if (offset < got) discardUntilSourceSec = -1;
            } else {
                return false;
            }
        }
        fifo.insert(fifo.end(), converted.begin() + skip * 2, converted.begin() + got * 2);
        return true;
    }

    bool drainDecodedFrames() {
        int result = 0;
        while ((result = avcodec_receive_frame(dec, frame)) == 0) {
            if (!appendConvertedFrame()) return false;
        }
        return result == AVERROR(EAGAIN) || result == AVERROR_EOF || result == AVERROR_INVALIDDATA;
    }

    bool ensure(int needSamples) {
        if (!opened) return false;
        while (static_cast<int64_t>(fifo.size() / 2) + leadingSilenceSamples < needSamples && !eof) {
            int ret = av_read_frame(fmt, pkt);
            if (ret < 0) {
                if (ret != AVERROR_EOF) return false;
                eof = true;
                ret = avcodec_send_packet(dec, nullptr);
                if (ret < 0 && ret != AVERROR_EOF) return false;
                if (!drainDecodedFrames()) return false;
                const int capacity = swr_get_out_samples(swr, 0);
                if (capacity < 0) return false;
                std::vector<int16_t> tail(static_cast<size_t>(capacity) * 2);
                uint8_t* output = reinterpret_cast<uint8_t*>(tail.data());
                const int got = swr_convert(swr, &output, capacity, nullptr, 0);
                if (got < 0) return false;
                if (discardUntilSourceSec < 0) fifo.insert(fifo.end(), tail.begin(), tail.begin() + got * 2);
                break;
            }
            if (pkt->stream_index == streamIdx) {
                ret = avcodec_send_packet(dec, pkt);
                av_packet_unref(pkt);
                if (ret == AVERROR_INVALIDDATA) continue;
                if (ret < 0 || !drainDecodedFrames()) return false;
                continue;
            }
            av_packet_unref(pkt);
        }
        return true;
    }

    void take(int16_t* out, int n) {
        const int silent = static_cast<int>(std::min<int64_t>(n, leadingSilenceSamples));
        std::fill(out, out + silent * 2, 0);
        leadingSilenceSamples -= silent;
        const int remaining = n - silent;
        const int avail = static_cast<int>(fifo.size() / 2);
        const int got = std::min(avail, remaining);
        if (got > 0) {
            std::copy(fifo.begin(), fifo.begin() + got * 2, out + silent * 2);
            fifo.erase(fifo.begin(), fifo.begin() + got * 2);
        }
        if (got < remaining) {
            std::fill(out + (silent + got) * 2, out + n * 2, 0);
        }
        nextSourceSec += static_cast<double>(n) / outputSampleRate;
    }
};

inline double audioFadeEnvelope(const timeline::ClipInstance& cl, double timelineSec) {
    const double start = cl.timelineStart.toSeconds();
    const double dur = cl.duration.toSeconds();
    const double elapsed = timelineSec - start;
    double fade = 1.0;
    if (cl.fadeInSeconds > 0.001 && elapsed < cl.fadeInSeconds) {
        fade = std::clamp(elapsed / cl.fadeInSeconds, 0.0, 1.0);
    }
    const double remaining = dur - elapsed;
    if (cl.fadeOutSeconds > 0.001 && remaining < cl.fadeOutSeconds) {
        fade = std::min(fade, std::clamp(remaining / cl.fadeOutSeconds, 0.0, 1.0));
    }
    double transition = 1.0;
    if (cl.transitionInSeconds > 0.001 && elapsed < cl.transitionInSeconds) {
        transition = std::clamp(elapsed / cl.transitionInSeconds, 0.0, 1.0);
    }
    if (cl.transitionOutSeconds > 0.001 && remaining < cl.transitionOutSeconds) {
        transition = std::min(transition,
            std::clamp(remaining / cl.transitionOutSeconds, 0.0, 1.0));
    }
    return std::clamp(fade * transition, 0.0, 1.0);
}

}

void ProjectViewModel::finishExport(bool success, const QString& message, const QString& outputPath) {
    m_isExporting = false;
    m_backgroundPaused.store(m_isPlaying);
    m_exportElapsedSeconds = m_exportClock.isValid() ? m_exportClock.nsecsElapsed() / 1.0e9 : 0.0;
    m_exportClock.invalidate();
    m_exportRemainingSeconds = success ? 0.0 : -1.0;
    m_exportRateFrames = -1;
    m_exportedFilePath = success ? outputPath : QString();
    m_exportProgress = success ? 1.0 : 0.0;
    m_exportStatus = success ? QStringLiteral("Exportação concluída com sucesso!") : message;
    emit exportProgressChanged();
    emit exportFinished(success, message);
}

void ProjectViewModel::updateExportProgress(int64_t framesDone, int64_t totalFrames) {
    if (!m_isExporting || totalFrames <= 0) return;
    const double now = m_exportClock.isValid() ? m_exportClock.nsecsElapsed() / 1.0e9 : 0.0;
    m_exportElapsedSeconds = now;
    m_exportProgress = std::clamp(static_cast<double>(framesDone) / static_cast<double>(totalFrames), 0.0, 1.0);
    // A velocidade é medida a partir do primeiro quadro (sem o tempo de abrir encoder/decoders)
    // e suavizada, para que o tempo restante não oscile a cada atualização.
    if (m_exportRateFrames < 0) {
        m_exportRateFrames = framesDone;
        m_exportRateSeconds = now;
    } else if (now - m_exportRateSeconds >= 0.5 && framesDone > m_exportRateFrames) {
        const double instant = static_cast<double>(framesDone - m_exportRateFrames) / (now - m_exportRateSeconds);
        m_exportFramesPerSecond = m_exportFramesPerSecond > 0.0
            ? m_exportFramesPerSecond * 0.8 + instant * 0.2 : instant;
        m_exportRateFrames = framesDone;
        m_exportRateSeconds = now;
    }
    m_exportRemainingSeconds = m_exportFramesPerSecond > 0.0
        ? static_cast<double>(totalFrames - framesDone) / m_exportFramesPerSecond : -1.0;
    emit exportProgressChanged();
}

bool ProjectViewModel::revealExportedFile() {
    const QFileInfo output(m_exportedFilePath);
    if (m_exportedFilePath.isEmpty() || !output.isFile()) {
        setStatusMessage("O arquivo exportado não está disponível nesta pasta.");
        return false;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(output.absolutePath()))) {
        setStatusMessage("Não foi possível abrir a pasta do vídeo exportado.");
        return false;
    }
    return true;
}

void ProjectViewModel::startExport(const QString& outUrlOrPath, int width, int height,
                                    double fps, int bitrateMbps, bool useHardware) {
     
    startExportWithOptions(outUrlOrPath, width, height, fps, bitrateMbps,
                           "h264", useHardware ? "auto" : "software");
}

void ProjectViewModel::startExportWithOptions(const QString& outUrlOrPath, int width, int height,
                                              double fps, int bitrateMbps,
                                              const QString& videoCodec, const QString& encoderPreference,
                                              int audioBitrateKbps, int audioSampleRate, int audioChannels) {
    if (m_isExporting) return;
    m_exportCanRetryOnCpu = false;
    m_exportClock.start();
    m_exportElapsedSeconds = 0.0;
    m_exportRemainingSeconds = -1.0;
    m_exportFramesPerSecond = 0.0;
    m_exportRateFrames = -1;
    m_exportedFilePath.clear();
    if (width <= 0 || height <= 0 || width % 2 || height % 2 || !isValidProjectFps(fps)
        || bitrateMbps <= 0 || bitrateMbps > 500) {
        finishExport(false, "Parâmetros de exportação inválidos.");
        return;
    }
    if ((audioSampleRate != 44100 && audioSampleRate != 48000 && audioSampleRate != 96000)
        || (audioChannels != 1 && audioChannels != 2) || audioBitrateKbps < 32 || audioBitrateKbps > 320
        || (audioChannels == 1 && audioBitrateKbps > 256)) {
        finishExport(false, "Configuração de áudio inválida. Use 44,1, 48 ou 96 kHz, mono/estéreo e "
                            "32 a 320 kbps (mono até 256 kbps).");
        return;
    }

    const double totalSecs = totalDurationSeconds();
    if (totalSecs <= 0.0) {
        finishExport(false, "Projeto sem conteúdo para exportar.");
        return;
    }

    if (outUrlOrPath.trimmed().isEmpty()) {
        finishExport(false, "Escolha um arquivo de destino para a exportação.");
        return;
    }
    const QUrl outputUrl(outUrlOrPath);
    if (!outputUrl.scheme().isEmpty() && outputUrl.scheme().size() > 1 && !outputUrl.isLocalFile()) {
        finishExport(false, "O destino da exportação deve ser um arquivo local.");
        return;
    }
    QString cleanOut = cleanUrl(outUrlOrPath.trimmed());
    if (!cleanOut.endsWith(".mp4", Qt::CaseInsensitive)) cleanOut += ".mp4";
    cleanOut = QFileInfo(cleanOut).absoluteFilePath();
    const QFileInfo destination(cleanOut);
    const auto sameFile = [&](const QString& path) {
        const QFileInfo other(path);
        if (destination.absoluteFilePath().compare(other.absoluteFilePath(), Qt::CaseInsensitive) == 0) return true;
        if (!destination.exists() || !other.exists()) return false;
        std::error_code error;
        return std::filesystem::equivalent(std::filesystem::path(cleanOut.toStdWString()),
            std::filesystem::path(path.toStdWString()), error) && !error;
    };
    if (!m_lastProjectPath.isEmpty() && sameFile(m_lastProjectPath)) {
        finishExport(false, "O destino não pode substituir o arquivo do projeto.");
        return;
    }
    for (const auto& asset : m_project.assets()) {
        if (sameFile(QString::fromStdString(asset.filePath))) {
            finishExport(false, "O destino não pode substituir uma mídia original do projeto.");
            return;
        }
    }
    for (const auto& track : m_project.activeSequence().tracks) {
        for (const auto& clip : track.clips) {
            if (clip.isText) continue;
            const auto* asset = m_project.findAsset(clip.assetId);
            if (!asset || !QFileInfo(QString::fromStdString(asset->filePath)).isFile()) {
                finishExport(false, "Mídia ausente: " + (asset ? QString::fromStdString(asset->filePath)
                                                            : QString::fromStdString(clip.assetId)));
                return;
            }
        }
    }
    const core::Rational exportFps = fpsToRational(fps);

    m_isExporting = true;
    m_backgroundPaused.store(true);
    m_exportCancel.store(false);
    m_exportProgress = 0.0;
    m_exportStatus = "Inicializando exportador...";
    emit exportProgressChanged();
    pause();

    auto project = m_project;
    const QString codecStr = videoCodec.toLower();
    const QString prefStr = encoderPreference.toLower();

     
    if (m_exportThread) {
        m_exportThread->wait();
        delete m_exportThread;
        m_exportThread = nullptr;
    }
    QThread* exportThread = QThread::create(
        [this, project, totalSecs, cleanOut, width, height, exportFps, bitrateMbps, codecStr, prefStr,
         audioBitrateKbps, audioSampleRate, audioChannels]() mutable {
        const double fps = exportFps.toDouble();
        QString tempOut;
        {
            const QFileInfo destinationInfo(cleanOut);
            QDir destinationDir = destinationInfo.absoluteDir();
            for (const QString& stale : destinationDir.entryList(
                     {destinationInfo.fileName() + ".*.part.mp4"}, QDir::Files | QDir::NoSymLinks)) {
                QFile::remove(destinationDir.filePath(stale));
            }
            QTemporaryFile temporary(cleanOut + ".XXXXXX.part.mp4");
            if (!temporary.open()) {
                QMetaObject::invokeMethod(this, [this, error = temporary.errorString()] {
                    finishExport(false, "Não foi possível criar o arquivo temporário: " + error);
                }, Qt::QueuedConnection);
                return;
            }
            tempOut = temporary.fileName();
            temporary.setAutoRemove(false);
        }
         
         
         
        struct TempFileGuard {
            QString path;
            void removeNow() {
                std::error_code ec;
                std::filesystem::remove(std::filesystem::path(path.toStdU16String()), ec);
            }
            ~TempFileGuard() { removeNow(); }
        } tempGuard{tempOut};
        exporter::ExportSettings settings;
        settings.outputPath = tempOut.toStdString();
        settings.width = width;
        settings.height = height;
        settings.fps = exportFps;
        settings.bitrateMbps = bitrateMbps;
        settings.videoCodec = codecStr.toStdString();
        settings.encoderPreference = prefStr.toStdString();
        settings.preferHardware = (prefStr != "software");
        settings.sampleRate = audioSampleRate;
        settings.audioChannels = audioChannels;
        settings.audioBitrateKbps = audioBitrateKbps;
        settings.enableAudio = true;

        exporter::ExportPipeline pipeline;
        const bool profileExport = qEnvironmentVariableIsSet("EDITOR_EXPORT_PROFILE");
        using ExportClock = std::chrono::steady_clock;
        std::array<double, 6> stageSeconds{};
        ExportClock::time_point stageStart;
        const auto recordStage = [&](size_t index) {
            if (!profileExport) return;
            const auto now = ExportClock::now();
            stageSeconds[index] += std::chrono::duration<double>(now - stageStart).count();
            stageStart = now;
        };
        GpuExportRenderer gpuRenderer;
        gpuRenderer.setCancelFlag(&m_exportCancel);
        bool gpuProcessing = prefStr != "software"
            && !qEnvironmentVariableIsSet("EDITOR_EXPORT_DISABLE_GPU_PROCESSING");
        if (gpuProcessing) {
            const auto initialized = gpuRenderer.initialize(width, height);
            gpuProcessing = initialized.isOk();
            if (!initialized) std::cerr << "[ExportGPU] " << initialized.error() << std::endl;
        }
        const bool wantNativeFrames = gpuProcessing && (prefStr == "nvidia" || prefStr == "auto");
        auto initRes = pipeline.initialize(settings, wantNativeFrames ? gpuRenderer.frames() : nullptr);
        if (!initRes && wantNativeFrames) {
            std::cerr << "[ExportGPU] Native initialization fallback: " << initRes.error() << std::endl;
            initRes = pipeline.initialize(settings);
        }
        if (!initRes) {
            const std::string errMsg = initRes.error();
            const bool canRetryOnCpu = pipeline.videoEncoderUnavailable()
                && (prefStr == "nvidia" || prefStr == "amd" || prefStr == "intel");
            const QString failureMessage = canRetryOnCpu
                ? QStringLiteral("A GPU/driver não aceitou %1 em %2 × %3, %4 fps e %5 Mbps. "
                                 "Essa combinação pode exceder a capacidade do encoder. "
                                 "Tente por CPU ou selecione Automático para manter as opções escolhidas.")
                    .arg(codecStr.toUpper()).arg(width).arg(height).arg(fps, 0, 'g', 8).arg(bitrateMbps)
                : "Erro ao inicializar: " + QString::fromStdString(errMsg);
            std::cerr << "[ExportInit] " << errMsg << std::endl;
            pipeline.abort();
            tempGuard.removeNow();
            QMetaObject::invokeMethod(this, [this, canRetryOnCpu, failureMessage]() {
                m_exportCanRetryOnCpu = canRetryOnCpu;
                finishExport(false, failureMessage);
            }, Qt::QueuedConnection);
            return;
        }

        const std::string encoderName = pipeline.usedEncoderName();
        const std::string audioName = pipeline.usedAudioEncoderName();
        QMetaObject::invokeMethod(this, [this, encoderName, audioName]() {
            QString msg = "Codificando com: " + QString::fromStdString(encoderName);
            if (!audioName.empty()) msg += " + " + QString::fromStdString(audioName);
            m_exportStatus = msg;
            emit exportProgressChanged();
        }, Qt::QueuedConnection);

        const int64_t totalFrames = static_cast<int64_t>(std::ceil(totalSecs * fps - 1e-6));
        const int sampleRate = audioSampleRate;
        const int64_t totalAudioSamples =
            static_cast<int64_t>(std::ceil(totalSecs * sampleRate));
        int64_t gpuFrames = 0, composedFrames = 0;
        auto lastProgressUpdate = ExportClock::now();

        struct DecodeDeviceHolder {
            AVBufferRef* device{nullptr};
            ~DecodeDeviceHolder() { av_buffer_unref(&device); }
        } exportDecodeDevice;
        if (prefStr != "software")
            av_hwdevice_ctx_create(&exportDecodeDevice.device, AV_HWDEVICE_TYPE_D3D11VA, nullptr, nullptr, 0);
        std::map<std::string, std::unique_ptr<NativePreviewDecoder>> videoDecoders;
        std::map<std::string, QImage> rawStillImages;
        std::map<std::string, QImage> stillImages;
        std::map<std::string, std::unique_ptr<ExportAudioState>> audioDecoders;
        std::unordered_map<std::string, double> clipEndSeconds;
        {
            const auto& s0 = project.activeSequence();
            for (const auto& trk : s0.tracks) {
                for (const auto& cl : trk.clips) {
                    clipEndSeconds[cl.id] = cl.timelineEnd().toSeconds();
                }
            }
        }
         
         
         
        std::set<std::string> linkedAudioLinkIds;
        {
            const auto& s0 = project.activeSequence();
            for (const auto& trk : s0.tracks) {
                if (trk.type != timeline::TrackType::Audio) continue;
                for (const auto& cl : trk.clips) {
                    if (!cl.linkId.empty()) linkedAudioLinkIds.insert(cl.linkId);
                }
            }
        }
         
        auto linkedCoversAt = [&](const timeline::ClipInstance& vcl, double tSec) {
            if (vcl.linkId.empty() ||
                linkedAudioLinkIds.count(vcl.linkId) == 0) {
                return false;
            }
            const core::RationalTime t =
                core::RationalTime::fromSeconds(tSec, core::Rational(1, 1000));
            const auto& s0 = project.activeSequence();
            for (const auto& trk : s0.tracks) {
                if (trk.type != timeline::TrackType::Audio) continue;
                for (const auto& c : trk.clips) {
                    if (c.id != vcl.id && c.linkId == vcl.linkId && c.contains(t)) {
                        return true;
                    }
                }
            }
            return false;
        };

        auto failExport = [&](const QString& msg) {
            pipeline.abort();
            tempGuard.removeNow();
            QMetaObject::invokeMethod(this, [this, msg]() {
                finishExport(false, msg);
            }, Qt::QueuedConnection);
        };

        std::vector<int16_t> mixBuf;
        std::vector<int16_t> clipBuf;

        for (int64_t f = 0; f < totalFrames; ++f) {
            if (m_exportCancel.load()) {
                 
                 
                 
                pipeline.abort();
                tempGuard.removeNow();
                QMetaObject::invokeMethod(this, [this]() {
                    finishExport(false, "Exportação cancelada pelo usuário.");
                }, Qt::QueuedConnection);
                return;
            }

            if (profileExport) stageStart = ExportClock::now();
            core::RationalTime t(f, core::Rational(exportFps.den(), exportFps.num()));

             
            bool directFrame = false;
            QImage composed;
            if (gpuProcessing) {
                const auto rendered = gpuRenderer.render(project, t);
                if (rendered) {
                    directFrame = rendered.value();
                } else {
                    std::cerr << "[Export] GPU indisponível, seguindo pela CPU: " << rendered.error() << "\n";
                    gpuProcessing = false;
                }
            }
            if (!directFrame) {
            ++composedFrames;
            auto layers = TimelineCompositor::collectVideoLayers(project, t);
            std::vector<std::pair<std::string, QImage>> decoded;
            decoded.reserve(layers.size());
            for (const auto& layer : layers) {
                const auto* cl = layer.clip;
                if (!cl || cl->isText) continue;
                const auto* asset = layer.asset;
                if (!asset || !asset->hasVideo) continue;
                const QSize fit = TimelineCompositor::fitInside(asset->width, asset->height,
                                                                width, height);
                if (timeline::isStillImagePath(asset->filePath)) {
                    const QSize stillFit = TimelineCompositor::stillTargetSize(
                        asset->width, asset->height, width, height, cl->maxScale());
                    const std::string stillKey = asset->id + "|" + std::to_string(stillFit.width()) + "x" + std::to_string(stillFit.height());
                    auto still = stillImages.find(stillKey);
                    if (still == stillImages.end()) {
                        auto raw = rawStillImages.find(asset->id);
                        if (raw == rawStillImages.end()) {
                            if (rawStillImages.size() >= 2) rawStillImages.clear();
                            raw = rawStillImages.emplace(asset->id,
                                TimelineCompositor::loadStillImage(asset->filePath, {})).first;
                        }
                        QImage scaled = raw->second;
                        if (!scaled.isNull() && stillFit.isValid() && scaled.size() != stillFit) {
                            scaled = scaled.scaled(stillFit, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                        }
                        if (stillImages.size() >= 16) stillImages.clear();
                        still = stillImages.emplace(stillKey, std::move(scaled)).first;
                    }
                    if (still->second.isNull()) { failExport("Não foi possível ler a imagem: " + QString::fromStdString(asset->filePath)); return; }
                    decoded.emplace_back(cl->id, still->second);
                    continue;
                }
                auto it = videoDecoders.find(cl->id);
                if (it == videoDecoders.end()) {
                    it = videoDecoders.emplace(cl->id, std::make_unique<NativePreviewDecoder>(
                        QString::fromStdString(asset->filePath), exportDecodeDevice.device)).first;
                }
                core::RationalTime srcTime = TimelineCompositor::sourceTimeFor(*cl, t);
                const auto picture = it->second->frameAt(srcTime.toSeconds(), [this] { return m_exportCancel.load(); });
                if (!picture) { failExport("Erro ao ler vídeo: " + QString::fromStdString(picture.error())); return; }
                QImage img = nativePreviewImage(picture.value(), fit);
                if (img.isNull()) { failExport("Não foi possível converter o quadro de vídeo."); return; }
                decoded.emplace_back(cl->id, std::move(img));
            }
            recordStage(0);
            composed = TimelineCompositor::compositeVideoLayers(
                project, t, width, height, decoded);
            recordStage(1);
            if (composed.format() != QImage::Format_RGBA8888) {
                composed = composed.convertToFormat(QImage::Format_RGBA8888);
            }
            if (composed.isNull()) { failExport("Memoria insuficiente para compor quadro de video."); return; }
            } else {
                ++gpuFrames;
                recordStage(0);
            }

            recordStage(2);
            auto vencRes = !directFrame ? pipeline.encodeVideoFrame(composed.constBits(), width, height, f)
                : pipeline.acceptsNativeFrames() ? pipeline.encodeNativeVideoFrame(gpuRenderer.frame(), f)
                : pipeline.encodeDownloadedVideoFrame(gpuRenderer.frame(), f);
            recordStage(3);
            if (!vencRes) {
                if (prefStr != "software") {
                    QMetaObject::invokeMethod(this, [this] { m_exportCanRetryOnCpu = true; }, Qt::QueuedConnection);
                }
                failExport("Erro ao codificar vídeo no frame " + QString::number(f) +
                           ": " + QString::fromStdString(vencRes.error()));
                return;
            }

             
            const int64_t aStart = (f * sampleRate * exportFps.den()) / exportFps.num();
            const int64_t aEnd = std::min(totalAudioSamples,
                ((f + 1) * sampleRate * exportFps.den()) / exportFps.num());
            const int chunkN = static_cast<int>(std::max<int64_t>(0, aEnd - aStart));
            if (chunkN > 0 && pipeline.hasAudio() && aStart < totalAudioSamples) {
                mixBuf.assign(static_cast<size_t>(chunkN) * 2, 0);
                std::vector<int32_t> mixL(chunkN, 0), mixR(chunkN, 0);
                const double chunkT0 = static_cast<double>(aStart) / sampleRate;
                const double chunkT1 = static_cast<double>(aEnd) / sampleRate;
                const auto& seq = project.activeSequence();
                for (const auto& trk : seq.tracks) {
                    if (trk.muted) continue;
                    const double trackVol =
                        (trk.type == timeline::TrackType::Audio) ? trk.volume : 1.0;
                    for (const auto& cl : trk.clips) {
                        if (cl.isText) continue;
                        if (std::abs(cl.speed - 1.0) > 1e-3) continue;
                        const auto* asset = project.findAsset(cl.assetId);
                        if (!asset || !asset->hasAudio) continue;
                        const double clipStart = cl.timelineStart.toSeconds();
                        const double clipEnd = cl.timelineEnd().toSeconds();
                        const double segStart = std::max(chunkT0, clipStart);
                        const double segEnd = std::min(chunkT1, clipEnd);
                        if (segEnd <= segStart + 1e-9) continue;
                         
                         
                        if (trk.type != timeline::TrackType::Audio &&
                            linkedCoversAt(cl, (segStart + segEnd) * 0.5)) {
                            continue;
                        }
                        const int segOff = static_cast<int>(std::llround((segStart - chunkT0) * sampleRate));
                        const int segN = static_cast<int>(std::llround((segEnd - segStart) * sampleRate));
                        if (segN <= 0) continue;
                        auto ait = audioDecoders.find(cl.id);
                        if (ait == audioDecoders.end()) {
                            auto st = std::make_unique<ExportAudioState>();
                            if (!st->open(asset->filePath, sampleRate)) { failExport("Erro ao abrir áudio: " + QString::fromStdString(asset->filePath)); return; }
                            ait = audioDecoders.emplace(cl.id, std::move(st)).first;
                            if (!ait->second->seekTo(cl.sourceIn.toSeconds())) { failExport("Erro ao buscar o início do áudio."); return; }
                        }
                        ExportAudioState& st = *ait->second;
                        const double needSrc = cl.sourceIn.toSeconds() + (segStart - clipStart);
                        if (!st.opened || std::abs(st.nextSourceSec - needSrc) > 0.08) {
                            if (!st.seekTo(std::max(0.0, needSrc))) { failExport("Erro ao buscar trecho de áudio."); return; }
                        }
                        if (!st.ensure(segN)) { failExport("Erro ao decodificar ou converter áudio."); return; }
                        clipBuf.assign(static_cast<size_t>(segN) * 2, 0);
                        st.take(clipBuf.data(), segN);
                        const double vol = cl.volume * trackVol;
                        for (int i = 0; i < segN; ++i) {
                            const double timelineT = segStart + static_cast<double>(i) / sampleRate;
                            const double g = audioFadeEnvelope(cl, timelineT) * vol;
                            const int idx = segOff + i;
                            if (idx < 0 || idx >= chunkN) continue;
                            mixL[idx] += static_cast<int32_t>(clipBuf[i * 2] * g);
                            mixR[idx] += static_cast<int32_t>(clipBuf[i * 2 + 1] * g);
                        }
                    }
                }
                for (int i = 0; i < chunkN; ++i) {
                    mixBuf[i * 2] = media::softLimitSample(mixL[i]);
                    mixBuf[i * 2 + 1] = media::softLimitSample(mixR[i]);
                }
                auto aencRes = pipeline.encodeAudioSamples(mixBuf.data(), chunkN);
                if (!aencRes) {
                    failExport("Erro ao codificar áudio: " + QString::fromStdString(aencRes.error()));
                    return;
                }
            }

            recordStage(4);
            const auto progressNow = ExportClock::now();
            if (f + 1 == totalFrames || progressNow - lastProgressUpdate >= std::chrono::milliseconds(50)) {
                lastProgressUpdate = progressNow;
                const int64_t done = f + 1;
                QMetaObject::invokeMethod(this, [this, done, totalFrames]() {
                    updateExportProgress(done, totalFrames);
                }, Qt::QueuedConnection);
            }
            recordStage(5);

            if (f % 15 == 0) {
                const double videoTimeSec = t.toSeconds();
                const double audioTimeSec = static_cast<double>(aStart) / sampleRate;
                for (auto it = videoDecoders.begin(); it != videoDecoders.end(); ) {
                    const auto endIt = clipEndSeconds.find(it->first);
                    if (endIt != clipEndSeconds.end() && endIt->second < videoTimeSec - 1e-6) {
                        it = videoDecoders.erase(it);
                    } else {
                        ++it;
                    }
                }
                for (auto it = audioDecoders.begin(); it != audioDecoders.end(); ) {
                    const auto endIt = clipEndSeconds.find(it->first);
                    if (endIt != clipEndSeconds.end() && endIt->second < audioTimeSec - 1e-6) {
                        it = audioDecoders.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
        }

        if (profileExport) {
            QJsonObject timings{{"frames", static_cast<double>(totalFrames)},
                {"encoder", QString::fromStdString(encoderName)},
                {"gpu_frames", static_cast<double>(gpuFrames)},
                {"composed_frames", static_cast<double>(composedFrames)}};
            const char* names[] = {"decode_and_scale", "compose", "copy_rgba",
                "convert_encode_mux_video", "audio", "progress"};
            for (size_t i = 0; i < stageSeconds.size(); ++i) timings[names[i]] = stageSeconds[i];
            std::cerr << "[ExportProfile] " << QJsonDocument(timings).toJson(QJsonDocument::Compact).constData() << std::endl;
        }

        auto finRes = pipeline.finalize();
        if (!finRes) {
            failExport("Erro ao finalizar arquivo: " + QString::fromStdString(finRes.error()));
            return;
        }

        if (m_exportCancel.load()) { failExport("Exportação cancelada pelo usuário."); return; }

         
        {
            std::error_code ec;
            std::filesystem::path tmpPath(tempOut.toStdU16String());
            std::filesystem::path outPath(cleanOut.toStdU16String());
#ifdef _WIN32
            if (!MoveFileExW(tmpPath.c_str(), outPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                ec = std::error_code(static_cast<int>(GetLastError()), std::system_category());
            }
#else
            std::filesystem::rename(tmpPath, outPath, ec);
#endif
            if (ec) {
                failExport("Falha ao concluir arquivo final: " + QString::fromStdString(ec.message()));
                return;
            }
        }

        QMetaObject::invokeMethod(this, [this, cleanOut]() {
            finishExport(true, "Arquivo exportado: " + cleanOut, cleanOut);
        }, Qt::QueuedConnection);
    });

     
     
    m_exportThread = exportThread;
    exportThread->start(QThread::LowPriority);
}

}
