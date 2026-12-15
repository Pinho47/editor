// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QElapsedTimer>
#include <QThread>
#include <QImage>
#include <QThreadPool>
#include <QFutureWatcher>
#include <QSettings>
#include <atomic>
#include <memory>
#include <optional>
#include <thread>
#include <functional>

#include "timeline/Project.h"
#include "core/UndoStack.h"
#include "media/MediaProbe.h"
#include "media/AudioPlayer.h"
#include "export/ExportPipeline.h"
#include "AudioWaveformWorker.h"
#include "VideoFrameProvider.h"
#include "FrameDecodeWorker.h"
#include "TimelineModels.h"

namespace editor::app {

class ProjectSnapshotCommand;

class ProjectViewModel : public QObject {
    Q_OBJECT
    friend class ProjectSnapshotCommand;

    Q_PROPERTY(QString projectName READ projectName NOTIFY projectChanged)
    Q_PROPERTY(bool hasSavedProjectPath READ hasSavedProjectPath NOTIFY projectPathChanged)
    Q_PROPERTY(bool hasUnsavedChanges READ hasUnsavedChanges NOTIFY unsavedChangesChanged)
    Q_PROPERTY(QVariantList assets READ assets NOTIFY assetsChanged)
    Q_PROPERTY(QVariantMap audioWaveforms READ audioWaveforms NOTIFY audioWaveformsChanged)
    Q_PROPERTY(int audioWaveformRevision READ audioWaveformRevision NOTIFY audioWaveformsChanged)
    Q_PROPERTY(QVariantList trackSummaries READ trackSummaries NOTIFY timelineChanged)
    Q_PROPERTY(QVariantMap mediaThumbnails READ mediaThumbnails NOTIFY mediaThumbnailsChanged)
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY timelineChanged)
    Q_PROPERTY(int trackCount READ trackCount NOTIFY timelineChanged)
    Q_PROPERTY(quint64 timelineRevision READ timelineRevision NOTIFY timelineChanged)
    Q_PROPERTY(bool hasTextClips READ hasTextClips NOTIFY timelineChanged)
    Q_PROPERTY(QAbstractItemModel* timelineModel READ timelineModel CONSTANT)
    Q_PROPERTY(double currentPositionSeconds READ currentPositionSeconds WRITE seek NOTIFY positionChanged)
    Q_PROPERTY(double totalDurationSeconds READ totalDurationSeconds NOTIFY timelineChanged)
    Q_PROPERTY(QString currentTimecode READ currentTimecode NOTIFY positionChanged)
    Q_PROPERTY(QString totalTimecode READ totalTimecode NOTIFY timelineChanged)
    Q_PROPERTY(QString themeMode READ themeMode WRITE setThemeMode NOTIFY themeModeChanged)
    Q_PROPERTY(bool playbackBuffering READ playbackBuffering NOTIFY playbackBufferingChanged)
    Q_PROPERTY(bool prioritizePreviewFluency READ prioritizePreviewFluency WRITE setPrioritizePreviewFluency NOTIFY playbackBufferingChanged)
    Q_PROPERTY(QVariantMap previewStatistics READ previewStatistics NOTIFY playbackBufferingChanged)
    Q_PROPERTY(QVariantMap performanceStatistics READ performanceStatistics NOTIFY playbackBufferingChanged)
    Q_PROPERTY(bool gpuPreviewEnabled READ gpuPreviewEnabled WRITE setGpuPreviewEnabled NOTIFY gpuPreviewChanged)
    Q_PROPERTY(bool previewPresentationFeedback READ previewPresentationFeedback WRITE setPreviewPresentationFeedback NOTIFY gpuPreviewChanged)
    Q_PROPERTY(bool previewPresentationActive READ previewPresentationActive WRITE setPreviewPresentationActive NOTIFY gpuPreviewChanged)
    Q_PROPERTY(double previewFramePosition READ previewFramePosition NOTIFY previewFrameChanged)
    Q_PROPERTY(quint64 previewFrameSerial READ previewFrameSerial NOTIFY previewFrameChanged)
    Q_PROPERTY(double playbackBufferProgress READ playbackBufferProgress NOTIFY playbackBufferingChanged)
    Q_PROPERTY(bool isPlaying READ isPlaying NOTIFY playingChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QString previewFrameUrl READ previewFrameUrl NOTIFY previewFrameChanged)
    Q_PROPERTY(QString selectedClipId READ selectedClipId NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedLinkedClipId READ selectedLinkedClipId NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap selectedClipProps READ selectedClipProps NOTIFY selectionChanged)
    Q_PROPERTY(bool isExporting READ isExporting NOTIFY exportProgressChanged)
    Q_PROPERTY(double exportProgress READ exportProgress NOTIFY exportProgressChanged)
    Q_PROPERTY(QString exportStatus READ exportStatus NOTIFY exportProgressChanged)
    Q_PROPERTY(bool exportCanRetryOnCpu READ exportCanRetryOnCpu NOTIFY exportProgressChanged)
    Q_PROPERTY(double exportElapsedSeconds READ exportElapsedSeconds NOTIFY exportProgressChanged)
    Q_PROPERTY(double exportRemainingSeconds READ exportRemainingSeconds NOTIFY exportProgressChanged)
    Q_PROPERTY(double exportFramesPerSecond READ exportFramesPerSecond NOTIFY exportProgressChanged)
    Q_PROPERTY(QString exportedFilePath READ exportedFilePath NOTIFY exportProgressChanged)

     
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(bool ioBusy READ ioBusy NOTIFY ioBusyChanged)
    Q_PROPERTY(QString backgroundStatus READ backgroundStatus NOTIFY backgroundStatusChanged)
    Q_PROPERTY(QVariantList preparedPreviewRanges READ preparedPreviewRanges NOTIFY preparedPreviewRangesChanged)
    Q_PROPERTY(bool previewPreparationRunning READ previewPreparationRunning NOTIFY backgroundStatusChanged)

