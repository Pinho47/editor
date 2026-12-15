// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "core/Result.h"
#include "core/RationalTime.h"
#include <atomic>
#include <memory>
#include <QImage>
struct AVBufferRef;
struct AVFrame;
namespace editor::timeline { class Project; }
namespace editor::app {
class GpuExportRenderer {
public:
    GpuExportRenderer();
    ~GpuExportRenderer();
    core::Result<void> initialize(int width, int height);
    core::Result<bool> render(const timeline::Project& project, const core::RationalTime& time);
    AVBufferRef* frames() const noexcept;
    const AVFrame* frame() const noexcept;
    QImage readbackRgba() const;
    void setCancelFlag(const std::atomic<bool>* cancel) noexcept;
private:
    core::Result<bool> renderComposited(const timeline::Project& project, const core::RationalTime& time);
    struct Impl;
    std::unique_ptr<Impl> m;
};
}
