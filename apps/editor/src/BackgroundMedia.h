// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "core/Result.h"
#include "timeline/MediaAsset.h"
#include <QString>
namespace editor::app {
core::Result<timeline::MediaAsset> probeMediaAsset(const QString& path);
QString buildMediaThumbnail(const QString& path);
}
