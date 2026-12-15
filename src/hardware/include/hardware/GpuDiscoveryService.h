// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "hardware/GpuAdapterInfo.h"
#include <vector>
#include <optional>

namespace editor::hardware {

class GpuDiscoveryService {
public:
    GpuDiscoveryService() = default;

    [[nodiscard]] std::vector<GpuAdapterInfo> enumerateAdapters() const;
    [[nodiscard]] std::optional<GpuAdapterInfo> getPrimaryHardwareAdapter() const;
};

}
