// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#ifdef _WIN32
#include <d3d11.h>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d11va.h>
}

namespace editor::app {

class D3D11DeviceLock {
public:
    explicit D3D11DeviceLock(const AVFrame* frame) {
        if (!frame || !frame->hw_frames_ctx) return;
        const auto* frames = reinterpret_cast<const AVHWFramesContext*>(frame->hw_frames_ctx->data);
        if (!frames || !frames->device_ctx || frames->device_ctx->type != AV_HWDEVICE_TYPE_D3D11VA) return;
        auto* device = static_cast<AVD3D11VADeviceContext*>(frames->device_ctx->hwctx);
        if (!device || !device->lock || !device->unlock) return;
        device->lock(device->lock_ctx);
        m_device = device;
    }
    ~D3D11DeviceLock() { if (m_device) m_device->unlock(m_device->lock_ctx); }
    D3D11DeviceLock(const D3D11DeviceLock&) = delete;
    D3D11DeviceLock& operator=(const D3D11DeviceLock&) = delete;

private:
    AVD3D11VADeviceContext* m_device{nullptr};
};

}
#endif
