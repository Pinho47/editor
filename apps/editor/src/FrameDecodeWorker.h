// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QSet>
#include <QObject>
#include <QThread>
#include <QImage>
#include <QMutex>
#include <QMutexLocker>
#include <QSize>
#include <QWaitCondition>
#include <QString>
#include <QVariantMap>
#include <memory>
#include <atomic>
#include <map>
#include <list>
#include <deque>
#include <set>
#include <vector>
#include <cstdint>

#include "media/DecodeSession.h"
#include "timeline/Project.h"
#include "core/RationalTime.h"
#include "PreviewScene.h"
#include "PreparedPreview.h"

namespace editor::app {

struct PrefetchFrame {
    int64_t frameIndex{0};
    core::RationalTime pts;
    QImage image;
};

struct FrameLayerRequest {
    QString clipId;
    QString filePath;
    core::RationalTime sourceTime;
    double sourceFps{30.0};
    int sourceWidth{0};
    int sourceHeight{0};
};

class FrameDecodeWorker : public QObject {
    Q_OBJECT

public:
    explicit FrameDecodeWorker(QObject* parent = nullptr);
    ~FrameDecodeWorker() override;

     
     
    void requestFrame(const QString& filePath, core::RationalTime seekTime, bool needsSeek, int w, int h,
                      quint64 gen, double timelineSec = 0.0, double fps = 30.0);
    void requestFrames(const std::vector<FrameLayerRequest>& layers, bool needsSeek, int w, int h,
                       quint64 gen, double timelineSec = 0.0, double fps = 30.0);
    void setPlaying(bool playing);
    void stop();

    bool tryGetCachedOrPrefetchedFrame(const QString& filePath, core::RationalTime time, int w, int h, QImage& outImg);
    bool tryGetNearestCachedFrame(const QString& filePath, core::RationalTime time, int w, int h,
                                  double maxDistanceSeconds, QImage& outImg, bool& exact);
    void clearPrefetch();
    void preparePlayback(const timeline::Project& project, double start, int w, int h);
    void cancelPlaybackBuffer();
    void suspendPlaybackBuffer();
    void updatePlaybackProject(const timeline::Project& project);
    bool playbackAtEnd() const { QMutexLocker lock(&m_playbackMutex); return m_bufferEof && m_playbackFrames.empty(); }
    bool playbackProducerActive() const { return m_streaming.load(); }
    void setAllowFrameDrop(bool enabled) { m_allowFrameDrop.store(enabled); }
    QVariantMap playbackStatistics() const;
    void setProxyPaths(const QHash<QString,QString>& paths);
    QString previewSourceFile(const QString& source, int w, int h);
    void setMemoryPressure(bool pressure);
    void setPreparedRanges(const std::vector<PreparedPreviewRange>& ranges);
    bool tryGetPreparedRamFrame(double time,int width,int height,PreparedPreviewFrame& frame) const;
    bool hasPreparedRanges() const { return m_hasPreparedRanges.load(); }
    void setNativePreviewEnabled(bool enabled) {
        m_nativeEnabled.store(enabled);
        m_resetDecoders.store(true);
        cancelPlaybackBuffer();
        QMutexLocker lock(&m_mutex);
        m_waitCond.wakeOne();
    }
    bool playbackBufferReady() const;
    double playbackBufferProgress() const;
    QString playbackBufferError() const;
    bool takePlaybackFrame(double target, QVariantMap& frames, double& time, bool& needsBuffering);


