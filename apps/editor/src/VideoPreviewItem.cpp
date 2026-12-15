// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "VideoPreviewItem.h"
#include "GpuPreviewRenderer.h"
#include "ProjectViewModel.h"
#include <QSGRendererInterface>
#include <QSGTexture>
#include <QMutexLocker>
#include <QThread>
#include <algorithm>
#include <map>

namespace editor::app {
namespace {
class PreviewNode : public QSGSimpleTextureNode {
public:
    std::unique_ptr<GpuPreviewRenderer> renderer;
    void* device{};
    quint64 sceneRevision{0};
    QSize frameSize;
    std::unique_ptr<QSGTexture> cpuTexture;
    std::map<quintptr,std::unique_ptr<QSGTexture>> nativeTextures;
    void setCpuTexture(QSGTexture* value) {
        auto previous=std::move(cpuTexture); cpuTexture.reset(value); setTexture(value);
    }
    ~PreviewNode() override { if (device) releasePreviewDevice(device); }
};
}

VideoPreviewItem::VideoPreviewItem(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents, true);
    connect(this,&QQuickItem::visibleChanged,this,&VideoPreviewItem::updatePresentationActive);
    auto attach=[this](QQuickWindow* surface) {
        disconnect(m_swapConnection); disconnect(m_visibilityConnection); disconnect(m_invalidationConnection);
        if(surface) {
            m_swapConnection=connect(surface,&QQuickWindow::frameSwapped,this,[this] {
                const auto counter=m_uploadedCounter.load();
                if(counter==m_displayedCounter.exchange(counter)) return;
                const double time=m_pendingTime.load(); const quint64 serial=m_pendingSerial.load();
                const bool scene=m_pendingWasScene.load();
                QMetaObject::invokeMethod(this,[this,time,serial,scene] {
                    emit framePresented(time,serial); if(scene) emit scenePresented(time);
                },Qt::QueuedConnection);
            },Qt::DirectConnection);
            m_visibilityConnection=connect(surface,&QWindow::visibilityChanged,this,[this] { updatePresentationActive(); });
            m_invalidationConnection=connect(surface,&QQuickWindow::sceneGraphInvalidated,this,[this] {
                m_nativeReady=false; emit nativeReadyChanged();
            },Qt::QueuedConnection);
        }
        updatePresentationActive();
    };
    connect(this,&QQuickItem::windowChanged,this,attach);
    attach(window());
}
void VideoPreviewItem::updatePresentationActive() {
    const bool active=isVisible() && window() && window()->isVisible() && window()->visibility()!=QWindow::Minimized;
    if(active!=m_presentationActive) { m_presentationActive=active; emit presentationActiveChanged(); }
}

void VideoPreviewItem::setViewModel(QObject* vm) {
    if (m_viewModel == vm) return;
    disconnect(m_vmFrameConnection);
    disconnect(m_vmSceneConnection);
    m_viewModel = vm;
    if (auto* projectVm = qobject_cast<ProjectViewModel*>(vm)) {
        m_vmFrameConnection = connect(projectVm, &ProjectViewModel::frameUpdated, this,
            [this, projectVm](const QImage& frame) {
                setFrameAt(frame, projectVm->previewFramePosition(), projectVm->previewFrameSerial());
            });
        m_vmSceneConnection = connect(projectVm, &ProjectViewModel::sceneUpdated, this,
            &VideoPreviewItem::setScene);
    }
    emit viewModelChanged();
}

void VideoPreviewItem::setFrame(const QImage& frame) {
    setFrameAt(frame,-1,0);
}
void VideoPreviewItem::setFrameAt(const QImage& frame,double time,quint64 serial) {
     
     
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, frame,time,serial]() { setFrameAt(frame,time,serial); },
                                  Qt::QueuedConnection);
        return;
    }
    m_frames.publish(frame,time,serial);
    { QMutexLocker lock(&m_sceneMutex); m_scene.reset(); m_hasActiveScene = false; }
    update();
}

void VideoPreviewItem::setScene(const PreviewScene& scene) {
    if(QThread::currentThread()!=thread()) {
        QMetaObject::invokeMethod(this,[this,scene] { setScene(scene); },Qt::QueuedConnection); return;
    }
    { QMutexLocker lock(&m_sceneMutex); m_scene=std::make_shared<PreviewScene>(scene); ++m_sceneRevision; m_hasActiveScene = true; }
    update();
}

void VideoPreviewItem::clear() {
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this]() { clear(); }, Qt::QueuedConnection);
        return;
    }
    m_frames.publish(QImage());
    { QMutexLocker lock(&m_sceneMutex); m_scene.reset(); m_hasActiveScene = false; }
    update();
}

