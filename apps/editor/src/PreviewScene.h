// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QImage>
#include <QSize>
#include <QMetaType>
#include <memory>
#include <vector>
#include "timeline/ClipInstance.h"
struct AVFrame;
struct AVBufferRef;
namespace editor::app {
struct NativePreviewFrame {
    std::shared_ptr<AVFrame> frame;
    qint64 bytes{0};
};
struct PreviewLayer {
    timeline::ClipInstance clip;
    QImage image;
    NativePreviewFrame native;
    QSize mediaSize;
};
struct PreviewScene {
    quint64 serial{0};
    QSize size, referenceSize;
    core::RationalTime time;
    std::vector<PreviewLayer> layers;
};
NativePreviewFrame retainNativePreviewFrame(const AVFrame* frame);
AVBufferRef* sharedPreviewDevice();
bool initializePreviewDevice(void* d3dDevice);
void releasePreviewDevice(void* d3dDevice);
void releaseNativePreviewTexturePool();
}
Q_DECLARE_METATYPE(editor::app::NativePreviewFrame)
Q_DECLARE_METATYPE(editor::app::PreviewScene)
