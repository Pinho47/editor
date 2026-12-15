// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <cstdint>

namespace editor::hardware {

enum class GpuVendor {
    Nvidia,
    Amd,
    Intel,
    MicrosoftSoftware,
    Other
};

struct GpuAdapterInfo {
    std::string name;
    uint32_t vendorId{0};
    uint32_t deviceId{0};
    uint64_t dedicatedVideoMemoryBytes{0};
    uint64_t sharedSystemMemoryBytes{0};
    uint64_t dedicatedSystemMemoryBytes{0};
    uint64_t luid{0};
    bool isSoftware{false};

    [[nodiscard]] GpuVendor vendor() const noexcept {
        switch (vendorId) {
            case 0x10DE: return GpuVendor::Nvidia;
            case 0x1002: return GpuVendor::Amd;
            case 0x8086: return GpuVendor::Intel;
            case 0x1414: return GpuVendor::MicrosoftSoftware;
            default:     return GpuVendor::Other;
        }
    }

    [[nodiscard]] std::string vendorString() const {
        switch (vendor()) {
            case GpuVendor::Nvidia: return "NVIDIA";
            case GpuVendor::Amd:    return "AMD";
            case GpuVendor::Intel:  return "Intel";
            case GpuVendor::MicrosoftSoftware: return "Microsoft (Software)";
            default:                return "Outro";
        }
    }

    [[nodiscard]] uint64_t dedicatedVideoMemoryMB() const noexcept {
        return dedicatedVideoMemoryBytes / (1024 * 1024);
    }
};

}
