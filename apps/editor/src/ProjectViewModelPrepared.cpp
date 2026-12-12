// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ProjectViewModel.h"
#include "PreparedPreview.h"
#include "TimelineCompositor.h"
#include <QtConcurrent/QtConcurrentRun>
#include <QFileInfo>
#include <algorithm>

namespace editor::app {
QVariantList ProjectViewModel::preparedPreviewRanges() const {
    QVariantList result;
    const auto& seq=m_project.activeSequence();
    const auto size=previewCanvasSize(m_previewQuality=="half"?2:m_previewQuality=="quarter"?4:1);
    for(const auto& range:m_preparedRanges) if(range.size==size) result.append(QVariantMap{{"start",range.start()},{"end",range.end()},
        {"disk",!range.file.isEmpty()},{"width",range.size.width()},{"height",range.size.height()}});
    return result;
}
void ProjectViewModel::updatePreviewMemoryBudget() {
    qint64 occupied=m_rangeReservation;
    for(const auto& range:m_preparedRanges) occupied+=range.bytes();
    const int budget=std::max(64,m_ramLimitMb-static_cast<int>((occupied+1024*1024-1)/(1024*1024)));
    if(m_decodeWorker && m_decodeWorker->ramLimitMb()!=budget) m_decodeWorker->setRamLimitMb(budget);
}
void ProjectViewModel::synchronizePreparedRanges() {
    if(m_decodeWorker) m_decodeWorker->setPreparedRanges(m_preparedRanges);
    updatePreviewMemoryBudget(); emit preparedPreviewRangesChanged();
}
void ProjectViewModel::invalidatePreparedClip(const QString& id) {
    if(m_preparedRanges.empty()) return;
    const timeline::ClipInstance* clip=nullptr;
    for(const auto& track:m_project.activeSequence().tracks) for(const auto& candidate:track.clips)
        if(candidate.id==id.toStdString()) { clip=&candidate; break; }
    if(!clip) return;
    const auto old=m_preparedRanges.size();
    m_preparedRanges.erase(std::remove_if(m_preparedRanges.begin(),m_preparedRanges.end(),[&](const auto& range) {
        return clip->timelineStart.toSeconds()<range.end() && clip->timelineEnd().toSeconds()>range.start();
    }),m_preparedRanges.end());
    if(old!=m_preparedRanges.size()) {
        m_hasBufferedFrame=false; m_lastBufferedFrames.clear(); synchronizePreparedRanges();
    }
}
void ProjectViewModel::validatePreparedRanges() {
    if(m_preparedRanges.empty()) return;
    const auto old=m_preparedRanges.size();
    m_preparedRanges.erase(std::remove_if(m_preparedRanges.begin(),m_preparedRanges.end(),[&](const auto& range) {
        return preparedPreviewKey(m_project,range.start(),range.end(),range.size)!=range.key;
    }),m_preparedRanges.end());
    if(old!=m_preparedRanges.size()) { m_hasBufferedFrame=false; m_lastBufferedFrames.clear(); synchronizePreparedRanges(); }
}
void ProjectViewModel::preparePreviewRange(double start,double end,bool disk) {
    if(m_shutdown || !std::isfinite(start) || !std::isfinite(end) || end<=start || start<0 || start>=totalDurationSeconds()) return;
    if(m_isPlaying) pause();
    m_pendingRange=RangeRequest{start,std::min(end,totalDurationSeconds()),disk};
    if(m_rangeInFlight) m_rangeCancellation->store(true);
    if(m_proxyInFlight) {
        m_proxyCancellation->store(true); m_proxyCancellation=std::make_shared<std::atomic_bool>(false);
        if(!m_activeProxySource.isEmpty() && !m_proxyQueue.contains(m_activeProxySource)) m_proxyQueue.prepend(m_activeProxySource);
    }
    startNextPreparedRange();
}
void ProjectViewModel::prepareSelectedPreview(bool disk) {
    for(const auto& track:m_project.activeSequence().tracks) for(const auto& clip:track.clips)
        if(QString::fromStdString(clip.id)==m_selectedClipId) { preparePreviewRange(clip.timelineStart.toSeconds(),clip.timelineEnd().toSeconds(),disk); return; }
    preparePreviewRange(m_currentTime.toSeconds(),std::min(totalDurationSeconds(),m_currentTime.toSeconds()+5),disk);
}
void ProjectViewModel::cancelPreviewPreparation() {
    m_pendingRange.reset(); m_rangeCancellation->store(true);
    m_proxyCancellation->store(true); m_proxyCancellation=std::make_shared<std::atomic_bool>(false); m_proxyQueue.clear();
    m_backgroundStatus=m_rangeInFlight||m_proxyInFlight?"Cancelando preparação":"Preparação cancelada"; emit backgroundStatusChanged();
}
void ProjectViewModel::startNextPreparedRange() {
    if(m_shutdown || m_rangeInFlight || !m_pendingRange || m_isPlaying || m_isExporting) return;
    const auto request=*m_pendingRange; m_pendingRange.reset();
    const auto& sequence=m_project.activeSequence();
    const auto size=previewCanvasSize(m_previewQuality=="half"?2:m_previewQuality=="quarter"?4:1);
    const qint64 budget=std::max<qint64>(0,std::min<qint64>(1024LL*1024*1024,
        std::min<qint64>(m_ramLimitMb*1024LL*1024/4,(m_ramLimitMb-64LL)*1024*1024)));
    if(!request.disk) {
        m_preparedRanges.erase(std::remove_if(m_preparedRanges.begin(),m_preparedRanges.end(),[](const auto& range) { return static_cast<bool>(range.images); }),m_preparedRanges.end());
        m_rangeReservation=budget; synchronizePreparedRanges();
    }
    const auto snapshot=m_project; const auto epoch=m_documentEpoch;
    m_rangeCancellation=std::make_shared<std::atomic_bool>(false); const auto cancel=m_rangeCancellation;
    m_rangeInFlight=true; m_backgroundStatus="Preparando trecho para reprodução"; emit backgroundStatusChanged();
    auto* watcher=new QFutureWatcher<core::Result<PreparedPreviewRange>>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,epoch] {
        auto result=watcher->result(); watcher->deleteLater(); m_rangeInFlight=false; m_rangeReservation=0;
        if(m_shutdown) return;
        if(epoch==m_documentEpoch) {
            if(result && preparedPreviewKey(m_project,result.value().start(),result.value().end(),result.value().size)==result.value().key) {
                m_preparedRanges.push_back(std::move(result.value()));
                while(m_preparedRanges.size()>8) m_preparedRanges.erase(m_preparedRanges.begin());
                m_backgroundStatus="Trecho pronto para reprodução";
                m_hasBufferedFrame=false; synchronizePreparedRanges(); requestFrameDecode(true);
            } else {
                m_backgroundStatus=result?"O trecho mudou durante a preparação":QString::fromStdString(result.error());
                updatePreviewMemoryBudget();
            }
            emit backgroundStatusChanged();
        } else updatePreviewMemoryBudget();
        if(m_pendingRange) startNextPreparedRange();
        else if(!m_proxyQueue.isEmpty()) m_proxyTimer.start();
    });
    watcher->setFuture(QtConcurrent::run(&m_proxyPool,[this,snapshot,request,size,budget,cancel] {
        return buildPreparedPreview(snapshot,request.start,request.end,size,request.disk,budget,*cancel,m_backgroundPaused);
    }));
}
void ProjectViewModel::discoverPreparedRanges() {
    if(!m_automaticMediaJobs || m_shutdown) return;
    const auto snapshot=m_project; const auto epoch=m_documentEpoch, revision=m_projectRevision;
    auto* watcher=new QFutureWatcher<std::vector<PreparedPreviewRange>>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,epoch,revision] {
        auto ranges=watcher->result(); watcher->deleteLater();
        if(m_shutdown || epoch!=m_documentEpoch || revision!=m_projectRevision || ranges.empty()) return;
        for(auto& range:ranges) if(std::none_of(m_preparedRanges.begin(),m_preparedRanges.end(),[&](const auto& existing) { return existing.key==range.key; })) m_preparedRanges.push_back(std::move(range));
        while(m_preparedRanges.size()>8) m_preparedRanges.erase(m_preparedRanges.begin());
        synchronizePreparedRanges();
    });
    watcher->setFuture(QtConcurrent::run(&m_ioPool,[snapshot] { return discoverPreparedPreviews(snapshot); }));
}
}
