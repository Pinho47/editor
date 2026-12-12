// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QMutex>
#include <QThread>
#include <QVariantList>
#include <QWaitCondition>
#include <QString>

#include <atomic>
#include <deque>
#include <memory>
#include <set>

namespace editor::app {

class AudioWaveformWorker final : public QThread {
    Q_OBJECT

public:
    explicit AudioWaveformWorker(QObject* parent = nullptr);

    void request(const QString& assetId,
                 const QString& filePath,
                 int binCount,
                 double durationSeconds);
    void cancelPending();
    void requestStop();

signals:
    void waveformReady(const QString& assetId,
                       const QString& filePath,
                       const QVariantList& peaks);

protected:
    void run() override;

private:
    struct Job {
        QString assetId;
        QString filePath;
        int binCount{0};
        double durationSeconds{0.0};
        std::shared_ptr<std::atomic_bool> cancellation;
    };

    QMutex m_mutex;
    QWaitCondition m_waitCondition;
    std::deque<Job> m_jobs;
    std::set<std::pair<QString, QString>> m_requested;
    std::shared_ptr<std::atomic_bool> m_activeCancellation;
    std::atomic_bool m_stopping{false};
};

}  
