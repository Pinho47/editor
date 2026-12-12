// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QImage>
#include <QMutex>
#include <QMutexLocker>
#include <QtGlobal>

#include <utility>

namespace editor::app {

 
 
class PreviewFrameMailbox final {
public:
    struct Snapshot {
        QImage image;
        quint64 revision{0};
        bool pending{false};
        double time{-1};
        quint64 serial{0};
    };

    void publish(QImage image,double time=-1,quint64 serial=0) {
        QMutexLocker lock(&m_mutex);
        m_image = std::move(image);
        ++m_revision;
        m_pending = true;
        m_time=time; m_serial=serial;
    }

    [[nodiscard]] Snapshot snapshot() const {
        QMutexLocker lock(&m_mutex);
        return Snapshot{m_image, m_revision, m_pending,m_time,m_serial};
    }

     
    bool acknowledge(quint64 revision) {
        QMutexLocker lock(&m_mutex);
        if (!m_pending || revision != m_revision) return false;
        m_pending = false;
        return true;
    }

private:
    mutable QMutex m_mutex;
    QImage m_image;
    quint64 m_revision{0};
    bool m_pending{false};
    double m_time{-1}; quint64 m_serial{0};
};

}  
