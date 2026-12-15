// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QQuickItem>
#include <QSGSimpleTextureNode>
#include <QQuickWindow>
#include <QImage>

#include "PreviewFrameMailbox.h"
#include "PreviewScene.h"
#include <QMutex>
#include <atomic>

namespace editor::app {

class VideoPreviewItem : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(bool nativeReady READ nativeReady NOTIFY nativeReadyChanged)
    Q_PROPERTY(bool presentationActive READ presentationActive NOTIFY presentationActiveChanged)
    Q_PROPERTY(QObject* viewModel READ viewModel WRITE setViewModel NOTIFY viewModelChanged)

public:
    explicit VideoPreviewItem(QQuickItem* parent = nullptr);
    ~VideoPreviewItem() override = default;

    QObject* viewModel() const { return m_viewModel; }
    void setViewModel(QObject* vm);

    Q_INVOKABLE void setFrame(const QImage& frame);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void setScene(const editor::app::PreviewScene& scene);
    Q_INVOKABLE void setFrameAt(const QImage& frame,double time,quint64 serial);
    bool nativeReady() const { return m_nativeReady; }
    bool presentationActive() const { return m_presentationActive; }
signals:
    void nativeReadyChanged();
    void renderingError(const QString& message);
    void scenePresented(double seconds);
    void framePresented(double seconds,quint64 serial);
    void presentationActiveChanged();
    void viewModelChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* updatePaintNodeData) override;

private:
    PreviewFrameMailbox m_frames;
    QMutex m_sceneMutex;
    std::shared_ptr<const PreviewScene> m_scene;
    quint64 m_sceneRevision{0};
    bool m_hasActiveScene{false};
    bool m_nativeReady{false};
    bool m_presentationActive{false};
    void updatePresentationActive();
    std::atomic<double> m_pendingTime{-1};
    std::atomic<quint64> m_pendingSerial{0},m_uploadedCounter{0},m_displayedCounter{0};
    std::atomic<bool> m_pendingWasScene{false};
    QObject* m_viewModel{nullptr};
    QMetaObject::Connection m_vmFrameConnection, m_vmSceneConnection;
    QMetaObject::Connection m_swapConnection,m_visibilityConnection,m_invalidationConnection;
};

}
