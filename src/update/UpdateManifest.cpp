// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "UpdateManifest.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibrary>
#include <QOperatingSystemVersion>
#include <QRegularExpression>
#include <cmath>
#include <limits>

namespace editor::update {
namespace {
struct Sodium {
    QLibrary library{QCoreApplication::applicationDirPath() + "/libsodium.dll"};
    using Init = int (*)();
    using Verify = int (*)(const unsigned char*, const unsigned char*, unsigned long long, const unsigned char*);
    Verify verify = nullptr;
    Sodium() {
        auto init = reinterpret_cast<Init>(library.resolve("sodium_init"));
        verify = reinterpret_cast<Verify>(library.resolve("crypto_sign_verify_detached"));
        if (!init || init() < 0) verify = nullptr;
    }
};
Sodium& sodium() { static Sodium instance; return instance; }
}
bool cryptoAvailable() { return sodium().verify != nullptr; }
bool verifySignature(const QByteArray& bytes, const QByteArray& signature, const QByteArray& publicKey) {
    if (signature.size() != 64 || publicKey.size() != 32 || !cryptoAvailable()) return false;
    return sodium().verify(reinterpret_cast<const unsigned char*>(signature.constData()),
        reinterpret_cast<const unsigned char*>(bytes.constData()), static_cast<unsigned long long>(bytes.size()),
        reinterpret_cast<const unsigned char*>(publicKey.constData())) == 0;
}
bool stableVersion(const QString& text, QVersionNumber* version) {
    static const QRegularExpression syntax("^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)$");
    if (!syntax.match(text).hasMatch()) return false;
    qsizetype end = 0;
    const auto parsed = QVersionNumber::fromString(text, &end);
    if (end != text.size() || parsed.segmentCount() != 3) return false;
    if (version) *version = parsed;
    return true;
}
bool officialUrl(const QUrl& url) {
    const auto host = url.host().toLower();
    return url.isValid() && url.scheme() == "https" && url.userInfo().isEmpty()
        && (url.port(-1) == -1 || url.port() == 443) && url.fragment().isEmpty()
        && (host == "api.github.com" || host == "github.com" || host == "release-assets.githubusercontent.com"
            || host == "objects.githubusercontent.com" || host == "github-releases.githubusercontent.com");
}
bool releaseAssetUrl(const QUrl& url, const QString& repository, const QString& tag) {
    return officialUrl(url) && url.host() == "github.com" && url.query().isEmpty()
        && url.path().startsWith("/" + repository + "/releases/download/" + tag + "/");
}
bool parseManifest(const QByteArray& bytes, Manifest& manifest, QString& error) {
    auto fail = [&](const QString& reason) { error = reason; return false; };
    if (bytes.size() > 65536) return fail("Manifesto excede o limite.");
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) return fail("Manifesto inválido.");
    const auto obj = document.object();
    manifest.version = obj["version"].toString();
    manifest.tag = obj["tag"].toString();
    manifest.fileName = obj["fileName"].toString();
    const double size = obj["size"].toDouble(-1);
    const double build = obj["minimumWindowsBuild"].toDouble(-1);
    const auto hash = obj["sha256"].toString().toLatin1();
    static const QRegularExpression hashSyntax("^[0-9a-f]{64}$");
    if (obj["schema"].toInt() != 1 || obj["platform"].toString() != "windows-x64"
        || !stableVersion(manifest.version) || manifest.tag != "v" + manifest.version
        || manifest.fileName != "Editor-" + manifest.version + "-x64-setup.exe"
        || !std::isfinite(size) || size < 1 || size > 2147483648.0 || std::floor(size) != size
        || build < 10240 || build > std::numeric_limits<int>::max() || std::floor(build) != build
        || !hashSyntax.match(QString::fromLatin1(hash)).hasMatch()) return fail("Manifesto incompatível.");
    manifest.size = static_cast<qint64>(size);
    manifest.minimumWindowsBuild = static_cast<int>(build);
    manifest.sha256 = QByteArray::fromHex(hash);
    return true;
}
bool verifyPayload(const QString& filePath, const Manifest& manifest, QString& error) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly) || file.size() != manifest.size) { error = "Instalador incompleto."; return false; }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file) || hash.result() != manifest.sha256) { error = "Integridade do instalador inválida."; return false; }
    return true;
}
bool supportedWindows(int minimumBuild) {
#ifdef Q_OS_WIN
    const auto os = QOperatingSystemVersion::current();
    return os.majorVersion() >= 10 && os.microVersion() >= minimumBuild;
#else
    Q_UNUSED(minimumBuild);
    return false;
#endif
}
}
