// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PreviewScene.h"
#include "D3D11DeviceLock.h"
#include <QMutex>
#include <QMutexLocker>
#include <cstdint>
#include <vector>
#include <memory>
#ifdef _WIN32
#include <d3d11.h>
#include <d3d10.h>
#endif
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/buffer.h>
#include <libavutil/hwcontext.h>
#ifdef _WIN32
#include <libavutil/hwcontext_d3d11va.h>
#endif
}
namespace editor::app {
namespace {
QMutex deviceMutex;
AVBufferRef* previewDevice{};
void* deviceIdentity{};
#ifdef _WIN32
struct NativeTextureEntry {
    ID3D11Texture2D* texture{nullptr};
    void* device{nullptr};
    UINT width{0};
    UINT height{0};
    DXGI_FORMAT format{DXGI_FORMAT_UNKNOWN};
    UINT bindFlags{0};
    uint64_t lastUsed{0};
};
struct NativeTexturePool {
    QMutex mutex;
    std::vector<NativeTextureEntry> available;
    uint64_t clock{0};
    void clear(void* onlyDevice = nullptr) {
        std::vector<ID3D11Texture2D*> doomed;
        {
            QMutexLocker lock(&mutex);
            for (auto it = available.begin(); it != available.end();) {
                if (!onlyDevice || it->device == onlyDevice) {
                    doomed.push_back(it->texture);
                    it = available.erase(it);
                } else {
                    ++it;
                }
            }
        }
        for (auto* texture : doomed) texture->Release();
    }
    ~NativeTexturePool() { clear(); }
};
const std::shared_ptr<NativeTexturePool>& nativeTexturePool() {
    static const auto pool = std::make_shared<NativeTexturePool>();
    return pool;
}
#endif
}
NativePreviewFrame retainNativePreviewFrame(const AVFrame* source) {
    NativePreviewFrame result;
    if (!source) return result;
#ifdef _WIN32
    if(source->format==AV_PIX_FMT_D3D11 && source->data[0] && source->hw_frames_ctx) {
        const auto& pool = nativeTexturePool();
        auto* input=reinterpret_cast<ID3D11Texture2D*>(source->data[0]);
        ID3D11Device* device=nullptr; input->GetDevice(&device);
        D3D11_TEXTURE2D_DESC desc{}; input->GetDesc(&desc); desc.ArraySize=1;
        ID3D11Texture2D* output=nullptr;
        std::vector<ID3D11Texture2D*> stale;
        {
            QMutexLocker lock(&pool->mutex);
            const uint64_t now = ++pool->clock;
            for(auto it=pool->available.begin();it!=pool->available.end();++it) {
                const bool matches = it->device == device && it->width == desc.Width && it->height == desc.Height
                    && it->format == desc.Format && it->bindFlags == desc.BindFlags;
                if(matches) { output = it->texture; pool->available.erase(it); break; }
            }
            if (!output) {
                for (auto it = pool->available.begin(); it != pool->available.end();) {
                    if (it->device != device || (now - it->lastUsed) > 48) {
                        stale.push_back(it->texture);
                        it = pool->available.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
        }
        for (auto* texture : stale) texture->Release();
        if(!output && FAILED(device->CreateTexture2D(&desc,nullptr,&output))) { device->Release(); return {}; }
        ID3D11DeviceContext* context=nullptr; device->GetImmediateContext(&context);
        {
            const D3D11DeviceLock deviceLock(source);
            context->CopySubresourceRegion(output,0,0,0,0,input,
                static_cast<UINT>(reinterpret_cast<uintptr_t>(source->data[1])),nullptr);
        }
        context->Release();
        AVFrame* frame=av_frame_alloc();
        if(!frame) { device->Release(); output->Release(); return {}; }
        struct Owner {
            ID3D11Texture2D* texture;
            void* device;
            UINT width;
            UINT height;
            DXGI_FORMAT format;
            UINT bindFlags;
            std::shared_ptr<NativeTexturePool> pool;
        };
        auto* owner=new Owner{output, device, desc.Width, desc.Height, desc.Format, desc.BindFlags, pool};
        device->Release();
        frame->buf[0]=av_buffer_create(reinterpret_cast<uint8_t*>(output),1,[](void* opaque,uint8_t*) {
            std::unique_ptr<Owner> owner(static_cast<Owner*>(opaque));
            bool released = true;
            {
                QMutexLocker lock(&owner->pool->mutex);
                if(owner->pool->available.size() < 16) {
                    owner->pool->available.push_back({owner->texture, owner->device, owner->width, owner->height,
                                                      owner->format, owner->bindFlags, owner->pool->clock});
                    released = false;
                }
            }
            if (released) owner->texture->Release();
        },owner,0);
        if(!frame->buf[0]) { delete owner; output->Release(); av_frame_free(&frame); return {}; }
        av_frame_copy_props(frame,source);
        frame->format=source->format; frame->width=source->width; frame->height=source->height;
        frame->hw_frames_ctx=av_buffer_ref(source->hw_frames_ctx);
        frame->data[0]=reinterpret_cast<uint8_t*>(output); frame->data[1]=nullptr;
        result.frame=std::shared_ptr<AVFrame>(frame,[](AVFrame* value) { av_frame_free(&value); });
        result.bytes=static_cast<qint64>(desc.Width)*desc.Height*(desc.Format==DXGI_FORMAT_P010?6:3)/2;
        return result;
    }
#endif
    result.frame = std::shared_ptr<AVFrame>(av_frame_clone(source),[](AVFrame* frame) { av_frame_free(&frame); });
    result.bytes = static_cast<qint64>(source->width)*source->height*2;
    return result;
}
AVBufferRef* sharedPreviewDevice() { QMutexLocker lock(&deviceMutex); return previewDevice ? av_buffer_ref(previewDevice) : nullptr; }
bool initializePreviewDevice(void* device) {
#ifdef _WIN32
    QMutexLocker lock(&deviceMutex);
    if (previewDevice && deviceIdentity == device) return true;
    av_buffer_unref(&previewDevice); deviceIdentity = nullptr;
    AVBufferRef* context = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
    if (!context) return false;
    auto* hw = reinterpret_cast<AVD3D11VADeviceContext*>(reinterpret_cast<AVHWDeviceContext*>(context->data)->hwctx);
    hw->device = static_cast<ID3D11Device*>(device); hw->device->AddRef();
    ID3D10Multithread* multithread = nullptr;
    ID3D11DeviceContext* immediate = nullptr; hw->device->GetImmediateContext(&immediate);
    if (immediate && SUCCEEDED(immediate->QueryInterface(__uuidof(ID3D10Multithread),reinterpret_cast<void**>(&multithread)))) {
        multithread->SetMultithreadProtected(TRUE); multithread->Release();
    }
    if (immediate) immediate->Release();
    if (av_hwdevice_ctx_init(context) < 0) { av_buffer_unref(&context); return false; }
    previewDevice = context; deviceIdentity = device; return true;
#else
    (void)device; return false;
#endif
}
void releaseNativePreviewTexturePool() {
#ifdef _WIN32
    nativeTexturePool()->clear();
#endif
}
void releasePreviewDevice(void* device) {
    {
        QMutexLocker lock(&deviceMutex);
        if (deviceIdentity == device) { av_buffer_unref(&previewDevice); deviceIdentity = nullptr; }
    }
#ifdef _WIN32
    nativeTexturePool()->clear(device);
#else
    (void)device;
#endif
}
}
