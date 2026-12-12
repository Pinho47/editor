// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "FrameDecodeWorker.h"
#include "TimelineCompositor.h"
#include "media/MediaProbe.h"
#include <QMutexLocker>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
#include <QCryptographicHash>
#include <QDataStream>
#include <QIODevice>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QDebug>
#include <QSet>
#include <optional>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

namespace editor::app {
namespace {
qint64 frameRamBytes(const QVariant& value) {
    if(value.metaType()==QMetaType::fromType<PreparedPreviewFrame>()) return value.value<PreparedPreviewFrame>().image.sizeInBytes();
    return value.value<QImage>().sizeInBytes();
}
qint64 frameGpuBytes(const QVariant& value) {
    if(value.metaType()==QMetaType::fromType<PreparedPreviewFrame>()) return value.value<PreparedPreviewFrame>().native.bytes;
    if(value.metaType()==QMetaType::fromType<NativePreviewFrame>()) return value.value<NativePreviewFrame>().bytes;
    return 0;
}
}
struct FrameDecodeWorker::NativeLayerState {
    media::DecodeSession decoder;
    AVFrame* current{av_frame_alloc()}, *next{av_frame_alloc()};
    double currentSeconds{0}, nextSeconds{0}; bool haveCurrent{false}, haveNext{false}, eof{false}, unsupported{false};
    QString file;
    NativePreviewFrame retainedCurrent;
    uint64_t lastUsed{0};
    ~NativeLayerState() { retainedCurrent = {}; av_frame_free(&current); av_frame_free(&next); }
};

FrameDecodeWorker::FrameDecodeWorker(QObject* parent) : QObject(parent) {}

FrameDecodeWorker::~FrameDecodeWorker() {
    stop();
    clearRamCache();
    m_nativeDecoders.clear();
    releaseNativePreviewTexturePool();
}

void FrameDecodeWorker::requestFrame(const QString& filePath, core::RationalTime seekTime, bool needsSeek, int w, int h, quint64 gen, double timelineSec, double fps) {
    suspendPlaybackBuffer();
    if (needsSeek) {
        QMutexLocker lk(&m_prefetchMutex);
        m_prefetchQueue.clear();
    }
    {
        QMutexLocker lk(&m_mutex);
        m_pendingFile   = filePath;
        m_pendingTime   = seekTime;
        m_pendingSeek   = m_pendingSeek || needsSeek;
        m_pendingW      = w;
        m_pendingH      = h;
        m_pendingGen    = gen;
        m_pendingTimelineSec = timelineSec;
        m_pendingFps    = fps;
        m_hasPending    = true;
        m_pendingLayerBatch = false;
        m_pendingLayers.clear();
         
         
        if (needsSeek) ++m_prefetchEpoch;
        m_waitCond.wakeOne();
    }
}

void FrameDecodeWorker::requestFrames(const std::vector<FrameLayerRequest>& layers,
                                     bool needsSeek, int w, int h, quint64 gen,
                                     double timelineSec, double fps) {
    suspendPlaybackBuffer();
    if (needsSeek) {
        QMutexLocker lk(&m_prefetchMutex);
        m_prefetchQueue.clear();
    }
    {
        QMutexLocker lk(&m_mutex);
        m_pendingLayers = layers;
        m_pendingLayerBatch = true;
        m_pendingSeek = m_pendingSeek || needsSeek;
        m_pendingW = w;
        m_pendingH = h;
        m_pendingGen = gen;
        m_pendingTimelineSec = timelineSec;
        m_pendingFps = fps;
        m_pendingFile.clear();
        m_currentFile.clear();
        m_hasPending = true;
        if (needsSeek) ++m_prefetchEpoch;
        m_waitCond.wakeOne();
    }
}

void FrameDecodeWorker::setPlaying(bool playing) {
    m_isPlaying.store(playing);
    if (playing) {
        QMutexLocker lk(&m_mutex);
        m_waitCond.wakeOne();
    }
}

void FrameDecodeWorker::stop() {
    m_stop = true;
    {
        QMutexLocker playbackLock(&m_playbackMutex);
        m_playbackCond.wakeAll();
    }
    QMutexLocker lk(&m_mutex);
    m_waitCond.wakeAll();
}

void FrameDecodeWorker::evictNativeDecoders(const std::set<std::string>& activeKeys, size_t maxTotal) {
    while (m_nativeDecoders.size() > maxTotal) {
        auto oldest = m_nativeDecoders.end();
        for (auto it = m_nativeDecoders.begin(); it != m_nativeDecoders.end(); ++it) {
            if (activeKeys.contains(it->first)) continue;
            const uint64_t used = it->second ? it->second->lastUsed : 0;
            const uint64_t oldestUsed = (oldest != m_nativeDecoders.end() && oldest->second) ? oldest->second->lastUsed : 0;
            if (oldest == m_nativeDecoders.end() || used < oldestUsed) {
                oldest = it;
            }
        }
        if (oldest == m_nativeDecoders.end()) break;
        m_nativeDecoders.erase(oldest);
    }
}

void FrameDecodeWorker::clearPrefetch() {
    QMutexLocker lk(&m_prefetchMutex);
    m_prefetchQueue.clear();
}

bool FrameDecodeWorker::tryGetCachedOrPrefetchedFrame(const QString& filePath, core::RationalTime time, int w, int h, QImage& outImg) {
    {
         
         
         
        QMutexLocker lk(&m_mutex);
        QMutexLocker pLk(&m_prefetchMutex);
        if (!m_prefetchQueue.empty() && m_currentFile == filePath.toStdString()) {
            if (m_prefetchQueue.front().image.size() != QSize(w, h)) {
                m_prefetchQueue.clear();
            }

            double targetSec = time.toSeconds();

            while (!m_prefetchQueue.empty()) {
                double frontPts = m_prefetchQueue.front().pts.toSeconds();
                if (frontPts < targetSec - 0.05 && m_prefetchQueue.size() > 1) {
                    m_prefetchQueue.pop_front();
                } else {
                    break;
                }
            }

            if (!m_prefetchQueue.empty()) {
                double frontPts = m_prefetchQueue.front().pts.toSeconds();
                double diff = std::abs(targetSec - frontPts);
                if (diff <= 0.15) {
                    outImg = m_prefetchQueue.front().image;
                    m_prefetchQueue.pop_front();
                    m_waitCond.wakeOne();
                    return true;
                } else if (frontPts < targetSec - 0.20) {
                    m_prefetchQueue.clear();
                }
            }
        }
    }

     
     
    int64_t msTicks = time.rescaledTo(core::Rational(1, 1000)).ticks();
    QString cacheKey = QString("%1#%2#%3x%4").arg(filePath).arg(msTicks).arg(w).arg(h);
    if (lookupCache(cacheKey, outImg)) {
        return true;
    }

    return false;
}

bool FrameDecodeWorker::tryGetNearestCachedFrame(const QString& filePath, core::RationalTime time,
                                                 int w, int h, double maxDistanceSeconds,
                                                 QImage& outImg, bool& exact) {
    const int64_t targetMs = time.rescaledTo(core::Rational(1, 1000)).ticks();
    const int64_t maxDistanceMs = static_cast<int64_t>(std::max(0.0, maxDistanceSeconds) * 1000.0);
    if (!lookupNearestCache(filePath, targetMs, w, h, maxDistanceMs, outImg, exact)) return false;

     
     
    m_forceNextSeek.store(true);
    return true;
}

void FrameDecodeWorker::setRamLimitMb(int mb) {
    cancelPlaybackBuffer();
    QMutexLocker lk(&m_cacheMutex);
    m_ramLimitBytes = static_cast<int64_t>(std::max(64, mb)) * 1024LL * 1024LL;
    while (m_ramUsedBytes > m_ramLimitBytes && !m_lruList.empty()) {
        auto last = m_lruList.back();
        m_ramUsedBytes -= static_cast<int64_t>(last.second.sizeInBytes());
        m_cacheMap.erase(last.first);
        m_lruList.pop_back();
    }
    m_lastEmittedMb = static_cast<int>(m_ramUsedBytes / (1024 * 1024));
    emit ramCacheUpdated(m_lastEmittedMb,
                         static_cast<int>(m_ramLimitBytes / (1024 * 1024)));
}

bool FrameDecodeWorker::tryGetPreparedRamFrame(double time,int width,int height,PreparedPreviewFrame& output) const {
    QMutexLocker lock(&m_preparedMutex);
    for(auto it=m_preparedRanges.crbegin();it!=m_preparedRanges.crend();++it) {
        if(!it->images || it->size!=QSize(width,height) || time<it->start() || time>=it->end()) continue;
        const auto index=static_cast<int64_t>(std::floor(time*it->fps.toDouble()+.000001))-it->firstFrame;
        if(index<0 || index>=static_cast<int64_t>(it->images->size())) continue;
        output.key=it->key; output.image=(*it->images)[index]; return true;
    }
    return false;
}
bool FrameDecodeWorker::decodePreparedFrame(double time,int width,int height,QVariantMap& frames) {
    PreparedPreviewFrame output;
    if(tryGetPreparedRamFrame(time,width,height,output)) {
        frames["__editor_composed"]=QVariant::fromValue(output); ++m_preparedHits; return true;
    }
    std::optional<PreparedPreviewRange> range;
    { QMutexLocker lock(&m_preparedMutex);
      for(auto it=m_preparedRanges.crbegin();it!=m_preparedRanges.crend();++it)
          if(!it->file.isEmpty() && it->size==QSize(width,height) && time>=it->start() && time<it->end() && QFileInfo::exists(it->file)) { range=*it; break; }
    }
    if(!range) return false;
    FrameLayerRequest request; request.clipId="prepared:"+range->key; request.filePath=range->file;
    request.sourceTime=core::RationalTime::fromSeconds(time-range->start(),range->fps.inverted());
    request.sourceWidth=width; request.sourceHeight=height; request.sourceFps=range->fps.toDouble();
    QVariant frame;
    const std::set<std::string> activeKeys{request.clipId.toStdString()};
    if(!decodePreviewLayer(request,false,width,height,frame,&activeKeys)) return false;
    output.key=range->key;
    if(frame.metaType()==QMetaType::fromType<NativePreviewFrame>()) output.native=frame.value<NativePreviewFrame>();
    else output.image=frame.value<QImage>();
    frames["__editor_composed"]=QVariant::fromValue(output); ++m_preparedHits; return true;
}
void FrameDecodeWorker::setPreparedRanges(const std::vector<PreparedPreviewRange>& ranges) {
    QSet<QString> keys; for(const auto& range:ranges) keys.insert(range.key);
    { QMutexLocker lock(&m_preparedMutex); m_preparedRanges=ranges; m_hasPreparedRanges.store(!ranges.empty()); }
    QMutexLocker playback(&m_playbackMutex);
    for(auto it=m_playbackFrames.begin();it!=m_playbackFrames.end();++it) {
        const auto value=it->frames.value("__editor_composed");
        if(value.metaType()!=QMetaType::fromType<PreparedPreviewFrame>() || keys.contains(value.value<PreparedPreviewFrame>().key)) continue;
        const double fps=m_playbackProject?m_playbackProject->activeSequence().fps.toDouble():30;
        m_bufferIndex=static_cast<int64_t>(std::llround((it->time-m_bufferStart)*fps));
        m_playbackFrames.erase(it,m_playbackFrames.end()); ++m_bufferEpoch; m_bufferEof=false;
        m_bufferRamBytes=m_bufferGpuBytes=0;
        for(const auto& queued:m_playbackFrames) for(auto frame=queued.frames.cbegin();frame!=queued.frames.cend();++frame) {
            m_bufferRamBytes+=frameRamBytes(frame.value()); m_bufferGpuBytes+=frameGpuBytes(frame.value());
        }
        break;
    }
}

int FrameDecodeWorker::ramUsedMb() const {
    QMutexLocker cacheLock(&m_cacheMutex);
    QMutexLocker playbackLock(&m_playbackMutex);
    return static_cast<int>((m_ramUsedBytes+m_bufferRamBytes) / (1024 * 1024));
}

int FrameDecodeWorker::ramLimitMb() const {
    QMutexLocker lk(&m_cacheMutex);
    return static_cast<int>(m_ramLimitBytes / (1024 * 1024));
}

void FrameDecodeWorker::clearRamCache() {
    cancelPlaybackBuffer();
    m_resetDecoders.store(true);
    int limitMb = 0;
    {
        QMutexLocker pLk(&m_prefetchMutex);
        m_prefetchQueue.clear();
    }
    {
        QMutexLocker lk(&m_mutex);
        m_waitCond.wakeOne();
    }
    {
        QMutexLocker lk(&m_cacheMutex);
        m_cacheMap.clear();
        m_lruList.clear();
        m_ramUsedBytes = 0;
        m_lastEmittedMb = 0;
        limitMb = static_cast<int>(m_ramLimitBytes / (1024 * 1024));
    }
    emit ramCacheUpdated(0, limitMb);
}

void FrameDecodeWorker::setProxyPaths(const QHash<QString,QString>& paths) {
    { QMutexLocker lock(&m_proxyMutex); if (m_proxyPaths == paths) return; m_proxyPaths = paths; m_proxySizes.clear(); }
    clearRamCache();
}

QString FrameDecodeWorker::previewSourceFile(const QString& source, int w, int h) {
    QString proxy;
    QSize size;
    {
        QMutexLocker lock(&m_proxyMutex);
        proxy = m_proxyPaths.value(source);
        if (proxy.isEmpty()) return source;
        size = m_proxySizes.value(source);
    }
    if (!size.isValid()) {
        media::MediaProbe probe;
        if (const auto measured = probe.probe(std::filesystem::path(proxy.toStdU16String())); measured) {
            if (const auto* video = measured.value().primaryVideo())
                size = QSize(video->width, video->height);
        }
        {
            QMutexLocker lock(&m_proxyMutex);
            const auto cached = m_proxySizes.constFind(source);
            if (cached != m_proxySizes.constEnd() && cached.value().isValid()) size = cached.value();
            else m_proxySizes.insert(source, size);
        }
        if (!size.isValid()) return source;
    }
    return size.width() >= w && size.height() >= h ? proxy : source;
}

bool FrameDecodeWorker::lookupCache(const QString& key, QImage& outImg) {
    QMutexLocker lk(&m_cacheMutex);
    auto it = m_cacheMap.find(key);
    if (it != m_cacheMap.end()) {
        m_lruList.splice(m_lruList.begin(), m_lruList, it->second);
        outImg = it->second->second;
        return true;
    }
    return false;
}

bool FrameDecodeWorker::lookupNearestCache(const QString& filePath, int64_t targetMs, int w, int h,
                                           int64_t maxDistanceMs, QImage& outImg, bool& exact) {
    QMutexLocker lk(&m_cacheMutex);
    const QString prefix = filePath + QLatin1Char('#');
    const QString suffix = QStringLiteral("#%1x%2").arg(w).arg(h);
    const QString exactKey = prefix + QString::number(targetMs) + suffix;
    auto exactIt = m_cacheMap.find(exactKey);
    if (exactIt != m_cacheMap.end()) {
        m_lruList.splice(m_lruList.begin(), m_lruList, exactIt->second);
        outImg = exactIt->second->second;
        exact = true;
        return true;
    }

    auto best = m_cacheMap.end();
    int64_t bestDistance = maxDistanceMs + 1;
    for (auto it = m_cacheMap.begin(); it != m_cacheMap.end(); ++it) {
        const QString& key = it->first;
        if (!key.startsWith(prefix) || !key.endsWith(suffix)) continue;
        const qsizetype timeLength = key.size() - prefix.size() - suffix.size();
        if (timeLength <= 0) continue;
        bool parsed = false;
        const int64_t frameMs = key.mid(prefix.size(), timeLength).toLongLong(&parsed);
        if (!parsed) continue;
        const int64_t distance = std::llabs(frameMs - targetMs);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = it;
            if (distance == 0) break;
        }
    }