    Q_PROPERTY(int projectWidth READ projectWidth WRITE setProjectWidth NOTIFY projectSettingsChanged)
    Q_PROPERTY(int projectHeight READ projectHeight WRITE setProjectHeight NOTIFY projectSettingsChanged)
    Q_PROPERTY(double projectFps READ projectFps WRITE setProjectFps NOTIFY projectSettingsChanged)
    Q_PROPERTY(int projectBitrateMbps READ projectBitrateMbps WRITE setProjectBitrateMbps NOTIFY projectSettingsChanged)

    Q_PROPERTY(QString previewQuality READ previewQuality WRITE setPreviewQuality NOTIFY previewQualityChanged)

    Q_PROPERTY(int ramCacheUsedMb READ ramCacheUsedMb NOTIFY ramCacheChanged)
    Q_PROPERTY(int ramCacheLimitMb READ ramCacheLimitMb WRITE setRamCacheLimitMb NOTIFY ramCacheChanged)

    Q_PROPERTY(double selectedClipFadeIn READ selectedClipFadeIn WRITE setSelectedClipFadeIn NOTIFY selectedClipFadeChanged)
    Q_PROPERTY(double selectedClipFadeOut READ selectedClipFadeOut WRITE setSelectedClipFadeOut NOTIFY selectedClipFadeChanged)

    Q_PROPERTY(double previewVolume READ previewVolume WRITE setPreviewVolume NOTIFY previewVolumeChanged)
    Q_PROPERTY(bool isMuted READ isMuted WRITE setIsMuted NOTIFY mutedChanged)
    Q_PROPERTY(QString autosaveStatus READ autosaveStatus NOTIFY autosaveChanged)
    Q_PROPERTY(bool autosaveRecoveryAvailable READ autosaveRecoveryAvailable NOTIFY autosaveRecoveryChanged)

    Q_PROPERTY(bool isSelectedClipText READ isSelectedClipText NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedClipTextContent READ selectedClipTextContent WRITE setSelectedClipTextContent NOTIFY selectionChanged)
    Q_PROPERTY(int selectedClipTextFontSize READ selectedClipTextFontSize WRITE setSelectedClipTextFontSize NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedClipTextFontFamily READ selectedClipTextFontFamily WRITE setSelectedClipTextFontFamily NOTIFY selectionChanged)
    Q_PROPERTY(int selectedClipTextInAnimation READ selectedClipTextInAnimation WRITE setSelectedClipTextInAnimation NOTIFY selectionChanged)
    Q_PROPERTY(int selectedClipTextOutAnimation READ selectedClipTextOutAnimation WRITE setSelectedClipTextOutAnimation NOTIFY selectionChanged)
    Q_PROPERTY(QStringList availableFontFamilies READ availableFontFamilies CONSTANT)

public:
    explicit ProjectViewModel(VideoFrameProvider* frameProvider = nullptr, QObject* parent = nullptr);
    ~ProjectViewModel() override;
    void shutdown();

