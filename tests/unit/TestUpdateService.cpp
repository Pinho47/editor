// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "UpdateService.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QLibrary>
#include <cstring>
#include <iostream>
#include <stdexcept>
using namespace editor::update;
static void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
static bool waitFor(const std::function<bool()>& predicate) {
    QElapsedTimer timer; timer.start();
    while (!predicate() && timer.elapsed() < 3000) { QCoreApplication::processEvents(); QThread::msleep(1); }
    return predicate();
}
struct Response { QByteArray bytes; int code = 200; QUrl redirect; };
class Reply final : public QNetworkReply {
    QByteArray m_bytes; qint64 m_position = 0;
public:
    Reply(const QNetworkRequest& request, Response response, QObject* parent) : QNetworkReply(parent), m_bytes(response.bytes) {
        setRequest(request); setUrl(request.url()); open(QIODevice::ReadOnly);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response.code);
        if (!response.redirect.isEmpty()) setAttribute(QNetworkRequest::RedirectionTargetAttribute, response.redirect);
        QTimer::singleShot(5, this, [this] { if (isFinished()) return; emit readyRead(); setFinished(true); emit finished(); });
    }
    void abort() override { if (!isFinished()) { setError(OperationCanceledError, "cancelled"); setFinished(true); emit finished(); } }
    qint64 bytesAvailable() const override { return m_bytes.size() - m_position + QNetworkReply::bytesAvailable(); }
    qint64 readData(char* data, qint64 size) override {
        const auto count = qMin(size, m_bytes.size() - m_position);
        if (count <= 0) return -1;
        std::memcpy(data, m_bytes.constData() + m_position, size_t(count)); m_position += count; return count;
    }
};
class Network final : public QNetworkAccessManager {
public:
    QMap<QString, Response> responses;
    int requests = 0;
    QNetworkReply* createRequest(Operation, const QNetworkRequest& request, QIODevice*) override {
        ++requests;
        return new Reply(request, responses.value(request.url().toString(), {{}, 404, {}}), this);
    }
};
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv); app.setOrganizationName("EditorTests"); app.setApplicationName("UpdaterTests");
    try {
        require(stableVersion("1.10.2") && !stableVersion("1.2") && !stableVersion("01.2.3") && !stableVersion("1.2.3-beta"), "Version parsing");
        require(!officialUrl(QUrl("http://github.com/a/b")) && !officialUrl(QUrl("https://github.com.attacker.test/a"))
            && !officialUrl(QUrl("https://user@github.com/a")), "URL restrictions");
        const QByteArray payload("verified installer fixture");
        const QJsonObject manifest{{"schema", 1}, {"version", "0.2.0"}, {"tag", "v0.2.0"}, {"platform", "windows-x64"},
            {"fileName", "Editor-0.2.0-x64-setup.exe"}, {"size", payload.size()}, {"minimumWindowsBuild", 10240},
            {"sha256", QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex())}};
        const auto bytes = QJsonDocument(manifest).toJson(QJsonDocument::Compact);
        Manifest parsed; QString error;
        require(parseManifest(bytes, parsed, error), "Manifest rejected");
        auto invalid = manifest; invalid["fileName"] = "../setup.exe";
        require(!parseManifest(QJsonDocument(invalid).toJson(), parsed, error), "Traversal accepted");
        invalid = manifest; invalid["size"] = 1.5;
        require(!parseManifest(QJsonDocument(invalid).toJson(), parsed, error), "Fractional size accepted");
        const auto signature = QByteArray(64, 's');
        QByteArray realSignature, realPublic;
        if (cryptoAvailable()) {
            QByteArray secret(64, 0); realPublic.resize(32);
            QLibrary sodium(QCoreApplication::applicationDirPath() + "/libsodium.dll");
            using KeyPair = int (*)(unsigned char*, unsigned char*);
            auto pair = reinterpret_cast<KeyPair>(sodium.resolve("crypto_sign_keypair"));
            require(pair && pair(reinterpret_cast<unsigned char*>(realPublic.data()), reinterpret_cast<unsigned char*>(secret.data())) == 0,
                "Ephemeral key generation failed");
            using Sign = int (*)(unsigned char*, unsigned long long*, const unsigned char*, unsigned long long, const unsigned char*);
            auto sign = reinterpret_cast<Sign>(sodium.resolve("crypto_sign_detached"));
            require(sign != nullptr, "Real signing backend unavailable");
            realSignature.resize(64); unsigned long long length = 0;
            require(sign(reinterpret_cast<unsigned char*>(realSignature.data()), &length,
                reinterpret_cast<const unsigned char*>(bytes.constData()), static_cast<unsigned long long>(bytes.size()),
                reinterpret_cast<const unsigned char*>(secret.constData())) == 0 && length == 64, "Manifest signing failed");
            require(verifySignature(bytes, realSignature, realPublic), "Real manifest signature rejected");
        }
        auto verifier = [bytes, signature](const QByteArray& body, const QByteArray& sig, const QByteArray&) { return body == bytes && sig == signature; };
        const QString api = "https://api.github.com/repos/example/editor/releases/latest";
        const QString base = "https://github.com/example/editor/releases/download/v0.2.0/";
        auto release = [&] {
            QJsonArray assets;
            for (const QString& name : {QString("update-manifest.json"), QString("update-manifest.sig"), QString("Editor-0.2.0-x64-setup.exe")})
                assets.append(QJsonObject{{"name", name}, {"browser_download_url", base + name}});
            return QJsonObject{{"tag_name", "v0.2.0"}, {"draft", false}, {"prerelease", false}, {"assets", assets}, {"body", "Release notes"}};
        };
        for (const QString& scenario : {QString("success"), QString("hash"), QString("signature"), QString("prerelease"),
            QString("rate"), QString("redirect"), QString("cancel"), QString("export"), QString("export-manual"), QString("old"), QString("real-crypto")}) {
            if (scenario == "real-crypto" && realSignature.isEmpty()) continue;
            QTemporaryDir temp;
            Network network;
            auto metadata = release();
            if (scenario == "prerelease") metadata["prerelease"] = true;
            network.responses[api] = {QJsonDocument(metadata).toJson()};
            network.responses[base + "update-manifest.json"] = {bytes};
            network.responses[base + "update-manifest.sig"] = {scenario == "signature" ? QByteArray(64, 'x') : signature};
            if (scenario == "real-crypto") network.responses[base + "update-manifest.sig"] = {realSignature};
            network.responses[base + "Editor-0.2.0-x64-setup.exe"] = {scenario == "hash" ? QByteArray(payload.size(), 'x') : payload};
            if (scenario == "rate") network.responses[api] = {{}, 429};
            if (scenario == "redirect") network.responses[api] = {{}, 302, QUrl("https://attacker.test/payload")};
            UpdateConfig config{"example/editor", QByteArray(32, 'p'), scenario == "old" ? "1.0.0" : "0.1.0", temp.path() + "/cache", true};
            if (scenario == "real-crypto") config.publicKey = realPublic;
            const auto settings = temp.filePath("settings.ini");
            UpdateService::SignatureVerifier chosenVerifier = scenario == "real-crypto" ? UpdateService::SignatureVerifier(verifySignature) : verifier;
            UpdateService service(config, nullptr, &network, chosenVerifier, settings);
            require(service.available(), "Configured service unavailable");
            if (scenario == "export-manual") service.setAutomaticDownloads(false);
            if (scenario == "export" || scenario == "export-manual") service.setExporting(true);
            service.check();
            if (scenario == "cancel") {
                require(waitFor([&] { return service.state() == "downloading"; }), "Download did not begin");
                service.cancel();
                require(service.state() == "cancelled", "Cancel failed");
            } else if (scenario == "export" || scenario == "export-manual") {
                require(waitFor([&] { return service.state() == "paused"; }), "Export did not defer download");
                service.setExporting(false);
                require(waitFor([&] { return service.state() == "ready"; }), "Download did not resume after export");
            } else if (scenario == "old") {
                require(waitFor([&] { return service.state() == "current"; }), "Downgrade offered");
                require(network.requests == 1, "Downgrade downloaded");
            } else if (scenario == "success" || scenario == "real-crypto") {
                require(waitFor([&] { return service.state() == "ready"; }), "Download not verified");
                require(service.progress() == 1, "Progress incomplete");
                service.setAutomaticDownloads(false);
                UpdateService restored(config, nullptr, &network, chosenVerifier, settings);
                require(restored.state() == "ready" && !restored.automaticDownloads(), "Ready state/preferences not restored");
                if (scenario == "real-crypto") {
                    bool closed = false;
                    QObject::connect(&service, &UpdateService::helperReady, &service, [&] { closed = true; });
                    service.prepareInstall();
                    require(waitFor([&] { return service.state() == "ready"; }) && !closed,
                        "Rejected test handoff closed the host app");
                }
            } else {
                require(waitFor([&] { return service.state() == "error"; }), "Invalid update not rejected");
                if (scenario == "rate") { const int count = network.requests; service.check(); require(network.requests == count, "Rate limit ignored"); }
            }
            std::cout << "[Updater] " << scenario.toStdString() << " OK\n";
        }
        QTemporaryDir temp;
        Network network;
        UpdateService disabled({}, nullptr, &network, verifier, temp.filePath("settings.ini"));
        disabled.start(); disabled.check(); disabled.prepareInstall();
        require(!disabled.available() && network.requests == 0, "Disabled build used network");
        const auto pk = QByteArray::fromHex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
        const auto sig = QByteArray::fromHex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b");
        if (cryptoAvailable()) require(verifySignature({}, sig, pk), "RFC8032 signature rejected");
        else std::cout << "[Updater] Real Ed25519 positive test unavailable: libsodium.dll not installed; release self-test is mandatory\n";
        require(!verifySignature("tampered", sig, pk), "Invalid signature accepted");
        std::cout << "[Updater] PASS\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << "[Updater] FAIL " << error.what() << '\n'; return 1; }
}
