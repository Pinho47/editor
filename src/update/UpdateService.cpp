// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "UpdateService.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QUuid>
#include <utility>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace editor::update {
namespace {
bool save(const QString& path, const QByteArray& data) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}
}
UpdateService::UpdateService(UpdateConfig config, QObject* parent, QNetworkAccessManager* network,
    SignatureVerifier verifier, QString settingsFile)
    : QObject(parent), m_config(std::move(config)), m_network(network ? network : new QNetworkAccessManager(this)),
      m_verify(std::move(verifier)), m_settings(settingsFile.isEmpty()
          ? std::make_unique<QSettings>() : std::make_unique<QSettings>(settingsFile, QSettings::IniFormat)) {
    static const QRegularExpression repo("^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$");
    m_available = m_config.installed && repo.match(m_config.repository).hasMatch()
        && m_config.publicKey.size() == 32 && stableVersion(m_config.currentVersion);
    if (auto function = m_verify.target<decltype(&verifySignature)>(); function && *function == verifySignature)
        m_available = m_available && cryptoAvailable();
    status(m_available ? "idle" : "disabled", m_available ? "Pronto para verificar atualizações."
        : "Atualizações remotas não configuradas neste build ou instalação.");
    if (m_available) {
        const auto cached = m_settings->value("updates/readyAttempt").toString();
        const auto cacheRoot = QFileInfo(m_config.cacheDirectory).canonicalFilePath();
        if (!cacheRoot.isEmpty() && QFileInfo(cached).canonicalFilePath().startsWith(cacheRoot + "/")
            && QFileInfo(cached).absolutePath() == cacheRoot) {
            QFile manifest(cached + "/update-manifest.json"), signature(cached + "/update-manifest.sig");
            if (manifest.open(QIODevice::ReadOnly) && manifest.size() <= 65536 && signature.open(QIODevice::ReadOnly) && signature.size() == 64) {
                const auto bytes = manifest.readAll(), sig = signature.readAll();
                QString error; Manifest parsed;
                if (m_verify(bytes, sig, m_config.publicKey) && parseManifest(bytes, parsed, error)
                    && QVersionNumber::fromString(parsed.version) > QVersionNumber::fromString(m_config.currentVersion)
                    && supportedWindows(parsed.minimumWindowsBuild) && verifyPayload(cached + "/" + parsed.fileName, parsed, error)) {
                    m_manifest = parsed; m_manifestBytes = bytes; m_signature = sig; m_attempt = cached; m_progress = 1;
                    status("ready", "Atualização verificada e pronta para instalar.");
                }
            }
        }
    }
    m_schedule.setInterval(3600000);
    if (m_available) {
        QFile previous(m_config.cacheDirectory + "/last-result.json");
        if (previous.open(QIODevice::ReadOnly) && previous.size() < 16384) {
            const auto result = QJsonDocument::fromJson(previous.readAll()).object();
            if (result.contains("success") && !result["success"].toBool())
                m_message = "A última instalação não foi concluída. Você pode tentar novamente ou reparar pelo instalador.";
        }
    }
    connect(&m_schedule, &QTimer::timeout, this, [this] { check(false); });
}
bool UpdateService::automaticDownloads() const { return m_settings->value("updates/automaticDownloads", true).toBool(); }
void UpdateService::setAutomaticDownloads(bool enabled) {
    m_settings->setValue("updates/automaticDownloads", enabled);
    if (!enabled && m_state == "downloading") cancel();
    emit changed();
}
void UpdateService::start() {
    if (!m_available) return;
    m_schedule.start();
    m_startupCheck = true;  // ao abrir o editor sempre verifica, sem esperar 24 h
    QTimer::singleShot(5000, this, [this] { check(false); });
}
void UpdateService::status(const QString& state, const QString& message) {
    m_state = state; m_message = message;
    if (m_available && !m_config.cacheDirectory.isEmpty() && QDir().mkpath(m_config.cacheDirectory)) {
        const auto path = m_config.cacheDirectory + "/update.log";
        if (QFileInfo(path).size() > 262144) {
            QFile::remove(path + ".previous"); QFile::rename(path, path + ".previous");
        }
        QFile log(path);
        if (log.open(QIODevice::WriteOnly | QIODevice::Append))
            log.write((QDateTime::currentDateTimeUtc().toString(Qt::ISODate) + " " + state + " " + message + "\n").toUtf8());
    }
    emit changed();
}
void UpdateService::fail(const QString& error) { status("error", error); }
void UpdateService::setExporting(bool exporting) {
    if (m_exporting == exporting) return;
    m_exporting = exporting;
    if (exporting && m_state == "downloading") {
        cancel(); status("paused", "Download pausado durante a exportação.");
    } else if (!exporting && m_state == "paused" && (automaticDownloads() || m_manual)) download();
    emit changed();
}
void UpdateService::cancel() {
    if (m_state == "preparing" || m_state == "installing") return;
    m_cancelled = true;
    if (m_reply) { m_reply->disconnect(this); m_reply->abort(); m_reply->deleteLater(); m_reply = nullptr; }
    if (m_state != "disabled" && m_state != "installing") status("cancelled", "Download ou verificação cancelados.");
}
void UpdateService::retry() {
    if (m_reply || m_state == "ready" || m_state == "installing" || m_state == "preparing" || m_state == "verifying") return;
    m_manual = true;
    if (m_settings->value("updates/retryAfter", 0).toLongLong() > QDateTime::currentSecsSinceEpoch()) {
        fail("Aguarde o prazo do GitHub antes de tentar novamente."); return;
    }
    if (m_retryDownload && !m_manifestBytes.isEmpty()) download(); else check(true);
}
void UpdateService::fetch(QUrl url, qsizetype limit, std::function<void(QByteArray)> done) {
    request(url, 0, limit, std::move(done));
}
void UpdateService::request(QUrl url, int redirects, qsizetype limit, std::function<void(QByteArray)> done) {
    if (!officialUrl(url) || redirects > 5) { fail("Destino de atualização inválido."); return; }
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Editor/" + m_config.currentVersion);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(30000);
    auto* reply = m_network->get(request);
    reply->setReadBufferSize(65536);
    QTimer::singleShot(30000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
    m_reply = reply;
    auto body = std::make_shared<QByteArray>();
    connect(reply, &QNetworkReply::readyRead, this, [reply, body, limit] {
        body->append(reply->readAll());
        if (body->size() > limit) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, body, limit, redirects, done = std::move(done)]() mutable {
        reply->deleteLater();
        if (m_reply != reply || m_cancelled) return;
        m_reply = nullptr;
        body->append(reply->readAll());
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (code == 403 || code == 429) {
            const auto now = QDateTime::currentSecsSinceEpoch();
            bool valid = false;
            const auto retrySeconds = reply->rawHeader("Retry-After").toLongLong(&valid);
            auto until = valid ? now + qMax<qint64>(60, retrySeconds) : now + 3600;
            until = qMax(until, reply->rawHeader("X-RateLimit-Reset").toLongLong());
            m_settings->setValue("updates/retryAfter", until);
            fail("Limite de consultas atingido. Tente novamente mais tarde."); return;
        }
        if (code >= 300 && code < 400) {
            const auto target = reply->url().resolved(reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl());
            this->request(target, redirects + 1, limit, std::move(done)); return;
        }
        if (reply->error() != QNetworkReply::NoError || code != 200 || body->size() > limit) {
            fail("Não foi possível consultar a atualização. Verifique a conexão e tente novamente."); return;
        }
        done(*body);
    });
}
void UpdateService::check(bool manual) {
    if (!m_available || m_reply || m_state == "ready" || m_state == "installing" || m_state == "verifying" || m_state == "preparing") return;
    const auto now = QDateTime::currentSecsSinceEpoch();
    if (m_settings->value("updates/retryAfter", 0).toLongLong() > now) {
        if (manual) fail("Aguarde o prazo do GitHub antes de tentar novamente.");
        return;
    }
    const bool startup = std::exchange(m_startupCheck, false);
    if (!manual && (m_exporting || (!startup && now - m_settings->value("updates/lastCheck", 0).toLongLong() < 86400))) return;
    m_settings->setValue("updates/lastCheck", now);
    m_cancelled = false; m_manual = manual; m_retryDownload = false;
    status("checking", "Verificando atualizações…");
    fetch(QUrl("https://api.github.com/repos/" + m_config.repository + "/releases/latest"), 1024 * 1024,
        [this](QByteArray bytes) {
        const auto release = QJsonDocument::fromJson(bytes).object();
        const auto tag = release["tag_name"].toString();
        QVersionNumber offered, current;
        if (!release["draft"].isBool() || !release["prerelease"].isBool() || release["draft"].toBool()
            || release["prerelease"].toBool() || !tag.startsWith('v') || !stableVersion(tag.mid(1), &offered)) {
            fail("A release não é uma versão estável válida."); return;
        }
        stableVersion(m_config.currentVersion, &current);
        if (offered <= current) { status("current", "Você está usando a versão mais recente."); return; }
        const QString fileName = "Editor-" + tag.mid(1) + "-x64-setup.exe";
        QMap<QString, QUrl> assets;
        for (const auto& value : release["assets"].toArray()) {
            const auto asset = value.toObject();
            const auto name = asset["name"].toString();
            if (name != "update-manifest.json" && name != "update-manifest.sig" && name != fileName) continue;
            const QUrl url(asset["browser_download_url"].toString());
            if (assets.contains(name) || url.fileName() != name || !releaseAssetUrl(url, m_config.repository, tag)) {
                fail("Assets de atualização inválidos."); return;
            }
            assets.insert(name, url);
        }
        if (assets.size() != 3) { fail("A release está incompleta para atualização."); return; }
        m_notes = release["body"].toString().left(16000);
        m_downloadUrl = assets[fileName];
        fetch(assets["update-manifest.json"], 65536, [this, assets, tag](QByteArray manifest) {
            m_manifestBytes = manifest;
            fetch(assets["update-manifest.sig"], 64, [this, tag](QByteArray signature) {
                m_signature = signature;
                QString error;
                if (!m_verify(m_manifestBytes, signature, m_config.publicKey)) {
                    fail("Assinatura da atualização inválida. Instalação bloqueada."); return;
                }
                if (!parseManifest(m_manifestBytes, m_manifest, error) || m_manifest.tag != tag) {
                    fail(error.isEmpty() ? "Versão do manifesto não corresponde à release." : error); return;
                }
                if (!supportedWindows(m_manifest.minimumWindowsBuild)) { fail("Atualização incompatível com este Windows."); return; }
                m_retryDownload = true;
                status("available", "Nova versão disponível: " + m_manifest.version);
                if (m_exporting) status("paused", "Download aguardando o fim da exportação.");
                else if (m_manual || automaticDownloads()) download();
            });
        });
    });
}
void UpdateService::download() {
    if (!m_available || m_reply || m_manifestBytes.isEmpty() || m_state == "verifying" || m_state == "preparing" || m_state == "installing") return;
    if (m_exporting) { status("paused", "Download aguardando o fim da exportação."); return; }
    m_cancelled = false;
    if (!QDir().mkpath(m_config.cacheDirectory)) { fail("Não foi possível criar o cache de atualização."); return; }
    QStorageInfo storage(m_config.cacheDirectory);
    if (storage.isValid() && storage.bytesAvailable() < m_manifest.size * 3 + 128 * 1024 * 1024) {
        fail("Espaço insuficiente para baixar e instalar a atualização."); return;
    }
    m_attempt = m_config.cacheDirectory + "/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!QDir().mkpath(m_attempt) || !save(m_attempt + "/update-manifest.json", m_manifestBytes)
        || !save(m_attempt + "/update-manifest.sig", m_signature)) { fail("Não foi possível preparar a atualização."); return; }
    m_progress = 0;
    status("downloading", "Baixando atualização…");
    auto output = std::make_shared<QSaveFile>(m_attempt + "/" + m_manifest.fileName);
    if (!output->open(QIODevice::WriteOnly)) { fail("Não foi possível criar o instalador temporário."); return; }
    auto bytesWritten = std::make_shared<qint64>(0);
    auto transfer = std::make_shared<std::function<void(QUrl, int)>>();
    std::weak_ptr<std::function<void(QUrl, int)>> weakTransfer = transfer;
    *transfer = [this, output, bytesWritten, weakTransfer](QUrl url, int redirects) {
        auto transfer = weakTransfer.lock();
        if (!transfer) return;
        if (!officialUrl(url) || redirects > 5) { fail("Redirecionamento do download inválido."); return; }
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, "Editor/" + m_config.currentVersion);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        request.setTransferTimeout(30000);
        auto* reply = m_network->get(request); m_reply = reply;
        reply->setReadBufferSize(131072);
        QTimer::singleShot(3600000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
        connect(reply, &QNetworkReply::readyRead, this, [this, reply, output, bytesWritten] {
            const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (code != 200) { reply->readAll(); return; }
            const auto chunk = reply->readAll();
            if (*bytesWritten + chunk.size() > m_manifest.size || output->write(chunk) != chunk.size()) { reply->abort(); return; }
            *bytesWritten += chunk.size();
            m_progress = double(*bytesWritten) / double(m_manifest.size); emit changed();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, output, transfer, redirects]() mutable {
            reply->deleteLater();
            if (m_reply != reply || m_cancelled) return;
            m_reply = nullptr;
            const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (code >= 300 && code < 400) {
                (*transfer)(reply->url().resolved(reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl()), redirects + 1); return;
            }
            if (code == 403 || code == 429) {
                m_settings->setValue("updates/retryAfter", qMax(QDateTime::currentSecsSinceEpoch() + 3600,
                    reply->rawHeader("X-RateLimit-Reset").toLongLong()));
            }
            if (reply->error() != QNetworkReply::NoError || code != 200 || !output->commit()) {
                fail("Download interrompido. Tente novamente."); return;
            }
            const auto fileName = output->fileName();
            const auto attempt = m_attempt;
            auto* watcher = new QFutureWatcher<QPair<bool, QString>>(this);
            connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, fileName, attempt] {
                const auto verified = watcher->result(); watcher->deleteLater();
                if (m_cancelled || m_attempt != attempt) return;
                if (!verified.first) { QFile::remove(fileName); fail(verified.second); return; }
                m_progress = 1;
                m_settings->setValue("updates/readyAttempt", m_attempt);
                status("ready", "Atualização pronta. Reinicie quando terminar seu trabalho.");
            });
            status("verifying", "Verificando integridade da atualização…");
            watcher->setFuture(QtConcurrent::run([fileName, manifest = m_manifest] {
                QString error;
                const auto ok = verifyPayload(fileName, manifest, error);
                return qMakePair(ok, error);
            }));
        });
    };
    (*transfer)(m_downloadUrl, 0);
}
void UpdateService::prepareInstall() {
    if (!m_available || m_exporting || m_state != "ready") return;
    if (!verifySignature(m_manifestBytes, m_signature, m_config.publicKey)) {
        fail("Não foi possível verificar novamente o instalador."); return;
    }
    const auto source = QCoreApplication::applicationDirPath();
    if (QFileInfo::exists(m_attempt + "/helper-ready") || QFileInfo::exists(m_attempt + "/abort-install")) {
        const auto fresh = m_config.cacheDirectory + "/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!QDir().mkpath(fresh)) { fail("Não foi possível preparar nova tentativa."); return; }
        for (const auto& name : {QString("update-manifest.json"), QString("update-manifest.sig"), m_manifest.fileName})
            if (!QFile::copy(m_attempt + "/" + name, fresh + "/" + name)) { fail("Falha ao preparar nova tentativa."); return; }
        m_attempt = fresh;
        m_settings->setValue("updates/readyAttempt", m_attempt);
    }
    for (const auto& name : {"editor-update-helper.exe", "Qt6Core.dll", "libsodium.dll", "MSVCP140.dll",
                            "MSVCP140_1.dll", "MSVCP140_2.dll", "VCRUNTIME140.dll", "VCRUNTIME140_1.dll"}) {
        const auto from = source + "/" + name;
        if (!QFileInfo::exists(from)) continue;
        const auto to = m_attempt + "/" + name;
        if (QFileInfo::exists(to)) QFile::remove(to);
        if (!QFile::copy(from, to)) { fail("Não foi possível preparar o auxiliar de instalação."); return; }
    }
    const QJsonObject ticket{{"parentPid", double(QCoreApplication::applicationPid())},
        {"application", QCoreApplication::applicationFilePath()}};
    if (!save(m_attempt + "/ticket.json", QJsonDocument(ticket).toJson(QJsonDocument::Compact))) {
        fail("Não foi possível preparar a instalação."); return;
    }
#ifdef Q_OS_WIN
    QProcess helper;
    status("preparing", "Preparando instalação…");
    helper.setProgram(m_attempt + "/editor-update-helper.exe");
    helper.setArguments({"--ticket", m_attempt + "/ticket.json"});
    helper.setWorkingDirectory(m_attempt);
    helper.setStandardOutputFile(m_attempt + "/helper.log", QIODevice::Append);
    helper.setStandardErrorFile(m_attempt + "/helper-error.log", QIODevice::Append);
    helper.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
        args->startupInfo->dwFlags |= STARTF_USESHOWWINDOW;
        args->startupInfo->wShowWindow = SW_HIDE;
    });
    qint64 pid = 0;
    if (!helper.startDetached(&pid)) { status("ready", "Não foi possível iniciar o auxiliar. O editor continua aberto."); return; }
    HANDLE handle = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
    if (!handle) {
        save(m_attempt + "/abort-install", "cancelled");
        status("ready", "O auxiliar não iniciou. O editor continua aberto."); return;
    }
    auto process = std::shared_ptr<void>(handle, [](void* value) { CloseHandle(value); });
    QTimer* handshake = new QTimer(this);
    auto elapsed = std::make_shared<int>(0);
    connect(handshake, &QTimer::timeout, this, [this, process, handshake, elapsed] {
        const bool running = WaitForSingleObject(process.get(), 0) == WAIT_TIMEOUT;
        if (running && QFileInfo::exists(m_attempt + "/helper-ready")) {
            handshake->stop(); handshake->deleteLater();
            status("installing", "Fechando o editor para instalar…"); emit helperReady();
        } else if (!running || ++*elapsed >= 1200) {
            handshake->stop(); handshake->deleteLater();
            save(m_attempt + "/abort-install", "cancelled");
            if (running) TerminateProcess(process.get(), 1);
            status("ready", "O auxiliar não iniciou. Tente novamente; o editor continua aberto.");
        }
    });
    handshake->start(50);
#else
    status("ready", "Instalação automática disponível somente no Windows.");
#endif
}
void UpdateService::abortInstall() {
    if (!m_attempt.isEmpty()) save(m_attempt + "/abort-install", "cancelled");
    status("ready", "Instalação adiada. Salve seu trabalho e tente novamente.");
}
}