    void setFrameProvider(VideoFrameProvider* provider) { m_frameProvider = provider; }

    [[nodiscard]] QString projectName() const;
    [[nodiscard]] bool hasSavedProjectPath() const noexcept { return !m_lastProjectPath.isEmpty(); }
    [[nodiscard]] bool hasUnsavedChanges() const noexcept { return m_projectDirty; }
    [[nodiscard]] QVariantList assets() const { return m_assetsList; }
    [[nodiscard]] QVariantMap audioWaveforms() const { return m_audioWaveforms; }
    [[nodiscard]] int audioWaveformRevision() const { return m_audioWaveformRevision; }
    [[nodiscard]] QVariantList trackSummaries() const;
    QVariantMap mediaThumbnails() const { return m_thumbnailUrls; }
    QVariantList tracks() const;
    int trackCount() const { return static_cast<int>(m_project.activeSequence().tracks.size()); }
    quint64 timelineRevision() const { return m_timelineRevision; }
    [[nodiscard]] bool hasTextClips() const { return m_hasTextClips; }
    QAbstractItemModel* timelineModel() { return &m_timelineModel; }
    Q_INVOKABLE void setTimelineViewport(double start, double end) {
        m_timelineModel.setViewport(start, end, m_selectedClipId, m_selectedLinkedClipId);
    }
    [[nodiscard]] double currentPositionSeconds() const { return m_currentTime.toSeconds(); }
    [[nodiscard]] double totalDurationSeconds() const;
    [[nodiscard]] QString currentTimecode() const;
    [[nodiscard]] QString themeMode() const { return m_themeMode; }
    Q_INVOKABLE void setThemeMode(const QString& mode);
    [[nodiscard]] QString totalTimecode() const;
    [[nodiscard]] bool playbackBuffering() const { return m_playbackBuffering; }
    bool prioritizePreviewFluency() const { return m_prioritizePreviewFluency; }
    void setPrioritizePreviewFluency(bool enabled);
    QVariantMap previewStatistics() const;
    QVariantMap performanceStatistics() const;
    bool gpuPreviewEnabled() const { return m_gpuPreviewEnabled; }
    void setGpuPreviewEnabled(bool enabled);
    bool previewPresentationFeedback() const { return m_presentationFeedback; }
    bool previewPresentationActive() const { return m_presentationActive; }
    double previewFramePosition() const { return m_lastDecodedTime; }
    quint64 previewFrameSerial() const { return m_previewSerial; }
    void setPreviewPresentationFeedback(bool enabled) { m_presentationFeedback=enabled; m_presentationPending=false; emit gpuPreviewChanged(); }
    void setPreviewPresentationActive(bool active);
    Q_INVOKABLE void resetPreviewDevice();
    Q_INVOKABLE void beginPropertyGesture();
    Q_INVOKABLE void endPropertyGesture();
    Q_INVOKABLE bool relinkAsset(const QString& assetId, const QString& fileUrlOrPath);
    Q_INVOKABLE bool removeAsset(const QString& assetId);
    Q_INVOKABLE void acknowledgePreviewFrame(double seconds,quint64 serial);
    [[nodiscard]] double playbackBufferProgress() const { return m_playbackBufferProgress; }
    [[nodiscard]] bool isPlaying() const { return m_isPlaying; }
    [[nodiscard]] bool canUndo() const { return m_undoStack.canUndo(); }
    [[nodiscard]] bool canRedo() const { return m_undoStack.canRedo(); }
    [[nodiscard]] QString previewFrameUrl() const { return m_previewFrameUrl; }
    [[nodiscard]] QString selectedClipId() const { return m_selectedClipId; }
    [[nodiscard]] QString selectedLinkedClipId() const { return m_selectedLinkedClipId; }
    [[nodiscard]] QVariantMap selectedClipProps() const { return m_selectedClipProps; }
    [[nodiscard]] bool isExporting() const { return m_isExporting; }
    [[nodiscard]] double exportProgress() const { return m_exportProgress; }
    [[nodiscard]] QString exportStatus() const { return m_exportStatus; }
    [[nodiscard]] bool exportCanRetryOnCpu() const { return m_exportCanRetryOnCpu; }
    [[nodiscard]] double exportElapsedSeconds() const { return m_exportElapsedSeconds; }
    // Estimativa do tempo restante em segundos; negativa enquanto ainda não há medição confiável.
    [[nodiscard]] double exportRemainingSeconds() const { return m_exportRemainingSeconds; }
    [[nodiscard]] double exportFramesPerSecond() const { return m_exportFramesPerSecond; }
    [[nodiscard]] QString exportedFilePath() const { return m_exportedFilePath; }
    Q_INVOKABLE bool revealExportedFile();
    [[nodiscard]] QString statusMessage() const { return m_statusMessage; }
    bool ioBusy() const { return m_ioJobs > 0; }
    QString backgroundStatus() const { return m_backgroundStatus; }
    Q_INVOKABLE void importMediaAsync(const QString& path);
    Q_INVOKABLE void saveProjectAsync(const QString& path);
    Q_INVOKABLE void loadProjectAsync(const QString& path);
    Q_INVOKABLE void saveCurrentProjectAsync();
    Q_INVOKABLE void preparePreviewMedia();
    Q_INVOKABLE void requestMediaThumbnail(const QString& assetId);
    Q_INVOKABLE void clearDerivedCache();
    Q_INVOKABLE QVariantList waveformForZoom(const QString& assetId, double pixelsPerSecond) const;
    Q_INVOKABLE QVariantList waveformSlice(const QString& assetId, double sourceStartSec, double sourceEndSec, int bucketCount) const;
    Q_INVOKABLE void preparePreviewRange(double start, double end, bool disk = false);
    Q_INVOKABLE void prepareSelectedPreview(bool disk = false);
    Q_INVOKABLE void cancelPreviewPreparation();
    QVariantList preparedPreviewRanges() const;
    bool previewPreparationRunning() const { return m_rangeInFlight || m_proxyInFlight || m_pendingRange.has_value() || !m_proxyQueue.isEmpty(); }

