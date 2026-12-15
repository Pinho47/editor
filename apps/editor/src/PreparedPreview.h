// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "PreviewScene.h"
#include "timeline/Project.h"
#include "core/Result.h"
#include <atomic>
#include <functional>
namespace editor::app {
struct PreparedPreviewRange {
    QString key, file;
    QSize size;
    core::Rational fps{30,1};
    int64_t firstFrame{0}, endFrame{0};
    std::shared_ptr<const std::vector<QImage>> images;
    double start() const { return firstFrame/fps.toDouble(); }
    double end() const { return endFrame/fps.toDouble(); }
    qint64 bytes() const { return images ? static_cast<qint64>(images->size())*size.width()*size.height()*4 : 0; }
};
struct PreparedPreviewFrame {
    QString key;
    QImage image;
    NativePreviewFrame native;
};
QString preparedPreviewKey(const timeline::Project& project,double start,double end,QSize size);
core::Result<PreparedPreviewRange> buildPreparedPreview(timeline::Project project,double start,double end,QSize size,
    bool disk,qint64 ramBudget,const std::atomic_bool& canceled,const std::atomic_bool& paused,
    std::function<void(double)> progress = {});
std::vector<PreparedPreviewRange> discoverPreparedPreviews(const timeline::Project& project);
}
Q_DECLARE_METATYPE(editor::app::PreparedPreviewFrame)
