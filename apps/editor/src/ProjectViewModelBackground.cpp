// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include <utility>
#include "ProjectViewModel.h"
#include "BackgroundMedia.h"
#include "DerivedMediaCache.h"
#include "TimelineCompositor.h"
#include "core/Performance.h"
#include "NativePreviewDecoder.h"
#include <QtConcurrent/QtConcurrentRun>
#include <QFileInfo>
#include <QUrl>
#include <QDateTime>
#include <QThread>
#include <algorithm>
#include <filesystem>

namespace editor::app {
void ProjectViewModel::setPreviewPresentationActive(bool active) {
    if(m_presentationActive==active) return;
    m_presentationActive=active;
    if(m_presentationFeedback && !active && m_isPlaying) { pause(); m_resumeWhenVisible=true; }
    else if(active && m_resumeWhenVisible) { m_resumeWhenVisible=false; play(); }
    emit gpuPreviewChanged();
}
void ProjectViewModel::acknowledgePreviewFrame(double seconds,quint64 serial) {
    if(serial>m_lastAcknowledgedSerial) { m_lastAcknowledgedSerial=serial; ++m_actuallyPresented; }
    if(!m_presentationFeedback || !m_presentationPending || serial!=m_waitingSerial) return;
    m_presentationPending=false;
    if(m_isPlaying && !m_playbackBuffering && !m_prioritizePreviewFluency && !m_tickScheduled.exchange(true)) {
        QMetaObject::invokeMethod(this,[this] { m_tickScheduled.store(false); if(m_isPlaying) onPlaybackTimerTick(); },Qt::QueuedConnection);
    }
}
QVariantMap ProjectViewModel::performanceStatistics() const {
    QVariantMap result;
    for(const auto& [name,values]:core::Performance::instance().snapshot())
        result[QString::fromStdString(name)]=QVariantMap{{"count",QVariant::fromValue(values.count)},
            {"meanMs",values.count ? values.totalMs/values.count : 0},{"p95Ms",values.percentile(.95)},{"maxMs",values.maxMs}};
    return result;
}
void ProjectViewModel::resetPreviewDevice() {
    if (m_shutdown) return;
    const bool resume = m_isPlaying; if (resume) pause();
    m_hasBufferedFrame = false; m_lastBufferedFrames.clear();
    if (m_decodeWorker) m_decodeWorker->setNativePreviewEnabled(m_gpuPreviewEnabled);
    requestFrameDecode(true); if (resume) play();
}
void ProjectViewModel::setGpuPreviewEnabled(bool enabled) {
    if (m_gpuPreviewEnabled == enabled || m_shutdown) return;
    const bool resume = m_isPlaying; if (resume) pause();
    m_gpuPreviewEnabled = enabled;
    m_hasBufferedFrame = false; m_lastBufferedFrames.clear();
    if (m_decodeWorker) m_decodeWorker->setNativePreviewEnabled(enabled);
    emit gpuPreviewChanged();
    requestFrameDecode(true); if (resume) play();
}
void ProjectViewModel::publishPreviewComposition(const QVariantMap& frames, const core::RationalTime& time, QSize size) {
    core::PerformanceSpan performanceSpan("ui.publishPreviewComposition");
    m_lastBufferedFrames = frames; m_hasBufferedFrame = true; m_lastDecodedTime = time.toSeconds();
    ++m_previewSerial;
    if(m_presentationFeedback && m_isPlaying && !m_playbackBuffering) {
        m_presentationPending=true; m_waitingSerial=m_previewSerial; m_presentationWait.restart();
    }
    emit previewFrameChanged();
    const auto& seq = m_project.activeSequence();
    const auto cached=frames.value("__editor_composed");
    if(cached.metaType()==QMetaType::fromType<PreparedPreviewFrame>()) {
        const auto frame=cached.value<PreparedPreviewFrame>();
        if(m_gpuPreviewEnabled) {
            PreviewScene scene; scene.serial=m_previewSerial; scene.size=scene.referenceSize=size; scene.time=time;
            PreviewLayer layer; layer.clip.id="prepared-output"; layer.clip.duration=core::RationalTime::fromSeconds(totalDurationSeconds()+1,core::Rational(1,120000));
            layer.image=frame.image; layer.native=frame.native; layer.mediaSize=size;
            scene.layers.push_back(std::move(layer)); emit sceneUpdated(scene);
        } else {
            const auto image=!frame.image.isNull()?frame.image:nativePreviewImage(frame.native,size);
            if(!image.isNull()) emit frameUpdated(image);
        }
        return;
    }
    const auto layers = TimelineCompositor::collectVideoLayers(m_project,time);
    if (m_gpuPreviewEnabled) {
        PreviewScene scene; scene.serial=m_previewSerial; scene.size=size; scene.referenceSize=QSize(seq.width,seq.height); scene.time=time;
        for (const auto& layer : layers) {
            PreviewLayer next; next.clip=*layer.clip;
            next.mediaSize=layer.asset ? QSize(layer.asset->width,layer.asset->height) : size;
            const auto value=frames.value(QString::fromStdString(layer.clip->id));
            if (value.metaType()==QMetaType::fromType<NativePreviewFrame>()) next.native=value.value<NativePreviewFrame>();
            else next.image=value.value<QImage>();
            scene.layers.push_back(std::move(next));
        }
        emit sceneUpdated(scene); return;
    }
    CpuCompositeJob job{frames, time, size};
    if (m_cpuCompositeInFlight) { m_pendingCpuComposite = std::move(job); return; }
    startCpuComposite(std::move(job));
}
void ProjectViewModel::startCpuComposite(CpuCompositeJob job) {
    m_cpuCompositeInFlight = true;
    const bool wantBackground = m_textTransformBefore.has_value();
    const auto epoch = m_documentEpoch;
    auto* watcher = new QFutureWatcher<std::pair<QImage, QImage>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, epoch, wantBackground] {
        const auto result = watcher->result(); watcher->deleteLater();
        m_cpuCompositeInFlight = false;
        const bool superseded = m_pendingCpuComposite.has_value() && !m_isPlaying;
        if (!m_shutdown && epoch == m_documentEpoch && !superseded) {
            if (wantBackground && m_textTransformBefore) m_textTransformBackground = result.second;
            if (!result.first.isNull()) emit frameUpdated(result.first);
        }
        if (m_pendingCpuComposite && !m_shutdown) {
            auto next = std::move(*m_pendingCpuComposite);
            m_pendingCpuComposite.reset();
            startCpuComposite(std::move(next));
        }
    });
    watcher->setFuture(QtConcurrent::run(&m_compositePool,
        [project = m_project, job = std::move(job), wantBackground]() {
            std::vector<std::pair<std::string, QImage>> decoded;
            for (auto frame = job.frames.cbegin(); frame != job.frames.cend(); ++frame) {
                const auto image = frame.value().value<QImage>();
                if (!image.isNull()) decoded.emplace_back(frame.key().toStdString(), image);
            }
            QImage background;
            QImage composed = TimelineCompositor::compositeVideoLayers(project, job.time, job.size.width(),
                job.size.height(), decoded, wantBackground ? &background : nullptr);
            return std::make_pair(std::move(composed), std::move(background));
        }));
}
void ProjectViewModel::resetBackgroundWork() {
    ++m_documentEpoch;
    m_proxyCancellation->store(true);
    m_thumbnailCancellation->store(true); m_thumbnailCancellation=std::make_shared<std::atomic_bool>(false);
    m_thumbnailUrls.clear(); emit mediaThumbnailsChanged();
    m_rangeCancellation->store(true); m_pendingRange.reset(); m_preparedRanges.clear();
    m_proxyCancellation = std::make_shared<std::atomic_bool>(false);
    m_proxyQueue.clear(); m_proxyPaths.clear(); m_thumbnails.clear(); m_waveformLevels.clear();
    if (m_decodeWorker) m_decodeWorker->setProxyPaths({});
    synchronizePreparedRanges();
}
void ProjectViewModel::acceptImportedAsset(timeline::MediaAsset asset) {
    const QString name = QString::fromUtf8(asset.fileName);
    const auto copy = asset;
    m_project.addAsset(std::move(asset));
    markProjectDirty(); refreshModelLists(); emit assetsChanged(); requestAudioWaveforms();
    scheduleMediaDerivatives(copy);
    setStatusMessage("Mídia importada: " + name);
}
void ProjectViewModel::importMediaAsync(const QString& path) {
    core::PerformanceSpan performanceSpan("ui.importMediaAsync");
    if (m_shutdown) return;
    const QString local = cleanUrl(path); const auto epoch = m_documentEpoch;
    ++m_ioJobs; emit ioBusyChanged();
    auto* watcher = new QFutureWatcher<core::Result<timeline::MediaAsset>>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,epoch] {
        auto result = watcher->result(); watcher->deleteLater(); --m_ioJobs; emit ioBusyChanged();
        if (m_shutdown || epoch != m_documentEpoch) return;
        if (result) acceptImportedAsset(std::move(result.value()));
        else setStatusMessage("Falha ao importar: " + QString::fromStdString(result.error()));
    });
    watcher->setFuture(QtConcurrent::run(&m_ioPool,[local] { return probeMediaAsset(local); }));
}
void ProjectViewModel::saveProjectAsync(const QString& path) {
    core::PerformanceSpan performanceSpan("ui.saveProjectAsync");
    if (m_shutdown) return;
    finishTextTransform(false); finishFadeEdit(false);
    QString local = cleanUrl(path);
    if (!local.endsWith(".editorproj", Qt::CaseInsensitive) && !local.endsWith(".json", Qt::CaseInsensitive)) local += ".editorproj";
    if (m_saveInFlight) {
        m_pendingSavePath = local;
        setStatusMessage("Salvando assim que o salvamento em andamento terminar…");
        return;
    }
    const auto epoch = m_documentEpoch, revision = m_projectRevision;
    const auto snapshot = m_project;
    m_saveInFlight = true; ++m_ioJobs; emit ioBusyChanged();
    auto* watcher = new QFutureWatcher<core::Result<void>>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,epoch,revision,local] {
        const auto result = watcher->result(); watcher->deleteLater();
        m_saveInFlight = false; --m_ioJobs; emit ioBusyChanged();
        runPendingSave();
        if (m_shutdown || epoch != m_documentEpoch) return;
        if (!result) { setStatusMessage("Falha ao salvar: " + QString::fromStdString(result.error())); return; }
        setLastProjectPath(local);
        if (revision == m_projectRevision) {
            discardRecoveryAfterSave(local);
            markHistoryClean();
            const bool dirty = m_projectDirty; m_projectDirty = false; m_autosavePending = false;
            if (dirty) emit unsavedChangesChanged();
        }
        setStatusMessage("Projeto salvo: " + local); emit projectSaved();
    });
    watcher->setFuture(QtConcurrent::run(&m_savePool,[snapshot,local] {
        return snapshot.saveToFile(std::filesystem::path(local.toStdU16String()));
    }));
}
void ProjectViewModel::saveCurrentProjectAsync() {
    if (m_lastProjectPath.isEmpty()) { setStatusMessage("Escolha um local com Salvar como…"); return; }
    saveProjectAsync(m_lastProjectPath);
}
void ProjectViewModel::performAutosaveAsync() {
    core::PerformanceSpan performanceSpan("ui.performAutosaveAsync");
    if (m_shutdown || !m_autosavePending || m_isExporting || m_saveInFlight || m_fadeBefore || m_textTransformBefore) return;
    const QString path = m_lastProjectPath.isEmpty() ? unsavedAutosavePath() : m_lastProjectPath + ".autosave.editorproj";
    const auto snapshot = m_project;
    const auto epoch = m_documentEpoch, revision = m_projectRevision;
    m_saveInFlight = true;
    auto* watcher = new QFutureWatcher<core::Result<void>>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,epoch,revision] {
        const auto result = watcher->result(); watcher->deleteLater(); m_saveInFlight = false;
        runPendingSave();
        if (m_shutdown || epoch != m_documentEpoch) return;
        if (result && revision == m_projectRevision) m_autosavePending = false;
        m_autosaveStatus = result ? "Autosave " + QDateTime::currentDateTime().toString("hh:mm:ss") : "Autosave falhou.";
        emit autosaveChanged();
    });
    watcher->setFuture(QtConcurrent::run(&m_savePool,[snapshot,path] { return snapshot.saveToFile(std::filesystem::path(path.toStdU16String())); }));
}
void ProjectViewModel::runPendingSave() {
    if (m_pendingSavePath.isEmpty() || m_shutdown) return;
    const QString pending = std::exchange(m_pendingSavePath, QString());
    QMetaObject::invokeMethod(this, [this, pending] { saveProjectAsync(pending); }, Qt::QueuedConnection);
}
void ProjectViewModel::loadProjectAsync(const QString& path) {
    core::PerformanceSpan performanceSpan("ui.loadProjectAsync");
    if (m_shutdown) return;
    if (m_saveInFlight) {
        setStatusMessage("Aguarde o salvamento em andamento terminar para abrir outro projeto.");
        return;
    }
    const QString local = cleanUrl(path); const auto epoch = m_documentEpoch, revision = m_projectRevision;
    ++m_ioJobs; emit ioBusyChanged();
    auto* watcher = new QFutureWatcher<core::Result<timeline::Project>>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,local,epoch,revision] {
        auto result = watcher->result(); watcher->deleteLater(); --m_ioJobs; emit ioBusyChanged();
        if (m_shutdown || epoch != m_documentEpoch) return;
        if (revision != m_projectRevision) { setStatusMessage("A abertura foi cancelada porque o projeto recebeu novas alterações."); return; }
        if (!result) { setStatusMessage("Falha ao abrir: " + QString::fromStdString(result.error())); return; }
        finishTextTransform(true); finishFadeEdit(true);
        adoptProject(std::move(result.value()),local,{},false);
    });
    watcher->setFuture(QtConcurrent::run(&m_ioPool,[local] { return timeline::Project::loadFromFile(std::filesystem::path(local.toStdU16String())); }));
}
void ProjectViewModel::scheduleMediaDerivatives(const timeline::MediaAsset& asset, bool force) {
    if ((!m_automaticMediaJobs && !force) || !asset.hasVideo || m_shutdown) return;
    const QString source = QString::fromUtf8(asset.filePath), id = QString::fromUtf8(asset.id);
    const auto epoch = m_documentEpoch;
    if (!m_thumbnails.contains(id)) {
        m_thumbnails.insert(id,{});
        auto* watcher = new QFutureWatcher<QString>(this);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,id,epoch] {
            const QString result = watcher->result(); watcher->deleteLater();
            if (m_shutdown || epoch != m_documentEpoch || result.isEmpty()) return;
            m_thumbnails[id] = QUrl::fromLocalFile(result).toString(); m_thumbnailUrls[id]=m_thumbnails[id]; emit mediaThumbnailsChanged();
        });
        const auto canceled=m_thumbnailCancellation;
        watcher->setFuture(QtConcurrent::run(&m_thumbnailPool,[this,source,canceled] {
            while(m_backgroundPaused.load() && !canceled->load()) QThread::msleep(20);
            return canceled->load()?QString{}:buildMediaThumbnail(source);
        }));
    }
    bool relevant=force;
    for(const auto& layer:TimelineCompositor::collectVideoLayers(m_project,m_currentTime)) if(layer.asset && layer.asset->id==asset.id) relevant=true;
    if (!relevant || timeline::isStillImagePath(asset.filePath) || m_proxyPaths.contains(source) || m_proxyQueue.contains(source)) return;
    if (force || asset.height > 720 || asset.width > 1280 || asset.videoCodec == "hevc" || asset.videoCodec == "av1") {
        m_proxyQueue.append(source); m_proxyTimer.start();
    }
}
void ProjectViewModel::requestMediaThumbnail(const QString& id) {
    const auto* asset=m_project.findAsset(id.toStdString()); if(asset) scheduleMediaDerivatives(*asset);
}
void ProjectViewModel::requestCurrentMediaDerivatives() {
    for(const auto& layer:TimelineCompositor::collectVideoLayers(m_project,m_currentTime)) if(layer.asset) scheduleMediaDerivatives(*layer.asset);
}
void ProjectViewModel::startNextProxy() {
    if(m_pendingRange) { startNextPreparedRange(); return; }
    if(m_rangeInFlight) return;
    if (m_shutdown || m_proxyInFlight || m_proxyQueue.isEmpty() || m_isPlaying || m_isExporting) return;
    const QString source = m_proxyQueue.takeFirst(); const auto epoch = m_documentEpoch;
    m_activeProxySource=source;
    const auto cancel = m_proxyCancellation;
    m_proxyInFlight = true; m_backgroundStatus = "Preparando mídia para edição"; emit backgroundStatusChanged();
    auto* watcher = new QFutureWatcher<core::Result<QString>>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,source,epoch] {
        const auto result = watcher->result(); watcher->deleteLater(); m_proxyInFlight = false;
        if (m_shutdown) return;
        if (epoch == m_documentEpoch) {
            if(!m_rangeInFlight) m_backgroundStatus = result ? "Mídia de prévia pronta" : QString::fromStdString(result.error());
            if (result) {
                m_proxyPaths[source] = result.value();
                if (!m_isPlaying && m_decodeWorker) { m_decodeWorker->setProxyPaths(m_proxyPaths); requestFrameDecode(true); }
            }
            emit backgroundStatusChanged();
        }
        if (!m_proxyQueue.isEmpty()) m_proxyTimer.start();
    });
    watcher->setFuture(QtConcurrent::run(&m_proxyPool,[this,source,cancel] {
        return generateVideoProxy(source,*cancel,m_backgroundPaused);
    }));
}
void ProjectViewModel::preparePreviewMedia() {
    for (const auto& asset : m_project.assets()) scheduleMediaDerivatives(asset,true);
    startNextProxy();
}
void ProjectViewModel::clearDerivedCache() {
    m_hasBufferedFrame=false; m_lastBufferedFrames.clear();
    cancelPreviewPreparation(); m_preparedRanges.clear(); synchronizePreparedRanges();
    m_proxyCancellation->store(true); m_proxyCancellation = std::make_shared<std::atomic_bool>(false);
    m_proxyQueue.clear(); m_proxyPaths.clear();
    if (m_decodeWorker) m_decodeWorker->setProxyPaths({});
    DerivedMediaCache::clear();
    m_backgroundStatus = "Cache em disco limpo"; emit backgroundStatusChanged();
}
QVariantList ProjectViewModel::waveformForZoom(const QString& id, double pixelsPerSecond) const {
    const auto found = m_waveformLevels.constFind(id);
    if (found == m_waveformLevels.cend() || !std::isfinite(pixelsPerSecond)) return m_audioWaveforms.value(id).toList();
    const auto* asset = m_project.findAsset(id.toStdString());
    const double needed = asset ? std::max(1.0,asset->duration.toSeconds()*pixelsPerSecond) : 8192;
    const auto& levels = found.value();
    for (auto it = levels.crbegin(); it != levels.crend(); ++it) if (it->size() >= needed) return *it;
    return levels.isEmpty() ? QVariantList{} : levels.front();
}
QVariantList ProjectViewModel::waveformSlice(const QString& assetId, double sourceStartSec, double sourceEndSec, int bucketCount) const {
    QVariantList result;
    if (bucketCount <= 0 || !std::isfinite(sourceStartSec) || !std::isfinite(sourceEndSec) || sourceEndSec <= sourceStartSec)
        return result;
    const auto found = m_waveformLevels.constFind(assetId);
    if (found == m_waveformLevels.cend() || found->isEmpty()) return result;
    const auto* asset = m_project.findAsset(assetId.toStdString());
    const double assetDuration = asset ? std::max(0.001, asset->duration.toSeconds()) : 0.0;
    if (assetDuration <= 0.001) return result;
    const int cols = std::clamp(bucketCount, 1, 1200);
    const double sliceDuration = sourceEndSec - sourceStartSec;
    const auto& levels = found.value();
    const double neededBins = std::max(1.0, cols * (assetDuration / std::max(0.001, sliceDuration)));
    const QVariantList* chosen = &levels.front();
    for (auto it = levels.crbegin(); it != levels.crend(); ++it) {
        if (it->size() >= neededBins) { chosen = &(*it); break; }
    }
    const int n = chosen->size();
    if (n <= 0) return result;
    result.reserve(cols);
    for (int x = 0; x < cols; ++x) {
        const double t0 = std::max(0.0, sourceStartSec + (static_cast<double>(x) / cols) * sliceDuration);
        const double t1 = std::min(assetDuration, sourceStartSec + (static_cast<double>(x + 1) / cols) * sliceDuration);
        const int i0 = std::clamp(static_cast<int>(std::floor((t0 / assetDuration) * n)), 0, n - 1);
        const int i1 = std::clamp(static_cast<int>(std::floor((t1 / assetDuration) * n)), i0, n - 1);
        double peak = 0.0;
        for (int i = i0; i <= i1; ++i) peak = std::max(peak, chosen->at(i).toDouble());
        result.append(peak);
    }
    return result;
}
}
