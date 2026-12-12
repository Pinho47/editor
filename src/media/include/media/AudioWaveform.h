// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "core/Result.h"

#include <atomic>
#include <filesystem>
#include <vector>

namespace editor::media {

 
 
 
core::Result<std::vector<float>> analyzeAudioWaveform(
    const std::filesystem::path& filePath,
    int bins,
    double durationSeconds,
    const std::atomic_bool* cancellation = nullptr);

}  
