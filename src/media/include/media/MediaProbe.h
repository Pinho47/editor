// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "media/MediaInfo.h"
#include "core/Result.h"
#include <filesystem>

namespace editor::media {

class MediaProbe {
public:
    MediaProbe() = default;

    [[nodiscard]] core::Result<MediaInfo> probe(const std::filesystem::path& filePath) const;
};

}
