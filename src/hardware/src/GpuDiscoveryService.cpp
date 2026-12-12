// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "hardware/GpuDiscoveryService.h"

#ifdef _WIN32
#include <windows.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <algorithm>

namespace editor::hardware {

using Microsoft::WRL::ComPtr;

namespace {

std::string wideToUtf8(const wchar_t* wstr) {
    if (!wstr || !*wstr) return {};
    int sizeNeeded = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
    if (sizeNeeded <= 0) return {};
    std::string str(sizeNeeded - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, &str[0], sizeNeeded, nullptr, nullptr);
    return str;
}

}

std::vector<GpuAdapterInfo> GpuDiscoveryService::enumerateAdapters() const {
    std::vector<GpuAdapterInfo> adapters;

    ComPtr<IDXGIFactory1> factory;
    HRESULT hr = CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(factory.GetAddressOf()));
    if (FAILED(hr)) {
        return adapters;
    }

    UINT adapterIndex = 0;
    ComPtr<IDXGIAdapter1> adapter;

    while (true) {
        HRESULT enumHr = factory->EnumAdapters1(adapterIndex++, adapter.ReleaseAndGetAddressOf());
        if (enumHr == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(enumHr) || !adapter) break;

        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc))) {
            GpuAdapterInfo info;
            info.name = wideToUtf8(desc.Description);
            info.vendorId = desc.VendorId;
            info.deviceId = desc.DeviceId;
            info.dedicatedVideoMemoryBytes = desc.DedicatedVideoMemory;
            info.sharedSystemMemoryBytes = desc.SharedSystemMemory;
            info.dedicatedSystemMemoryBytes = desc.DedicatedSystemMemory;

            ULARGE_INTEGER luidInt;
            luidInt.LowPart = desc.AdapterLuid.LowPart;
            luidInt.HighPart = desc.AdapterLuid.HighPart;
            info.luid = luidInt.QuadPart;

            info.isSoftware = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;

            adapters.push_back(std::move(info));
        }
    }

    std::sort(adapters.begin(), adapters.end(), [](const GpuAdapterInfo& a, const GpuAdapterInfo& b) {
        if (a.isSoftware != b.isSoftware) {
            return !a.isSoftware;
        }
        return a.dedicatedVideoMemoryBytes > b.dedicatedVideoMemoryBytes;
    });

    return adapters;
}

std::optional<GpuAdapterInfo> GpuDiscoveryService::getPrimaryHardwareAdapter() const {
    auto adapters = enumerateAdapters();
    for (const auto& adapter : adapters) {
        if (!adapter.isSoftware) {
            return adapter;
        }
    }
    return std::nullopt;
}

}

#else

namespace editor::hardware {

std::vector<GpuAdapterInfo> GpuDiscoveryService::enumerateAdapters() const {
    return {};
}

std::optional<GpuAdapterInfo> GpuDiscoveryService::getPrimaryHardwareAdapter() const {
    return std::nullopt;
}

}

#endif