    [[nodiscard]] int projectWidth() const;
    Q_INVOKABLE void setProjectWidth(int w);
    [[nodiscard]] int projectHeight() const;
    Q_INVOKABLE void setProjectHeight(int h);
    [[nodiscard]] double projectFps() const;
    Q_INVOKABLE void setProjectFps(double fps);
    [[nodiscard]] int projectBitrateMbps() const;
    Q_INVOKABLE void setProjectBitrateMbps(int mbps);

    [[nodiscard]] QString previewQuality() const { return m_previewQuality; }
    Q_INVOKABLE void setPreviewQuality(const QString& q);

    [[nodiscard]] int ramCacheUsedMb() const;
    [[nodiscard]] int ramCacheLimitMb() const;
    Q_INVOKABLE void setRamCacheLimitMb(int mb);

    [[nodiscard]] double selectedClipFadeIn() const;
    Q_INVOKABLE void setSelectedClipFadeIn(double sec);
    [[nodiscard]] double selectedClipFadeOut() const;
    Q_INVOKABLE void setSelectedClipFadeOut(double sec);

    [[nodiscard]] double previewVolume() const;
    Q_INVOKABLE void setPreviewVolume(double vol);
    [[nodiscard]] bool isMuted() const;
    Q_INVOKABLE void setIsMuted(bool muted);

