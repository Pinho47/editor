// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "AudioWaveformWorker.h"

#include "media/AudioWaveform.h"
#include "DerivedMediaCache.h"
#include <QDataStream>
#include <QIODevice>

#include <QMutexLocker>

#include <utility>

namespace editor::app {

AudioWaveformWorker::AudioWaveformWorker(QObject* parent)
    : QThread(parent) {}

void AudioWaveformWorker::request(const QString& assetId,
                                  const QString& filePath,
                                  int binCount,
                                  double durationSeconds) {
    if (assetId.isEmpty() || filePath.isEmpty() || m_stopping.load()) return;
    QMutexLocker lock(&m_mutex);
    const auto key = std::make_pair(assetId, filePath);
    if (!m_requested.insert(key).second) return;
    m_jobs.push_back({assetId, filePath, binCount, durationSeconds,
                      std::make_shared<std::atomic_bool>(false)});
    m_waitCondition.wakeOne();
}

void AudioWaveformWorker::cancelPending() {
    QMutexLocker lock(&m_mutex);
    if (m_activeCancellation) m_activeCancellation->store(true);
    for (auto& job : m_jobs) job.cancellation->store(true);
    m_jobs.clear();
    m_requested.clear();
}

void AudioWaveformWorker::requestStop() {
    m_stopping.store(true);
    QMutexLocker lock(&m_mutex);
    if (m_activeCancellation) m_activeCancellation->store(true);
    for (auto& job : m_jobs) job.cancellation->store(true);
    m_jobs.clear();
    m_waitCondition.wakeAll();
}

void AudioWaveformWorker::run() {
    while (!m_stopping.load()) {
        Job job;
        {
            QMutexLocker lock(&m_mutex);
            while (m_jobs.empty() && !m_stopping.load()) {
                m_waitCondition.wait(&m_mutex);
            }
            if (m_stopping.load()) break;
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
            m_activeCancellation = job.cancellation;
        }

        const QString cacheKey = DerivedMediaCache::sourceKey(job.filePath,
            QByteArray("waveform-v1-") + QByteArray::number(job.binCount));
        const auto cached = DerivedMediaCache::read(cacheKey,"wave");
        QVariantList peaks;
        if (!cached.isEmpty()) {
            QDataStream input(cached);
            input.setVersion(QDataStream::Qt_6_8);
            quint32 count = 0; input >> count;
            if (count == static_cast<quint32>(job.binCount) && count <= 500000) {
                peaks.reserve(count);
                for (quint32 i = 0; i < count; ++i) { float peak; input >> peak; peaks.append(peak); }
                if (input.status() != QDataStream::Ok) peaks.clear();
            }
        }
        if (!peaks.isEmpty()) {
            if (!m_stopping.load() && !job.cancellation->load()) emit waveformReady(job.assetId,job.filePath,peaks);
            continue;
        }
        const auto result = media::analyzeAudioWaveform(
            std::filesystem::path(job.filePath.toStdU16String()),
            job.binCount,
            job.durationSeconds,
            job.cancellation.get());
        {
            QMutexLocker lock(&m_mutex);
            if (m_activeCancellation == job.cancellation) m_activeCancellation.reset();
        }
        if (!result.isOk() || m_stopping.load() || job.cancellation->load()) continue;

        peaks.reserve(static_cast<qsizetype>(result.value().size()));
        for (const float peak : result.value()) peaks.append(peak);
        QByteArray serialized;
        QDataStream output(&serialized,QIODevice::WriteOnly);
        output.setVersion(QDataStream::Qt_6_8);
        output << static_cast<quint32>(result.value().size());
        for (const float peak : result.value()) output << peak;
        DerivedMediaCache::write(cacheKey,"wave",serialized);
        emit waveformReady(job.assetId, job.filePath, peaks);
    }
}

}  