    if (best == m_cacheMap.end() || bestDistance > maxDistanceMs) return false;
    m_lruList.splice(m_lruList.begin(), m_lruList, best->second);
    outImg = best->second->second;
    exact = bestDistance == 0;
    return true;
}

void FrameDecodeWorker::cacheDecodedPreviewFrame(const QString& filePath,
                                                 const core::RationalTime& pts,
                                                 int width, int height,
                                                 const uint8_t* rgba, int linesize) {
    if(m_producingBuffered) return;
    if (!rgba || width <= 0 || height <= 0 || linesize < width * 4) return;
    QImage image(width, height, QImage::Format_RGBA8888);
    if (image.isNull()) return;

    const size_t rowBytes = static_cast<size_t>(width) * 4;
    for (int row = 0; row < height; ++row) {
        std::memcpy(image.scanLine(row), rgba + static_cast<size_t>(row) * linesize, rowBytes);
    }
    const int64_t ptsMs = pts.rescaledTo(core::Rational(1, 1000)).ticks();
    insertCache(QStringLiteral("%1#%2#%3x%4").arg(filePath).arg(ptsMs).arg(width).arg(height), image);
}

bool FrameDecodeWorker::hasPendingSeekRequest() {
    if (m_stop.load() || (m_streaming.load() && !m_producingBuffered)
        || (m_producingBuffered && m_producerEpoch != m_bufferEpoch.load())) return true;
    QMutexLocker lk(&m_mutex);
    return m_hasPending && m_pendingSeek;
}