    [[nodiscard]] bool isSelectedClipText() const;
    [[nodiscard]] QString selectedClipTextContent() const;
    Q_INVOKABLE void setSelectedClipTextContent(const QString& txt);
    [[nodiscard]] int selectedClipTextFontSize() const;
    Q_INVOKABLE void setSelectedClipTextFontSize(int size);
    [[nodiscard]] QString selectedClipTextFontFamily() const;
    Q_INVOKABLE void setSelectedClipTextFontFamily(const QString& family);
    [[nodiscard]] int selectedClipTextInAnimation() const;
    Q_INVOKABLE void setSelectedClipTextInAnimation(int anim);
    [[nodiscard]] int selectedClipTextOutAnimation() const;
    Q_INVOKABLE void setSelectedClipTextOutAnimation(int anim);
    [[nodiscard]] QStringList availableFontFamilies() const;
    [[nodiscard]] QString autosaveStatus() const { return m_autosaveStatus; }
    [[nodiscard]] bool autosaveRecoveryAvailable() const { return m_autosaveRecoveryAvailable; }

    Q_INVOKABLE void newProject();
    Q_INVOKABLE void importMedia(const QString& fileUrlOrPath);
    Q_INVOKABLE void addClip(const QString& assetId, int trackIndex, double startSeconds);
    Q_INVOKABLE void splitAtPlayhead();
    Q_INVOKABLE void splitClipAtTime(const QString& clipId, double seconds);
    Q_INVOKABLE void deleteSelectedClip();
    Q_INVOKABLE void selectClip(const QString& clipId);
    Q_INVOKABLE void updateClipProperty(const QString& clipId, const QString& prop, double val);

    Q_INVOKABLE void applyProjectSettings(int width, int height, double fps, int bitrateMbps, bool saveAsDefault);
    Q_INVOKABLE void loadDefaultProjectSettings();

    Q_INVOKABLE void beginFadeEdit(const QString& clipId, bool fadeIn);
    Q_INVOKABLE void previewFadeEdit(double seconds);
    Q_INVOKABLE void finishFadeEdit(bool cancel = false);
    Q_INVOKABLE QVariantList previewTextItems(double width, double height) const;
    Q_INVOKABLE bool beginTextTransform(const QString& clipId);
    Q_INVOKABLE void previewTextTransform(double x, double y, double scale);
    Q_INVOKABLE void finishTextTransform(bool cancel = false);
    Q_INVOKABLE void setClipFadeIn(const QString& clipId, double seconds);
    Q_INVOKABLE void setClipFadeOut(const QString& clipId, double seconds);
    Q_INVOKABLE void setCrossDissolve(const QString& clipId, double seconds);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void moveClip(const QString& clipId, double newStartSeconds);
    Q_INVOKABLE void moveClipToTrack(const QString& clipId, double newStartSeconds, int targetTrackIndex);
    Q_INVOKABLE void trimClipStart(const QString& clipId, double newStartSeconds);
    Q_INVOKABLE void trimClipEnd(const QString& clipId, double newDurationSeconds);
    Q_INVOKABLE QVariantMap snapClipMove(double candidateStartSec, double durationSec, const QString& clipId, double pixelsPerSecond);
    Q_INVOKABLE QVariantMap snapTrimLeft(double candidateStartSec, double originalEndSec, const QString& clipId, double pixelsPerSecond);
    Q_INVOKABLE QVariantMap snapTrimRight(double candidateEndSec, double originalStartSec, const QString& clipId, double pixelsPerSecond);
    Q_INVOKABLE QVariantMap snapPlayhead(double candidateSec, double pixelsPerSecond);
    Q_INVOKABLE void addTextClip(const QString& text = "TÍTULO DE TEXTO", double durationSec = 5.0);
    Q_INVOKABLE void addTextClipAtTime(const QString& text, double durationSec, double startSeconds,
                                       int trackIndex = -1);
    Q_INVOKABLE void updateClipText(const QString& clipId, const QString& text);
    Q_INVOKABLE void updateClipTextFontSize(const QString& clipId, int size);
    Q_INVOKABLE void updateClipTextFontFamily(const QString& clipId, const QString& family);
    Q_INVOKABLE void updateClipTextColor(const QString& clipId, const QString& color);
    Q_INVOKABLE void updateClipTextInAnimation(const QString& clipId, int anim);
    Q_INVOKABLE void updateClipTextOutAnimation(const QString& clipId, int anim);
    Q_INVOKABLE void clearRamCache();
    Q_INVOKABLE void toggleTrackMute(int trackIndex);
    Q_INVOKABLE void toggleTrackLock(int trackIndex);
     
