// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "core/Result.h"
#include <memory>

struct AVBufferRef;
struct AVFrame;

namespace editor::exporter {
class D3D11VideoProcessor {
public:
    D3D11VideoProcessor();
    ~D3D11VideoProcessor();
    D3D11VideoProcessor(const D3D11VideoProcessor&) = delete;
    D3D11VideoProcessor& operator=(const D3D11VideoProcessor&) = delete;
    core::Result<void> initialize(int width, int height);
    core::Result<void> process(const AVFrame* source, int x, int y, int width, int height, AVFrame* output);
    AVBufferRef* device() const noexcept;
    AVBufferRef* frames() const noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> m;
};
}