bool FrameDecodeWorker::shouldSupersedeRequest(quint64 generation) {
    if (m_stop.load()) return true;
    QMutexLocker lock(&m_mutex);
    return m_hasPending && (m_pendingSeek || m_pendingGen != generation || !m_isPlaying.load());
}

bool FrameDecodeWorker::decodeLayerFrame(const FrameLayerRequest& request,
                                         bool needsSeek, int w, int h,
                                         QImage& outImg) {
    if (request.clipId.isEmpty() || request.filePath.isEmpty()) return false;

    const QSize fit = TimelineCompositor::fitInside(request.sourceWidth, request.sourceHeight, w, h);
    w = fit.width();
    h = fit.height();

    const std::string decoderKey = request.clipId.toStdString();
    const QString actualPath = previewSourceFile(request.filePath, w, h);
    const std::string filePath = actualPath.toUtf8().toStdString();
    auto& state = m_layerDecoders[decoderKey];
    state.lastUsed = ++m_layerDecoderClock;

    if (state.filePath != filePath) {
        state = LayerDecoderState{};
        state.filePath = filePath;
    }

    const int64_t requestedMs = request.sourceTime.rescaledTo(core::Rational(1, 1000)).ticks();
    const bool isStillImage = timeline::isStillImagePath(filePath);
    const QString requestKey = QString("%1#%2#%3x%4")
                                   .arg(request.filePath).arg(isStillImage ? 0 : requestedMs).arg(w).arg(h);
    QImage cached;
    if (lookupCache(requestKey, cached)) {
        outImg = cached;


        return true;
    }

    if (isStillImage) {
        if(state.hasLastFrame && state.lastFrame.size()==QSize(w,h)) {
            outImg=state.lastFrame; return true;
        }
        QImage still = TimelineCompositor::loadStillImage(filePath, QSize(w, h));
        if (still.isNull()) return false;
        outImg = still;
        state.lastFrame=still; state.hasLastFrame=true;
        state.lastFrameWidth=w; state.lastFrameHeight=h;
        insertCache(requestKey, outImg);
        return true;
    }

    if (!state.decoder) {
        state.decoder = std::make_unique<media::DecodeSession>();
        if (!state.decoder->open(std::filesystem::path(actualPath.toStdU16String()),nullptr,false).isOk()) {
            state.decoder.reset();
            return false;
        }
        state.hasLastFrame = false;
    }

    const double targetSec = request.sourceTime.toSeconds();
    const double sourceFps = std::max(1.0, request.sourceFps);
    const double frameTolerance = 0.5 / sourceFps;
    if (state.hasLastFrame &&
        std::abs(state.lastPts.toSeconds() - targetSec) <= frameTolerance) {
        if (state.lastFrameWidth != w || state.lastFrameHeight != h) {
            QImage resized = state.lastFrame.scaled(
                w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            if (resized.isNull()) {
                state.hasLastFrame = false;
            } else {
                state.lastFrame = std::move(resized);
                state.lastFrameWidth = w;
                state.lastFrameHeight = h;
            }
        }
        if (state.hasLastFrame) {
            outImg = state.lastFrame;
            insertCache(requestKey, outImg);
            return true;
        }
    }

    QImage frame(w, h, QImage::Format_RGBA8888);
    core::RationalTime pts;
    bool ok = false;
    const double lastSec = state.lastPts.toSeconds();
    const bool playbackCatchUp = (m_isPlaying.load() || m_producingBuffered) && !needsSeek
        && state.hasLastFrame && targetSec > lastSec + frameTolerance;
    const bool shortForwardStep = needsSeek && state.hasLastFrame
        && targetSec >= lastSec - frameTolerance && targetSec - lastSec <= 0.75;
    const bool reposition = (needsSeek && !shortForwardStep) || !state.hasLastFrame
        || targetSec < lastSec - frameTolerance
        || (targetSec - lastSec > 0.75 && !playbackCatchUp);

    if (reposition) {
         
         
         
        state.hasLastFrame = false;
        auto result = state.decoder->seekToExactFrameDirect(
            request.sourceTime, w, h, frame.bits(),
            static_cast<int>(frame.bytesPerLine()), pts,
            [this] { return hasPendingSeekRequest(); },
            [this, &request](const core::RationalTime& samplePts, const uint8_t* rgba,
                             int width, int height, int linesize) {
                cacheDecodedPreviewFrame(request.filePath, samplePts, width, height, rgba, linesize);
            });
        ok = result.isOk() && result.value();
    } else {
         
         
         
        const int maxSequentialFrames = (playbackCatchUp || shortForwardStep)
            ? std::clamp(static_cast<int>(std::ceil((targetSec - lastSec) * sourceFps)) + 2, 6, 240)
            : 6;
        for (int attempts = 0; attempts < maxSequentialFrames; ++attempts) {
            if (hasPendingSeekRequest()) {
                state.hasLastFrame = false;
                return false;
            }
            QImage next(w, h, QImage::Format_RGBA8888);
            auto result = state.decoder->readNextVideoFrameDirect(
                w, h, next.bits(), static_cast<int>(next.bytesPerLine()), pts);
            if (!result.isOk() || !result.value()) break;
            state.lastFrame = std::move(next);
            state.lastPts = pts;
            state.lastFrameWidth = w;
            state.lastFrameHeight = h;
            state.hasLastFrame = true;
            ok = true;
            if (pts.toSeconds() >= targetSec - frameTolerance) break;
        }
        if (ok) {
            frame = state.lastFrame;
            pts = state.lastPts;
        }
    }

    if (!ok) return false;
    state.lastFrame = frame;
    state.lastPts = pts;
    state.lastFrameWidth = w;
    state.lastFrameHeight = h;
    state.hasLastFrame = true;
    outImg = frame;

    const int64_t ptsMs = pts.rescaledTo(core::Rational(1, 1000)).ticks();
    insertCache(QString("%1#%2#%3x%4").arg(request.filePath).arg(ptsMs).arg(w).arg(h), frame);
    if (ptsMs != requestedMs) insertCache(requestKey, frame);
    return true;
}

bool FrameDecodeWorker::decodePreviewLayer(const FrameLayerRequest& request, bool seek, int w, int h, QVariant& result,
                                           const std::set<std::string>* activeKeys) {
    m_lastDecodeError.clear();
    const QString nativeFile = m_nativeEnabled.load() && !timeline::isStillImagePath(request.filePath.toStdString())
        ? previewSourceFile(request.filePath, w, h) : QString();
    if (!nativeFile.isEmpty() && !m_softwareFallbackFiles.contains(nativeFile)) {
        const QString file = nativeFile;
        const auto key = request.clipId.toStdString();
        QString nativeError=QStringLiteral("O decoder não entregou um quadro D3D11 compatível.");
        for(int attempt=0;attempt<2;++attempt) {
        auto it = m_nativeDecoders.find(key);
        if (it == m_nativeDecoders.end() && attempt == 0 && activeKeys) {
            for (auto donor = m_nativeDecoders.begin(); donor != m_nativeDecoders.end(); ++donor) {
                if (!activeKeys->contains(donor->first) && donor->second
                    && !donor->second->unsupported && donor->second->file == file && donor->second->decoder.isOpen()) {
                    auto reused = std::move(donor->second);
                    m_nativeDecoders.erase(donor);
                    it = m_nativeDecoders.emplace(key, std::move(reused)).first;
                    break;
                }
            }
        }
        auto& state = (it != m_nativeDecoders.end()) ? it->second : m_nativeDecoders[key];
        if (!state || state->file != file) { state = std::make_shared<NativeLayerState>(); state->file = file; }
        if (!state->unsupported) {
            if (!state->decoder.isOpen()) {
                AVBufferRef* device = sharedPreviewDevice();
                const auto opened = device ? state->decoder.open(std::filesystem::path(file.toStdU16String()), device)
                                           : core::Result<void>::error("Dispositivo de prévia indisponível");
                av_buffer_unref(&device);
                if (!opened) nativeError=QString::fromStdString(opened.error());
                if (!opened || !state->current || !state->next) state->unsupported = true;
            }
            if (!state->unsupported) {
                const double target = request.sourceTime.toSeconds();
                (void)seek;
                if (!state->haveCurrent || target < state->currentSeconds-.00001
                    || target > (state->haveNext ? state->nextSeconds : state->currentSeconds) + .75) {
                    const auto sought=state->decoder.seek(core::RationalTime::fromSeconds(target,state->decoder.timeBase()));
                    if (!sought) { nativeError=QString::fromStdString(sought.error()); state->unsupported=true; }
                    else {
                        state->haveCurrent=state->haveNext=state->eof=false;
                        state->retainedCurrent = {};
                        core::RationalTime pts; const auto read=state->decoder.readNextNativeFrame(state->current,pts);
                        if (!read || !read.value()) {
                            qWarning() << "Native preview first frame:" << file << (read ? "No frame" : read.error().c_str());
                            nativeError=read ? QStringLiteral("Nenhum quadro disponível na posição solicitada.") : QString::fromStdString(read.error());
                            state->unsupported=true;
                        }
                        else { state->currentSeconds=pts.toSeconds(); state->haveCurrent=true; }
                    }
                }
                for (int i=0;!state->unsupported && i<10000;++i) {
                    if (hasPendingSeekRequest()) return false;
                    if (!state->haveNext && !state->eof) {
                        core::RationalTime pts; const auto read=state->decoder.readNextNativeFrame(state->next,pts);
                        if (!read) {
                            qWarning() << "Native preview decode:" << file << read.error().c_str();
                            nativeError=QString::fromStdString(read.error());
                            state->unsupported=true; break;
                        }
                        state->haveNext=read.value(); state->eof=!read.value(); state->nextSeconds=pts.toSeconds();
                    }
                    if (!state->haveNext || state->nextSeconds > target+.001) break;
                    av_frame_unref(state->current); av_frame_move_ref(state->current,state->next);
                    state->retainedCurrent = {};
                    state->currentSeconds=state->nextSeconds; state->haveNext=false;
                }
                const bool nextIsNearer = !state->unsupported && state->haveNext
                    && std::abs(state->nextSeconds - target) < std::abs(state->currentSeconds - target);
                AVFrame* chosen = nextIsNearer ? state->next : state->current;
                if (!state->unsupported && chosen->hw_frames_ctx && chosen->color_trc != AVCOL_TRC_SMPTE2084
                    && chosen->color_trc != AVCOL_TRC_ARIB_STD_B67) {
                    NativePreviewFrame retained;
                    if (nextIsNearer) {
                        retained = retainNativePreviewFrame(chosen);
                    } else {
                        if (!state->retainedCurrent.frame) state->retainedCurrent = retainNativePreviewFrame(state->current);
                        retained = state->retainedCurrent;
                    }
                    if (retained.frame) {
                        state->lastUsed = ++m_nativeDecoderClock;
                        result=QVariant::fromValue(retained);
                        return true;
                    }
                    nativeError = QStringLiteral("Falha ao reter quadro na GPU.");
                }
                state->unsupported=true;
            }
        }
        m_nativeDecoders.erase(key);
        if(hasPendingSeekRequest()) return false;
        }
        qWarning() << "Prévia pela GPU indisponível, usando CPU:" << QFileInfo(request.filePath).fileName() << nativeError;
        m_softwareFallbackFiles.insert(file);
    }
    QImage image;
    if (!decodeLayerFrame(request,seek,w,h,image)) return false;
    result=image; return true;
}

void FrameDecodeWorker::insertCache(const QString& key, const QImage& img) {
    if (m_producingBuffered) return;
    QMutexLocker lk(&m_cacheMutex);
    int64_t available=m_ramLimitBytes;
    { QMutexLocker playback(&m_playbackMutex); available=std::max<int64_t>(0,available-m_bufferRamBytes); }
    if(m_memoryPressure.load()) available=std::min<int64_t>(available,64LL*1024*1024);
    int64_t imgBytes = static_cast<int64_t>(img.sizeInBytes());
    if (imgBytes <= 0 || imgBytes > available) return;

    auto it = m_cacheMap.find(key);
    if (it != m_cacheMap.end()) {
        m_ramUsedBytes -= static_cast<int64_t>(it->second->second.sizeInBytes());
        m_lruList.erase(it->second);
        m_cacheMap.erase(it);
    }

    while (m_ramUsedBytes + imgBytes > available && !m_lruList.empty()) {
        auto last = m_lruList.back();
        m_ramUsedBytes -= static_cast<int64_t>(last.second.sizeInBytes());
        m_cacheMap.erase(last.first);
        m_lruList.pop_back();
    }

    m_lruList.emplace_front(key, img);
    m_cacheMap[key] = m_lruList.begin();
    m_ramUsedBytes += imgBytes;

    int usedMb = static_cast<int>(m_ramUsedBytes / (1024 * 1024));
    int limitMb = static_cast<int>(m_ramLimitBytes / (1024 * 1024));
    if (m_lastEmittedMb != usedMb) {
        m_lastEmittedMb = usedMb;
        emit ramCacheUpdated(usedMb, limitMb);
    }
}

void FrameDecodeWorker::setMemoryPressure(bool pressure) {
    if(m_memoryPressure.exchange(pressure)==pressure || !pressure) return;
    QMutexLocker cache(&m_cacheMutex);
    m_cacheMap.clear(); m_lruList.clear(); m_ramUsedBytes=0;
    QMutexLocker playback(&m_playbackMutex);
    ++m_bufferEpoch;
    const size_t maxKeep = m_nativeEnabled.load() ? 2 : 3;
    while(m_playbackFrames.size()>maxKeep) {
        const auto& frame=m_playbackFrames.back();
        for(auto value=frame.frames.cbegin();value!=frame.frames.cend();++value) {
            m_bufferGpuBytes-=frameGpuBytes(value.value()); m_bufferRamBytes-=frameRamBytes(value.value());
        }
        m_playbackFrames.pop_back(); --m_bufferIndex; m_bufferEof=false;
    }
    m_bufferCapacity=std::min(static_cast<int>(maxKeep),m_bufferCapacity); m_bufferTarget=std::min(m_bufferTarget,m_bufferCapacity);
    m_playbackCond.wakeOne();
}

void FrameDecodeWorker::preparePlayback(const timeline::Project& project, double start, int w, int h) {
    QByteArray sourceDescription;
    QDataStream description(&sourceDescription, QIODevice::WriteOnly);
    const auto& sequence = project.activeSequence();
    description << w << h << sequence.fps.toDouble();
    for (const auto& track : sequence.tracks) {
        if (track.type != timeline::TrackType::Video || track.muted) continue;
        for (const auto& clip : track.clips) {
            if (clip.isText) continue;
            const auto* asset = project.findAsset(clip.assetId);
            description << QString::fromStdString(clip.id) << QString::fromStdString(asset ? asset->filePath : "")
                        << clip.timelineStart.toSeconds() << clip.duration.toSeconds()
                        << clip.sourceIn.toSeconds() << clip.speed;
        }
    }
    const QByteArray signature = QCryptographicHash::hash(sourceDescription, QCryptographicHash::Sha256);
    {
        QMutexLocker lock(&m_playbackMutex);
        const double tolerance = 1.51 / std::max(1.0, sequence.fps.toDouble());
        if (signature == m_bufferSignature && !m_playbackFrames.empty()
            && std::abs(m_playbackFrames.front().time - start) <= tolerance) {
            m_streaming.store(true);
            ++m_bufferResumes;
            return;
        }
    }
    cancelPlaybackBuffer();
    {
        QMutexLocker lock(&m_mutex);
        m_hasPending = false;
        m_pendingSeek = false;
    }
    const int tracks = std::max(1, static_cast<int>(std::count_if(
        project.activeSequence().tracks.begin(), project.activeSequence().tracks.end(),
        [](const auto& track) { return track.type == timeline::TrackType::Video && !track.clips.empty(); })));
    int64_t budget;
    {
        QMutexLocker lock(&m_cacheMutex);
        budget = m_ramLimitBytes * 3 / 4;
        while (m_ramUsedBytes > m_ramLimitBytes / 4 && !m_lruList.empty()) {
            auto last = m_lruList.back();
            m_ramUsedBytes -= last.second.sizeInBytes();
            m_cacheMap.erase(last.first); m_lruList.pop_back();
        }
    }
    QMutexLocker lock(&m_playbackMutex);
    m_playbackProject = std::make_shared<timeline::Project>(project);
    m_bufferStart = start; m_bufferIndex = 0; m_bufferW = w; m_bufferH = h;
    const int64_t frameBytes = static_cast<int64_t>(w) * h * 4 * tracks;
    const bool native = m_nativeEnabled.load();
    const int maxNativeFrames = (frameBytes > 1920LL * 1080LL * 4) ? 4 : 8;
    m_bufferCapacity = static_cast<int>(std::clamp<int64_t>(budget / std::max<int64_t>(1, frameBytes), 1, native ? maxNativeFrames : 90));
    if (native) {
        const int64_t estNativePerFrame = std::max<int64_t>(1, static_cast<int64_t>(w) * h * 3 / 2 * tracks);
        const int memCap = static_cast<int>(std::max<int64_t>(2, (256LL * 1024 * 1024) / estNativePerFrame));
        m_bufferCapacity = std::min(m_bufferCapacity, memCap);
    }
    const double fps = std::max(1.0,project.activeSequence().fps.toDouble());
    const int startupFrames = std::clamp(static_cast<int>(std::ceil(fps * .05)), 2, native ? 4 : 6);
    m_bufferTarget = std::min(m_bufferCapacity, startupFrames);
    m_bufferSignature = signature;
    m_bufferError = frameBytes > budget ? QStringLiteral("Memória insuficiente para a prévia. Reduza a resolução da prévia ou aumente o cache de RAM.") : QString();
    m_bufferEof = false;
    m_streaming.store(true);
    m_playbackCond.wakeOne();
    m_waitCond.wakeOne();
}

void FrameDecodeWorker::suspendPlaybackBuffer() {
    if (m_streaming.exchange(false)) ++m_bufferEpoch;
    QMutexLocker lock(&m_playbackMutex);
    m_playbackCond.wakeOne();
}

void FrameDecodeWorker::updatePlaybackProject(const timeline::Project& project) {
    auto snapshot=std::make_shared<timeline::Project>(project);
    QMutexLocker lock(&m_playbackMutex);
    if(!m_playbackProject) return;
    const auto& oldSequence=m_playbackProject->activeSequence(); const auto& nextSequence=project.activeSequence();
    if(oldSequence.width!=nextSequence.width || oldSequence.height!=nextSequence.height || oldSequence.fps!=nextSequence.fps) {
        m_streaming.store(false); ++m_bufferEpoch; m_playbackFrames.clear();
        m_bufferRamBytes=m_bufferGpuBytes=0; m_bufferSignature.clear(); m_playbackProject.reset(); return;
    }
    auto signature=[](const timeline::Project& state,double seconds) {
        QByteArray bytes; QDataStream output(&bytes,QIODevice::WriteOnly);
        const auto time=core::RationalTime::fromSeconds(seconds,state.activeSequence().fps.inverted());
        for(const auto& layer:TimelineCompositor::collectVideoLayers(state,time)) {
            if(layer.clip->isText || !layer.asset) continue;
            output<<QString::fromStdString(layer.clip->id)<<QString::fromStdString(layer.asset->filePath)
                  <<TimelineCompositor::sourceTimeFor(*layer.clip,time).toSeconds();
        }
        return bytes;
    };
    auto firstAffected=m_playbackFrames.end();
    for(auto it=m_playbackFrames.begin();it!=m_playbackFrames.end();++it)
        if(signature(*m_playbackProject,it->time)!=signature(project,it->time)) { firstAffected=it; break; }
    if(firstAffected!=m_playbackFrames.end()) {
        m_bufferIndex=static_cast<int64_t>(std::llround((firstAffected->time-m_bufferStart)*nextSequence.fps.toDouble()));
        m_playbackFrames.erase(firstAffected,m_playbackFrames.end());
        m_bufferRamBytes=m_bufferGpuBytes=0;
        for(const auto& frame:m_playbackFrames) for(auto value=frame.frames.cbegin();value!=frame.frames.cend();++value) {
            m_bufferGpuBytes+=frameGpuBytes(value.value()); m_bufferRamBytes+=frameRamBytes(value.value());
        }
    }
    ++m_bufferEpoch; m_playbackProject=std::move(snapshot); m_bufferEof=false;
    m_bufferSignature.clear();
    m_playbackCond.wakeOne();
}

QVariantMap FrameDecodeWorker::playbackStatistics() const {
    QMutexLocker lock(&m_playbackMutex);
    return {{"produced", QVariant::fromValue(m_framesProduced)},
            {"presented", QVariant::fromValue(m_framesTaken)},
            {"dropped", QVariant::fromValue(m_framesDropped)},
            {"resumes", QVariant::fromValue(m_bufferResumes)},
            {"queued", static_cast<int>(m_playbackFrames.size())},
            {"capacity", m_bufferCapacity}, {"startupFrames", m_bufferTarget},
            {"decodeMs", m_meanDecodeMs},{"queuedRamMb",m_bufferRamBytes/(1024.0*1024)},
            {"queuedNativeMb",m_bufferGpuBytes/(1024.0*1024)},{"memoryPressure",m_memoryPressure.load()},
            {"preparedHits",QVariant::fromValue(m_preparedHits.load())}};
}

void FrameDecodeWorker::cancelPlaybackBuffer() {
    m_streaming.store(false);
    ++m_bufferEpoch;
    QMutexLocker lock(&m_playbackMutex);
    m_playbackFrames.clear(); m_playbackProject.reset();
    m_bufferRamBytes=m_bufferGpuBytes=0;
    m_bufferSignature.clear();
    m_playbackCond.wakeOne();
}

bool FrameDecodeWorker::playbackBufferReady() const {
    QMutexLocker lock(&m_playbackMutex);
    return !m_playbackFrames.empty() && (m_bufferEof || static_cast<int>(m_playbackFrames.size()) >= m_bufferTarget);
}
double FrameDecodeWorker::playbackBufferProgress() const {
    QMutexLocker lock(&m_playbackMutex);
    return std::min(1.0,static_cast<double>(m_playbackFrames.size()) / std::max(1,m_bufferTarget));
}
QString FrameDecodeWorker::playbackBufferError() const {
    QMutexLocker lock(&m_playbackMutex); return m_bufferError;
}
bool FrameDecodeWorker::takePlaybackFrame(double target, QVariantMap& frames, double& time, bool& needsBuffering) {
    needsBuffering=false;
    QMutexLocker lock(&m_playbackMutex);
    if (m_playbackFrames.empty()) { needsBuffering=!m_bufferEof; return false; }
    const double halfFrame = .51 / std::max(1.0,m_playbackProject->activeSequence().fps.toDouble());
    if (m_playbackFrames.front().time > target + halfFrame) return false;
    while (m_allowFrameDrop.load() && m_playbackFrames.size() > 1 && m_playbackFrames[1].time <= target + halfFrame) {
        for(auto value=m_playbackFrames.front().frames.cbegin();value!=m_playbackFrames.front().frames.cend();++value) {
            m_bufferGpuBytes-=frameGpuBytes(value.value()); m_bufferRamBytes-=frameRamBytes(value.value());
        }
        m_playbackFrames.pop_front();
        ++m_framesDropped;
    }
    time = m_playbackFrames.front().time;
    frames = std::move(m_playbackFrames.front().frames);
    for(auto value=frames.cbegin();value!=frames.cend();++value) {
        m_bufferGpuBytes-=frameGpuBytes(value.value()); m_bufferRamBytes-=frameRamBytes(value.value());
    }
    m_playbackFrames.pop_front();
    ++m_framesTaken;
    m_playbackCond.wakeOne();
    return true;
}

bool FrameDecodeWorker::producePlaybackFrame() {
    QElapsedTimer decodeTimer;
    decodeTimer.start();
    std::shared_ptr<timeline::Project> project;
    double time; int w,h; quint64 epoch;
    {
        QMutexLocker lock(&m_playbackMutex);
        if (!m_streaming.load() || !m_bufferError.isEmpty() || m_bufferEof
            || static_cast<int>(m_playbackFrames.size()) >= m_bufferCapacity) return false;
        project=m_playbackProject; epoch=m_bufferEpoch.load();
        const double fps=std::max(1.0,project->activeSequence().fps.toDouble());
        time=m_bufferStart+static_cast<double>(m_bufferIndex)/fps;
        if (time >= project->activeSequence().totalDuration().toSeconds()) { m_bufferEof=true; return false; }
        w=m_bufferW; h=m_bufferH;
    }
    m_producingBuffered=true; m_producerEpoch=epoch;
    QVariantMap frames;
    const bool prepared=decodePreparedFrame(time,w,h,frames);
    std::map<QString,QVariant> sourceFrames;
    std::set<std::string> activeNativeKeys;
    bool ok=true;
    if(!prepared) {
        const auto activeLayers = TimelineCompositor::collectVideoLayers(
            *project, core::RationalTime::fromSeconds(time, project->activeSequence().fps.inverted()));
        for (const auto& layer : activeLayers) {
            if (layer.clip && !layer.clip->isText && layer.asset && layer.asset->hasVideo)
                activeNativeKeys.insert(layer.clip->id);
        }
        for (const auto& layer : activeLayers) {
            if (!layer.clip || layer.clip->isText || !layer.asset || !layer.asset->hasVideo) continue;
            const QString mediaPath=QString::fromStdString(layer.asset->filePath);
            if (!QFileInfo::exists(mediaPath)) {
                ok=false;
                QMutexLocker lock(&m_playbackMutex);
                if (m_streaming.load() && epoch==m_bufferEpoch.load())
                    m_bufferError=QStringLiteral("Arquivo de mídia não encontrado: %1").arg(mediaPath);
                break;
            }
            FrameLayerRequest request;
            request.clipId=QString::fromStdString(layer.clip->id);
            request.filePath=QString::fromStdString(layer.asset->filePath);
            request.sourceTime=TimelineCompositor::sourceTimeFor(*layer.clip,
                core::RationalTime::fromSeconds(time,project->activeSequence().fps.inverted()));
            request.sourceFps=layer.asset->fps.toDouble();
            const QSize size=TimelineCompositor::fitInside(layer.asset->width,layer.asset->height,w,h);
            const QString key=request.filePath+"#"+QString::number(request.sourceTime.toSeconds(),'f',6)
                +"#"+QString::number(size.width())+"x"+QString::number(size.height());
            QVariant frame;
            auto cached=sourceFrames.find(key);
            if(cached!=sourceFrames.end()) frame=cached->second;
            else {
                if (!decodePreviewLayer(request,false,size.width(),size.height(),frame,&activeNativeKeys)) { ok=false; break; }
                sourceFrames.emplace(key,frame);
            }
            frames.insert(request.clipId,frame);
        }
    }
    m_producingBuffered=false;
    while (m_layerDecoders.size()>16) {
        auto oldest=std::min_element(m_layerDecoders.begin(),m_layerDecoders.end(),
            [](const auto& a,const auto& b) { return a.second.lastUsed < b.second.lastUsed; });
        m_layerDecoders.erase(oldest);
    }
    evictNativeDecoders(activeNativeKeys, 3);
    QMutexLocker lock(&m_playbackMutex);
    if (!m_streaming.load() || epoch!=m_bufferEpoch.load()) return false;
    if (!ok) {
        if (m_bufferError.isEmpty())
            m_bufferError=m_lastDecodeError.isEmpty()
                ? QStringLiteral("Não foi possível decodificar a mídia da prévia. Tente novamente ou confira se o arquivo está íntegro.")
                : m_lastDecodeError;
        return false;
    }
    for(auto value=frames.cbegin();value!=frames.cend();++value) {
        m_bufferGpuBytes+=frameGpuBytes(value.value()); m_bufferRamBytes+=frameRamBytes(value.value());
    }
    m_playbackFrames.push_back({time,std::move(frames)}); ++m_bufferIndex;
    ++m_framesProduced;
    const double elapsedMs = decodeTimer.nsecsElapsed() / 1e6;
    m_meanDecodeMs = m_meanDecodeMs == 0 ? elapsedMs : m_meanDecodeMs * .9 + elapsedMs * .1;
    return true;
}

void FrameDecodeWorker::run() {
    while (!m_stop) {
        if(m_resetDecoders.exchange(false)) {
            m_nativeDecoders.clear(); m_layerDecoders.clear(); m_decoder.reset();
            m_softwareFallbackFiles.clear();
            releaseNativePreviewTexturePool();
            QMutexLocker lock(&m_mutex); m_currentFile.clear();
        }
        if (m_streaming.load()) {
            if (!producePlaybackFrame()) {
                QMutexLocker playback(&m_playbackMutex);
                if (m_streaming.load() && !m_stop.load()
                    && (m_bufferEof || !m_bufferError.isEmpty()
                        || static_cast<int>(m_playbackFrames.size()) >= m_bufferCapacity)) {
                    m_playbackCond.wait(&m_playbackMutex, 15);
                }
            }
            continue;
        }
        QString   file;
        core::RationalTime seekTime(0, core::Rational(1, 30));
        bool needsSeek = false;
        quint64 gen = 0;
        int w = 1280, h = 720;
        double tSecs = 0.0;
        double fps = 30.0;
        bool hasPending = false;
        bool layerBatch = false;
        std::vector<FrameLayerRequest> layers;
        quint64 epoch = 0;
        bool isPlaying = m_isPlaying.load();

        {
            QMutexLocker lk(&m_mutex);
            epoch = m_prefetchEpoch;
            hasPending = m_hasPending;
            if (hasPending) {
                layerBatch = m_pendingLayerBatch;
                if (layerBatch) layers = std::move(m_pendingLayers);
                file          = m_pendingFile;
                seekTime      = m_pendingTime;
                needsSeek     = m_pendingSeek || m_forceNextSeek.exchange(false);
                gen           = m_pendingGen;
                w             = m_pendingW;
                h             = m_pendingH;
                tSecs         = m_pendingTimelineSec;
                fps           = m_pendingFps;
                m_hasPending  = false;
                m_pendingSeek = false;
                m_pendingLayerBatch = false;
            } else if (!isPlaying) {
                m_waitCond.wait(&m_mutex, 40);
                continue;
            } else {
                size_t pSize = 0;
                {
                    QMutexLocker pLk(&m_prefetchMutex);
                    pSize = m_prefetchQueue.size();
                }
                if (pSize >= PREFETCH_CAPACITY) {
                    m_waitCond.wait(&m_mutex, 15);
                    continue;
                }
                file = QString::fromStdString(m_currentFile);
                w = m_pendingW;
                h = m_pendingH;
                needsSeek = false;
            }
        }

        if (layerBatch) {
            QVariantMap decodedFrames;
            if(decodePreparedFrame(tSecs,w,h,decodedFrames) && !shouldSupersedeRequest(gen)) {
                emit framesReady(decodedFrames,gen,tSecs); continue;
            }
            std::set<std::string> activeClipIds;
            for (const auto& layer : layers) activeClipIds.insert(layer.clipId.toStdString());
            bool superseded = false;
            for (const auto& layer : layers) {
                if (shouldSupersedeRequest(gen)) {
                    superseded = true;
                    break;
                }
                QVariant image;
                const bool decoded = decodePreviewLayer(layer, needsSeek, w, h, image, &activeClipIds);
                if (shouldSupersedeRequest(gen)) {
                    superseded = true;
                    break;
                }
                if (decoded) {
                    decodedFrames.insert(layer.clipId, image);
                }
            }

             
             
             
            if (superseded || shouldSupersedeRequest(gen)) continue;

             
             
            while (m_layerDecoders.size() > 8) {
                auto oldest = m_layerDecoders.end();
                for (auto it = m_layerDecoders.begin(); it != m_layerDecoders.end(); ++it) {
                    if (activeClipIds.find(it->first) != activeClipIds.end()) continue;
                    if (oldest == m_layerDecoders.end() ||
                        it->second.lastUsed < oldest->second.lastUsed) {
                        oldest = it;
                    }
                }
                if (oldest == m_layerDecoders.end()) break;
                m_layerDecoders.erase(oldest);
            }
            evictNativeDecoders(activeClipIds, 3);
            emit framesReady(decodedFrames, gen, tSecs);
            continue;
        }

        if (file.isEmpty()) {
            if (hasPending) emit frameReady(QImage(), gen, tSecs);
            QThread::msleep(8);
            continue;
        }

        std::string fileStr = file.toStdString();
        std::string currentFile;
        {
            QMutexLocker lk(&m_mutex);
            currentFile = m_currentFile;
        }
        if (!m_decoder || currentFile != fileStr) {
            m_decoder = std::make_unique<media::DecodeSession>();
            if (m_decoder->open(std::filesystem::path(file.toStdU16String()),nullptr,false).isOk()) {
                {
                    QMutexLocker lk(&m_mutex);
                    m_currentFile = fileStr;
                }
                needsSeek = true;
                QMutexLocker pLk(&m_prefetchMutex);
                m_prefetchQueue.clear();
            } else {
                m_decoder.reset();
                if (hasPending) emit frameReady(QImage(), gen, tSecs);
                continue;
            }
        }

        if (hasPending) {
            int64_t msTicks = seekTime.rescaledTo(core::Rational(1, 1000)).ticks();
            QString cacheKey = QString("%1#%2#%3x%4").arg(file).arg(msTicks).arg(w).arg(h);

            QImage cached;
            if (lookupCache(cacheKey, cached)) {
                emit frameReady(cached, gen, tSecs);
                continue;
            }

            QImage finalImg(w, h, QImage::Format_RGBA8888);
            core::RationalTime pts;
            bool ok = false;

            if (needsSeek) {
                auto res = m_decoder->seekToExactFrameDirect(
                    seekTime, w, h, finalImg.bits(), static_cast<int>(finalImg.bytesPerLine()), pts,
                    [this] { return hasPendingSeekRequest(); },
                    [this, file](const core::RationalTime& samplePts, const uint8_t* rgba,
                                 int width, int height, int linesize) {
                        cacheDecodedPreviewFrame(file, samplePts, width, height, rgba, linesize);
                    });
                ok = res.isOk() && res.value();
            } else {
                auto res = m_decoder->readNextVideoFrameDirect(w, h, finalImg.bits(), static_cast<int>(finalImg.bytesPerLine()), pts);
                ok = res.isOk() && res.value();
            }

            if (shouldSupersedeRequest(gen)) continue;

            if (!ok) {
                m_decoder->seek(seekTime);
                auto res = m_decoder->readNextVideoFrameDirect(w, h, finalImg.bits(), static_cast<int>(finalImg.bytesPerLine()), pts);
                ok = res.isOk() && res.value();
            }

            if (shouldSupersedeRequest(gen)) continue;

            if (ok) {
                 
                 
                const int64_t ptsMs = pts.rescaledTo(core::Rational(1, 1000)).ticks();
                insertCache(QString("%1#%2#%3x%4").arg(file).arg(ptsMs).arg(w).arg(h), finalImg);
                if (ptsMs != msTicks) {
                    insertCache(cacheKey, finalImg);
                }
                emit frameReady(finalImg, gen, tSecs);

                if (m_isPlaying.load()) {
                    QMutexLocker lk(&m_mutex);
                    QMutexLocker pLk(&m_prefetchMutex);
                    if (epoch == m_prefetchEpoch) {
                        PrefetchFrame pf;
                        pf.frameIndex = pts.rescaledTo(core::Rational(1, 1000)).ticks();
                        pf.pts = pts;
                        pf.image = finalImg;
                        m_prefetchQueue.push_back(std::move(pf));
                    }
                }
            } else {
                emit frameReady(QImage(), gen, tSecs);
            }

        } else if (isPlaying) {
            QImage finalImg(w, h, QImage::Format_RGBA8888);
            core::RationalTime pts;
            auto res = m_decoder->readNextVideoFrameDirect(w, h, finalImg.bits(), static_cast<int>(finalImg.bytesPerLine()), pts);
            if (res.isOk() && res.value()) {
                int64_t msIdx = pts.rescaledTo(core::Rational(1, 1000)).ticks();
                QString cKey = QString("%1#%2#%3x%4").arg(file).arg(msIdx).arg(w).arg(h);
                insertCache(cKey, finalImg);

                QMutexLocker lk(&m_mutex);
                QMutexLocker pLk(&m_prefetchMutex);
                if (epoch == m_prefetchEpoch) {
                    PrefetchFrame pf;
                    pf.frameIndex = msIdx;
                    pf.pts = pts;
                    pf.image = std::move(finalImg);
                    m_prefetchQueue.push_back(std::move(pf));
                }
            } else {
                QThread::msleep(8);
            }
        }
    }
}

}