QSGNode* VideoPreviewItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
    auto* node = static_cast<PreviewNode*>(oldNode);
    if (!node) {
        node = new PreviewNode();
        node->setOwnsTexture(false);
        node->setFiltering(QSGTexture::Linear);
    }
    if (window() && !node->renderer && window()->rendererInterface()->graphicsApi()==QSGRendererInterface::Direct3D11) {
        node->device=window()->rendererInterface()->getResource(window(),QSGRendererInterface::DeviceResource);
        if (node->device && initializePreviewDevice(node->device)) {
            node->renderer=std::make_unique<GpuPreviewRenderer>(node->device);
            node->renderer->setOutputMipmaps(true);
            QMetaObject::invokeMethod(this,[this] { m_nativeReady=true; emit nativeReadyChanged(); },Qt::QueuedConnection);
        }
    }

    std::shared_ptr<const PreviewScene> scene; quint64 revision; bool hasActiveScene = false;
    { QMutexLocker lock(&m_sceneMutex); scene=m_scene; revision=m_sceneRevision; hasActiveScene=m_hasActiveScene; }
    if (scene && revision != node->sceneRevision) {
        node->sceneRevision=revision;
        const auto rendered=node->renderer ? node->renderer->render(*scene) : core::Result<void*>::error("Renderizador D3D11 indisponível");
        if (rendered) {
            const quintptr nativeKey = reinterpret_cast<quintptr>(rendered.value());
            auto& wrapper = node->nativeTextures[nativeKey];
            if (!wrapper || wrapper->textureSize() != scene->size) {
                QQuickWindow::CreateTextureOptions options = QQuickWindow::TextureHasAlphaChannel;
                if (node->renderer->outputMipmaps()) options |= QQuickWindow::TextureHasMipmaps;
                std::unique_ptr<QSGTexture> nextWrapper(
                    QNativeInterface::QSGD3D11Texture::fromNative(
                        rendered.value(), window(), scene->size, options));
                if (nextWrapper) {
                    if (node->renderer->outputMipmaps()) nextWrapper->setMipmapFiltering(QSGTexture::Linear);
                    node->setTexture(nextWrapper.get());
                    wrapper = std::move(nextWrapper);
                } else {
                    QMetaObject::invokeMethod(this,[this] {
                        emit renderingError(QStringLiteral("Não foi possível exibir a textura da prévia pela GPU."));
                    },Qt::QueuedConnection);
                }
            } else if (node->texture() != wrapper.get()) {
                node->setTexture(wrapper.get());
            }
            for (auto it = node->nativeTextures.begin(); it != node->nativeTextures.end();) {
                if (it->first != nativeKey && (!it->second || it->second->textureSize() != scene->size)) {
                    it = node->nativeTextures.erase(it);
                } else {
                    ++it;
                }
            }
            auto* texture = wrapper.get();
            if (texture && node->texture() == texture) {
                node->frameSize = scene->size;
                m_pendingTime.store(scene->time.toSeconds()); m_pendingSerial.store(scene->serial);
                m_pendingWasScene.store(true); ++m_uploadedCounter;
                QMutexLocker lock(&m_sceneMutex);
                if (m_sceneRevision == revision) m_scene.reset();
            }
        } else {
            const auto message=QString::fromStdString(rendered.error());
            { QMutexLocker lock(&m_sceneMutex); if (m_sceneRevision == revision) m_scene.reset(); }
            QMetaObject::invokeMethod(this,[this,message] { emit renderingError(message); },Qt::QueuedConnection);
        }
    }

    const auto frame = m_frames.snapshot();

     
     
    bool uploaded = false;
    if (!hasActiveScene && frame.pending && window()) {
        QImage image = frame.image;
        if (image.isNull()) {
            image = QImage(16, 16, QImage::Format_RGBA8888);
            image.fill(QColor(14, 14, 14));
        }

        if (QSGTexture* texture = window()->createTextureFromImage(image, QQuickWindow::TextureHasMipmaps)) {
            texture->setMipmapFiltering(QSGTexture::Linear);
            node->setCpuTexture(texture);
            node->frameSize=image.size();
            uploaded = true;
            m_pendingTime.store(frame.time); m_pendingSerial.store(frame.serial);
            m_pendingWasScene.store(false); ++m_uploadedCounter;
        }
    } else if (!node->texture() && window()) {
        QImage blank(16, 16, QImage::Format_RGBA8888);
        blank.fill(QColor(14, 14, 14));
        if (QSGTexture* texture = window()->createTextureFromImage(blank)) {
            node->setCpuTexture(texture);
        }
    }

    if (uploaded) {
         
         
        m_frames.acknowledge(frame.revision);
    }

    QRectF b = boundingRect();
    if (node->texture() && b.width() > 0 && b.height() > 0) {
        QSizeF texSize = node->frameSize.isValid() ? node->frameSize : node->texture()->textureSize();
        if (texSize.width() > 0 && texSize.height() > 0) {
            qreal scale = std::min(b.width() / texSize.width(), b.height() / texSize.height());
            qreal fitW = texSize.width() * scale;
            qreal fitH = texSize.height() * scale;
            qreal fitX = b.x() + (b.width() - fitW) / 2.0;
            qreal fitY = b.y() + (b.height() - fitH) / 2.0;
            node->setRect(QRectF(fitX, fitY, fitW, fitH));
        } else {
            node->setRect(b);
        }
    } else {
        node->setRect(b);
    }

    return node;
}

}
