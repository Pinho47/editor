// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "PreviewScene.h"
#include "core/Result.h"
#include <memory>
namespace editor::app {
class GpuPreviewRenderer {
public:
    explicit GpuPreviewRenderer(void* device);
    ~GpuPreviewRenderer();
    core::Result<void*> render(const PreviewScene& scene);
    QImage readback() const;
    void setOutputMipmaps(bool enabled);
    bool outputMipmaps() const;
private:
    struct Impl; std::unique_ptr<Impl> m;
};
}