    Q_INVOKABLE void duplicateSelectedClip();
    Q_INVOKABLE void unlinkSelectedClip();
    Q_INVOKABLE void rippleDeleteSelectedClip();
    Q_INVOKABLE void copySelectedClip();
    Q_INVOKABLE void pasteClipAtPlayhead();
    Q_INVOKABLE void addVideoTrack();
    Q_INVOKABLE void addAudioTrack();
    Q_INVOKABLE void removeTrack(int trackIndex);
    Q_INVOKABLE void moveTrack(int fromIndex, int toIndex);
    Q_INVOKABLE void cancelExport();
     
    Q_INVOKABLE QString toLocalPath(const QUrl& url) const;
    Q_INVOKABLE int firstAvailableTrackIndex(bool videoTrack) const;

    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void togglePlay();
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void stepFrame(int frameDelta);

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void saveProject(const QString& fileUrlOrPath);
    Q_INVOKABLE void saveCurrentProject();
    Q_INVOKABLE void loadProject(const QString& fileUrlOrPath);
    Q_INVOKABLE void recoverAutosave();
    Q_INVOKABLE void discardAutosaveRecovery();

    Q_INVOKABLE void startExport(const QString& outUrlOrPath, int width, int height, double fps, int bitrateMbps, bool useHardware);
    Q_INVOKABLE void startExportWithOptions(const QString& outUrlOrPath, int width, int height, double fps,
                                            int bitrateMbps, const QString& videoCodec, const QString& encoderPreference,
                                            int audioBitrateKbps = 192, int audioSampleRate = 48000, int audioChannels = 2);

signals:
    void projectChanged();
    void projectPathChanged();
    void unsavedChangesChanged();
    void projectSaved();
    void assetsChanged();
    void audioWaveformsChanged();
    void mediaThumbnailsChanged();
    void timelineChanged();
    void positionChanged();
    void playingChanged();
    void playbackBufferingChanged();
    void historyChanged();
    void previewFrameChanged();
    void frameUpdated(const QImage& frame);
    void sceneUpdated(const editor::app::PreviewScene& scene);
    void gpuPreviewChanged();
    void selectionChanged();
    void exportProgressChanged();
    void exportFinished(bool success, const QString& message);
    void projectSettingsChanged();
    void previewQualityChanged();
    void ramCacheChanged();
    void selectedClipFadeChanged();
    void previewVolumeChanged();
    void mutedChanged();
    void autosaveChanged();
    void autosaveRecoveryChanged();
    void statusMessageChanged();
    void themeModeChanged();
    void ioBusyChanged();
    void backgroundStatusChanged();
    void preparedPreviewRangesChanged();

private:
    void finishExport(bool success, const QString& message, const QString& outputPath = {});
    void updateExportProgress(int64_t framesDone, int64_t totalFrames);

private slots:
    void onPlaybackTimerTick();
    void onFrameReady(QImage frame, quint64 gen, double tSecs);
    void onFramesReady(const QVariantMap& frames, quint64 gen, double tSecs);
    void onRamCacheUpdated(int usedMb, int limitMb);
    void performAutosave();

private:
    void refreshModelLists(bool invalidatePlayback = true);
    void requestAudioWaveforms();
    void clearAudioWaveforms();
    void requestFrameDecode(bool needsSeek = true);
     
     
    void updateAudioPlayback(bool forceRestart = false);
    QString cleanUrl(const QString& pathOrUrl) const;
    void setStatusMessage(const QString& msg);
    void pushUndoSnapshot(const timeline::Project& beforeState, const std::string& desc,
                          const std::string& mergeKey = {});
    void moveClipGroup(const QString& clipId, double newStartSeconds, int targetTrackIndex);
    bool selectedGroupIds(std::vector<std::string>& ids);
    void runPendingSave();
    void discardRecoveryAfterSave(const QString& savedPath);
    void revalidateSelection();
    [[nodiscard]] QSize previewCanvasSize(int divisor) const;
    void restoreProjectState(const timeline::Project& state);
    void markProjectDirty(bool tracked = false);
    void markHistoryClean();
    void refreshDirtyFromHistory();
    void setLastProjectPath(const QString& path);
    void detectAutosaveRecovery();
    bool loadProjectFile(const QString& fileUrlOrPath, const QString& projectPath, bool isRecovery);
    bool adoptProject(timeline::Project project, const QString& path, const QString& recoveryPath, bool recovery);
    void acceptImportedAsset(timeline::MediaAsset asset);
    void scheduleMediaDerivatives(const timeline::MediaAsset& asset, bool force = false);
    void startNextProxy();
    void resetBackgroundWork();
    void performAutosaveAsync();
    void publishPreviewComposition(const QVariantMap& frames, const core::RationalTime& time, QSize size);
    void invalidatePreparedClip(const QString& clipId);
    void validatePreparedRanges();
    void startNextPreparedRange();
    void synchronizePreparedRanges();
    void discoverPreparedRanges();
    void updatePreviewMemoryBudget();
    void rebuildLegacyTrackList();
    void editTextClip(const QString& clipId,const char* description,const std::function<void(timeline::ClipInstance&)>& edit);
    QString unsavedAutosavePath() const;
    QString legacyUnsavedAutosavePath() const;
    void removeAutosaveFile(const QString& path);
     
     
    bool splitClipPair(size_t trackIndex, const std::string& clipId,
                       const core::RationalTime& splitTime);
     
