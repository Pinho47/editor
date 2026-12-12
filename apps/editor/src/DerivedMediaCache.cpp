// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "DerivedMediaCache.h"
#include <QCryptographicHash>
#include <QDir>
#include <QHash>
#include <QMutex>
#include <QFileInfo>
#include <QDateTime>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>
#include <algorithm>

namespace editor::app {
QString DerivedMediaCache::root() {
    const QString test = qEnvironmentVariable("EDITOR_TEST_SETTINGS_DIR");
    const QString base = !test.isEmpty() ? test : QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    return QDir(base).absoluteFilePath("derived-v1");
}
QString DerivedMediaCache::sourceKey(const QString& path, const QByteArray& variant) {
    const QFileInfo info(path);
    if (!info.isFile() || !info.isReadable()) return {};
    struct Memo { qint64 size; qint64 modified; QString key; };
    static QMutex memoMutex;
    static QHash<QString, Memo> memo;
    const QString memoKey = path + QLatin1Char('\x1f') + QString::fromLatin1(variant);
    const qint64 size = info.size();
    const qint64 modified = info.lastModified().toMSecsSinceEpoch();
    {
        QMutexLocker lock(&memoMutex);
        const auto found = memo.constFind(memoKey);
        if (found != memo.constEnd() && found->size == size && found->modified == modified) return found->key;
    }
    const QString computed = computeSourceKey(info, path, variant);
    if (!computed.isEmpty()) {
        QMutexLocker lock(&memoMutex);
        if (memo.size() > 4096) memo.clear();
        memo.insert(memoKey, Memo{size, modified, computed});
    }
    return computed;
}
QString DerivedMediaCache::computeSourceKey(const QFileInfo& info, const QString& path, const QByteArray& variant) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(info.canonicalFilePath().toUtf8()); hash.addData(variant);
    hash.addData(QByteArray::number(info.size())); hash.addData(QByteArray::number(info.lastModified().toMSecsSinceEpoch()));
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly)) return {};
    hash.addData(source.read(65536));
    if (info.size() > 65536) { source.seek(std::max<qint64>(0, info.size()-65536)); hash.addData(source.read(65536)); }
    return QString::fromLatin1(hash.result().toHex());
}
QString DerivedMediaCache::path(const QString& key, const QString& extension) {
    static const QRegularExpression validKey("^[a-f0-9]{64}$"), validExtension("^(json|wave|png|mkv)$");
    if (!validKey.match(key).hasMatch() || !validExtension.match(extension).hasMatch()) return {};
    const QFileInfo directory(root());
    if (directory.isSymLink()) return {};
    return QDir(root()).absoluteFilePath(key + "." + extension);
}
QByteArray DerivedMediaCache::read(const QString& key, const QString& extension) {
    QFile file(path(key, extension));
    if (file.fileName().isEmpty() || QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > 16*1024*1024) return {};
    const auto result = file.readAll();
    file.setFileTime(QDateTime::currentDateTimeUtc(), QFileDevice::FileAccessTime);
    return result;
}
bool DerivedMediaCache::write(const QString& key, const QString& extension, const QByteArray& data) {
    const QString destination = path(key, extension);
    if (destination.isEmpty() || !canGenerate()) return false;
    QDir().mkpath(root());
    if (QFileInfo(destination).isSymLink()) return false;
    QSaveFile file(destination);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}
bool DerivedMediaCache::canGenerate() {
    if (QFileInfo(root()).isSymLink()) return false;
    QStorageInfo storage(QFileInfo(root()).exists() ? root() : QFileInfo(root()).absolutePath());
    return storage.isValid() && storage.isReady() && storage.bytesAvailable() > 10LL*1024*1024*1024;
}
void DerivedMediaCache::prune(qint64 maximumBytes) {
    if (QFileInfo(root()).isSymLink()) return;
    auto files = QDir(root()).entryInfoList(QDir::Files | QDir::NoSymLinks, QDir::Time | QDir::Reversed);
    std::stable_sort(files.begin(),files.end(),[](const QFileInfo& a,const QFileInfo& b) {
        return a.lastRead()<b.lastRead();
    });
    static const QRegularExpression managed("^[a-f0-9]{64}\\.(json|wave|png|mkv)$");
    qint64 total = 0;
    for (const auto& file : files) if (managed.match(file.fileName()).hasMatch()) total += file.size();
    for (const auto& file : files) {
        if (total <= maximumBytes) break;
        if (!managed.match(file.fileName()).hasMatch()) continue;
        if (QFile::remove(file.absoluteFilePath())) total -= file.size();
    }
}
void DerivedMediaCache::clear() { prune(0); }
}
