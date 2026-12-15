// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QByteArray>
#include <QString>
#include <QUrl>
#include <QVersionNumber>

namespace editor::update {
struct Manifest {
    QString version;
    QString tag;
    QString fileName;
    qint64 size = 0;
    QByteArray sha256;
    int minimumWindowsBuild = 0;
};
bool stableVersion(const QString& text, QVersionNumber* version = nullptr);
bool officialUrl(const QUrl& url);
bool releaseAssetUrl(const QUrl& url, const QString& repository, const QString& tag);
bool verifySignature(const QByteArray& bytes, const QByteArray& signature, const QByteArray& publicKey);
bool cryptoAvailable();
bool parseManifest(const QByteArray& bytes, Manifest& manifest, QString& error);
bool verifyPayload(const QString& filePath, const Manifest& manifest, QString& error);
bool supportedWindows(int minimumBuild);
}