    void clearDanglingLinks();

    std::optional<timeline::Project> m_fadeBefore;
    std::optional<timeline::Project> m_textTransformBefore;
    QString m_textTransformId;
    bool m_textTransformChanged{false};
    QImage m_textTransformBackground;
    QString m_fadeClipId;
    bool m_fadeIn = true;
    bool m_fadeChanged = false;
    timeline::Project m_project;
    core::UndoStack m_undoStack;
    core::RationalTime m_currentTime{0, core::Rational(1, 30)};
    bool m_isPlaying{false};
    bool m_prioritizePreviewFluency{false};
    bool m_gpuPreviewEnabled{false};
    bool m_presentationFeedback{false},m_presentationActive{true},m_presentationPending{false},m_resumeWhenVisible{false};
    quint64 m_previewSerial{0},m_waitingSerial{0},m_lastAcknowledgedSerial{0},m_actuallyPresented{0};
    QElapsedTimer m_presentationWait;
    double m_lastDecodedTime{-1};
    double m_cachedDurationSeconds{0};
    QElapsedTimer m_playRequestClock;
    double m_lastStartupMs{0};
    std::atomic<int64_t> m_tickPeriodNs{16666667};
    std::atomic<bool> m_seekPending{false};
     
     
     
    void pollPlaybackPreparation();
    void enterPlaybackBuffering();
    void presentBufferedFrame(const QVariantMap& frames, double time);
    void startPlaybackClock();
    void stopPlaybackClock();
    void playbackTickLoop();
    std::thread m_tickThread;
    std::atomic<bool> m_tickRun{false};
    std::atomic<bool> m_tickScheduled{false};
    std::atomic<int> m_tickIntervalMs{16};
    QElapsedTimer m_playbackClock;
    double m_playbackStartSec{0.0};
    std::string m_lastRenderedClipId;
    QString m_lastPreviewLayerSignature;

    QString m_selectedClipId;
    QString m_selectedLinkedClipId;
    QVariantMap m_selectedClipProps;
    mutable QStringList m_availableFontFamilies;
    mutable bool m_availableFontsLoaded{false};
    QVariantList m_assetsList;
    QVariantMap m_audioWaveforms;
    int m_audioWaveformRevision{0};
    QVariantList m_tracksList;
    bool m_legacyTracksDirty{true};
    quint64 m_timelineRevision{0};
    bool m_hasTextClips{false};
    QElapsedTimer m_ramPollClock;
    std::vector<timeline::MediaAsset> m_assetMetadataSnapshot;
    void requestCurrentMediaDerivatives();
    TimelineTrackModel m_timelineModel;
    QString m_previewFrameUrl{"image://preview/frame?0"};
    int64_t m_previewCounter{0};
     
     
    quint64 m_frameGen{0};
    bool m_playbackBuffering{false};
    bool m_preparationAudioRequested{false};
    bool m_preparationAudioExpected{false};
    double m_playbackBufferProgress{0};
    QTimer m_playbackPreparationTimer;
    QElapsedTimer m_preparationElapsed;
    QVariantMap m_lastBufferedFrames;
    bool m_hasBufferedFrame{false};

