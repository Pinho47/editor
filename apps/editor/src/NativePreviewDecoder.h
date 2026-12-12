// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "PreviewScene.h"
#include "core/Result.h"
#include <QString>
#include <functional>
namespace editor::app {
class NativePreviewDecoder {
public:
    NativePreviewDecoder(QString file, AVBufferRef* device);
    ~NativePreviewDecoder();
    core::Result<NativePreviewFrame> frameAt(double seconds, std::function<bool()> canceled = {});
private:
    struct Impl; std::unique_ptr<Impl> m;
};
QImage nativePreviewImage(const NativePreviewFrame& frame,QSize size);
}
