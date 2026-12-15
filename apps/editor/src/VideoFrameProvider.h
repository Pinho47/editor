// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QQuickImageProvider>
#include <QImage>
#include <QMutex>
#include <QColor>

namespace editor::app {

class VideoFrameProvider : public QQuickImageProvider {
public:
    VideoFrameProvider() : QQuickImageProvider(QQuickImageProvider::Image) {

        m_currentFrame = QImage(1280, 720, QImage::Format_RGBA8888);
        m_currentFrame.fill(QColor(20, 20, 20));
    }

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override {
        Q_UNUSED(id);
        Q_UNUSED(requestedSize);
        QMutexLocker locker(&m_mutex);
        if (size) {
            *size = m_currentFrame.size();
        }
        return m_currentFrame;
    }

    void updateFrame(const QImage& newFrame) {
        QMutexLocker locker(&m_mutex);
        m_currentFrame = newFrame;
    }

private:
    QMutex m_mutex;
    QImage m_currentFrame;
};

}