    VideoFrameProvider* m_frameProvider{nullptr};

    QThread*           m_decodeThread{nullptr};
    FrameDecodeWorker* m_decodeWorker{nullptr};
    AudioWaveformWorker* m_audioWaveformWorker{nullptr};

     
     
    QThread*           m_exportThread{nullptr};

    std::unique_ptr<media::AudioPlayer> m_audioPlayer;
    std::string m_currentPlayingAudioFile;
    std::string m_currentPlayingAudioClipId;

    QString m_previewQuality{"full"};
    int m_ramUsedMb{0};
    int m_ramLimitMb{512};

    bool    m_isExporting{false};
    bool    m_shutdown{false};
    double  m_exportProgress{0.0};
    QString m_exportStatus;
    bool m_exportCanRetryOnCpu{false};
    QElapsedTimer m_exportClock;
    double m_exportElapsedSeconds{0.0};
    double m_exportRemainingSeconds{-1.0};
    double m_exportFramesPerSecond{0.0};
    int64_t m_exportRateFrames{-1};
    double m_exportRateSeconds{0.0};
    QString m_exportedFilePath;
    std::atomic<bool> m_exportCancel{false};

    QTimer m_autosaveTimer;
    QString m_lastProjectPath;
    QString m_autosaveRecoveryPath;
    QString m_pendingSavePath;
    std::optional<timeline::Project> m_propertyGestureBefore;
    std::string m_propertyGestureDescription;
    quint64 m_cleanHistorySerial{0};
    bool m_untrackedChanges{false};
    QString m_autosaveRecoveryProjectPath;
    QString m_autosaveStatus{"Autosave pronto."};
     
    QString m_statusMessage;
    QString m_themeMode{QStringLiteral("dark")};
    bool m_projectDirty{false};
    bool m_autosavePending{false};
    bool m_autosaveRecoveryAvailable{false};
    QThreadPool m_ioPool, m_proxyPool, m_savePool, m_thumbnailPool, m_compositePool;
    struct CpuCompositeJob { QVariantMap frames; core::RationalTime time; QSize size; };
    bool m_cpuCompositeInFlight{false};
    std::optional<CpuCompositeJob> m_pendingCpuComposite;
    void startCpuComposite(CpuCompositeJob job);
    quint64 m_documentEpoch{0}, m_projectRevision{0};
    int m_ioJobs{0};
    bool m_saveInFlight{false}, m_proxyInFlight{false};
    bool m_automaticMediaJobs{true};
    QString m_backgroundStatus;
    QStringList m_proxyQueue;
    QHash<QString,QString> m_proxyPaths, m_thumbnails;
    QVariantMap m_thumbnailUrls;
    std::shared_ptr<std::atomic_bool> m_thumbnailCancellation{std::make_shared<std::atomic_bool>(false)};
    QHash<QString,QList<QVariantList>> m_waveformLevels;
    std::shared_ptr<std::atomic_bool> m_proxyCancellation{std::make_shared<std::atomic_bool>(false)};
    std::atomic_bool m_backgroundPaused{false};
    QTimer m_proxyTimer;
    QTimer m_idlePrefetchTimer;
    QTimer m_audioPrefetchTimer;
    QTimer m_resourceTimer;
    struct RangeRequest { double start, end; bool disk; };
    std::optional<RangeRequest> m_pendingRange;
    std::vector<PreparedPreviewRange> m_preparedRanges;
    bool m_rangeInFlight{false};
    qint64 m_rangeReservation{0};
    std::shared_ptr<std::atomic_bool> m_rangeCancellation{std::make_shared<std::atomic_bool>(false)};
    QString m_activeProxySource;

    std::optional<timeline::ClipInstance> m_clipboard;
    QString m_clipboardTrackType{"video"};
    std::string m_clipboardTrackId;
    std::optional<timeline::ClipInstance> m_clipboardLinked;
    QString m_clipboardLinkedTrackType{"audio"};
    std::string m_clipboardLinkedTrackId;
};

}