    void setRamLimitMb(int mb);
    [[nodiscard]] int ramUsedMb() const;
    [[nodiscard]] int ramLimitMb() const;
    void clearRamCache();

public slots:
    void run();

signals:
    void frameReady(QImage frame, quint64 gen, double tSecs);
    void framesReady(QVariantMap frames, quint64 gen, double tSecs);
    void ramCacheUpdated(int usedMb, int limitMb);

private:
    struct BufferedFrame { double time; QVariantMap frames; };
    mutable QMutex m_playbackMutex;
    QWaitCondition m_playbackCond;
    std::shared_ptr<timeline::Project> m_playbackProject;
    std::deque<BufferedFrame> m_playbackFrames;
    std::atomic<bool> m_streaming{false};
    std::atomic<quint64> m_bufferEpoch{0};
    quint64 m_producerEpoch{0};
    bool m_producingBuffered{false};
    double m_bufferStart{0};
    int64_t m_bufferIndex{0};
    int m_bufferW{0}, m_bufferH{0}, m_bufferCapacity{1}, m_bufferTarget{1};
    bool m_bufferEof{false};
    QByteArray m_bufferSignature;
    std::atomic<bool> m_allowFrameDrop{false};
    std::atomic<bool> m_nativeEnabled{false};
    std::atomic<bool> m_resetDecoders{false};
    QSet<QString> m_softwareFallbackFiles;
    std::atomic<bool> m_memoryPressure{false};
    mutable QMutex m_preparedMutex;
    std::vector<PreparedPreviewRange> m_preparedRanges;
    std::atomic<bool> m_hasPreparedRanges{false};
    std::atomic<quint64> m_preparedHits{0};
    bool decodePreparedFrame(double time,int width,int height,QVariantMap& frames);
    struct NativeLayerState;
    std::map<std::string,std::shared_ptr<NativeLayerState>> m_nativeDecoders;
    uint64_t m_nativeDecoderClock{0};
    void evictNativeDecoders(const std::set<std::string>& activeKeys, size_t maxTotal = 3);
    quint64 m_framesProduced{0}, m_framesTaken{0}, m_framesDropped{0}, m_bufferResumes{0};
    double m_meanDecodeMs{0};
    qint64 m_bufferRamBytes{0}, m_bufferGpuBytes{0};
    QString m_bufferError;
    QString m_lastDecodeError;
    QMutex m_proxyMutex;
    QHash<QString,QString> m_proxyPaths;
    QHash<QString,QSize> m_proxySizes;
    bool producePlaybackFrame();
    QMutex          m_mutex;
    QWaitCondition  m_waitCond;
    QString         m_pendingFile;
    core::RationalTime m_pendingTime{0, core::Rational(1, 30)};
    bool            m_pendingSeek{false};
    quint64         m_pendingGen{0};
    int             m_pendingW{1280}, m_pendingH{720};
    double          m_pendingTimelineSec{0.0};
    double          m_pendingFps{30.0};
    bool            m_hasPending{false};
    bool            m_pendingLayerBatch{false};
    std::vector<FrameLayerRequest> m_pendingLayers;
    quint64         m_prefetchEpoch{0};
    std::atomic<bool> m_isPlaying{false};
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_forceNextSeek{false};

    std::unique_ptr<media::DecodeSession> m_decoder;
    std::string m_currentFile;

    struct LayerDecoderState {
        std::unique_ptr<media::DecodeSession> decoder;
        std::string filePath;
        QImage lastFrame;
        int lastFrameWidth{0};
        int lastFrameHeight{0};
        core::RationalTime lastPts{0, core::Rational(1, 1000)};
        uint64_t lastUsed{0};
        bool hasLastFrame{false};
    };
    std::map<std::string, LayerDecoderState> m_layerDecoders;
    uint64_t m_layerDecoderClock{0};

    mutable QMutex            m_prefetchMutex;
    std::deque<PrefetchFrame> m_prefetchQueue;
    static constexpr size_t   PREFETCH_CAPACITY = 12;

    mutable QMutex m_cacheMutex;
    int64_t m_ramLimitBytes{512LL * 1024LL * 1024LL};
    int64_t m_ramUsedBytes{0};
    int     m_lastEmittedMb{-1};
    std::list<std::pair<QString, QImage>> m_lruList;
    std::map<QString, std::list<std::pair<QString, QImage>>::iterator> m_cacheMap;

    void insertCache(const QString& key, const QImage& img);
    void cacheDecodedPreviewFrame(const QString& filePath, const core::RationalTime& pts,
                                  int width, int height, const uint8_t* rgba, int linesize);
    bool lookupCache(const QString& key, QImage& outImg);
    bool lookupNearestCache(const QString& filePath, int64_t targetMs, int w, int h,
                            int64_t maxDistanceMs, QImage& outImg, bool& exact);
    bool hasPendingSeekRequest();
    bool shouldSupersedeRequest(quint64 generation);
    bool decodeLayerFrame(const FrameLayerRequest& request, bool needsSeek,
                          int w, int h, QImage& outImg);
    bool decodePreviewLayer(const FrameLayerRequest& request, bool seek, int w, int h, QVariant& result,
                            const std::set<std::string>* activeKeys = nullptr);
};

}
