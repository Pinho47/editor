// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QString>
#include <QByteArray>
#include <QFileInfo>
#include <atomic>
#include <functional>
#include "core/Result.h"

namespace editor::app {
class DerivedMediaCache {
public:
    static QString root();
    static QString sourceKey(const QString& path, const QByteArray& variant);
    static QString path(const QString& key, const QString& extension);
    static QByteArray read(const QString& key, const QString& extension);
    static bool write(const QString& key, const QString& extension, const QByteArray& data);
    static bool canGenerate();
    static void prune(qint64 maximumBytes = 50LL * 1024 * 1024 * 1024);
    static void clear();
private:
    static QString computeSourceKey(const QFileInfo& info, const QString& path, const QByteArray& variant);
};
core::Result<QString> generateVideoProxy(const QString& source,
    const std::atomic_bool& canceled, const std::atomic_bool& paused,
    std::function<void(double)> progress = {});
}
