// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "UpdateManifest.h"
#include "UpdateConfig.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
using namespace editor::update;
namespace {
QByteArray read(const QString& path, qint64 limit) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > limit) return {};
    return file.readAll();
}
bool write(const QString& path, const QByteArray& bytes) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}
}
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("Editor"); app.setOrganizationName("Editor");
    const auto args = app.arguments();
    if (args.size() == 2 && args[1] == "--self-test") {
        const auto pk = QByteArray::fromHex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
        const auto sig = QByteArray::fromHex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b");
        return verifySignature({}, sig, pk) && !verifySignature("tampered", sig, pk) ? 0 : 1;
    }
    if (!EDITOR_ENABLE_UPDATES || args.size() != 3 || args[1] != "--ticket") return 2;
    const auto cache = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Editor/updates";
    const auto root = QFileInfo(cache).canonicalFilePath();
    const auto ticketPath = QFileInfo(args[2]).canonicalFilePath();
    const auto attempt = QFileInfo(ticketPath).absolutePath();
    if (root.isEmpty() || !attempt.startsWith(root + "/", Qt::CaseInsensitive)
        || QFileInfo(attempt).absolutePath().compare(root, Qt::CaseInsensitive) != 0
        || QFileInfo(ticketPath).fileName() != "ticket.json") return 3;
    auto result = [&](bool success, const QString& message) {
        write(cache + "/last-result.json", QJsonDocument(QJsonObject{{"success", success},
            {"message", message}, {"log", attempt + "/installer.log"},
            {"time", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}}).toJson());
        return success ? 0 : 1;
    };
    const auto ticket = QJsonDocument::fromJson(read(ticketPath, 8192)).object();
    const auto application = QFileInfo(ticket["application"].toString()).canonicalFilePath();
    const auto applicationDir = QFileInfo(application).absolutePath();
    if (QFileInfo(application).fileName().compare("editor.exe", Qt::CaseInsensitive) != 0
        || !QFileInfo::exists(applicationDir + "/editor-installation.ini")) return result(false, "Instalação inválida.");
    Manifest manifest; QString error;
    const auto bytes = read(attempt + "/update-manifest.json", 65536);
    const auto signature = read(attempt + "/update-manifest.sig", 64);
    if (!verifySignature(bytes, signature, QByteArray::fromBase64(EDITOR_UPDATE_PUBLIC_KEY))
        || !parseManifest(bytes, manifest, error) || !supportedWindows(manifest.minimumWindowsBuild)
        || QVersionNumber::fromString(manifest.version) <= QVersionNumber::fromString(EDITOR_APP_VERSION)
        || !verifyPayload(attempt + "/" + manifest.fileName, manifest, error)) return result(false, "Atualização não verificada: " + error);
#ifdef Q_OS_WIN
    const auto pid = ticket["parentPid"].toDouble();
    if (pid < 1 || pid > MAXDWORD) return result(false, "Processo pai inválido.");
    HANDLE parent = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!parent) return result(false, "Editor não encontrado.");
    wchar_t imagePath[32768]; DWORD length = 32768;
    const bool sameProcess = QueryFullProcessImageNameW(parent, 0, imagePath, &length)
        && QFileInfo(QString::fromWCharArray(imagePath, static_cast<int>(length))).canonicalFilePath().compare(application, Qt::CaseInsensitive) == 0;
    if (!sameProcess || !write(attempt + "/helper-ready", "ready")) {
        CloseHandle(parent); return result(false, "Não foi possível confirmar o editor.");
    }
    DWORD wait = WAIT_TIMEOUT;
    for (int i = 0; i < 1800; ++i) {
        if (QFileInfo::exists(attempt + "/abort-install")) { CloseHandle(parent); return result(false, "Instalação cancelada."); }
        wait = WaitForSingleObject(parent, 100);
        if (wait != WAIT_TIMEOUT) break;
    }
    CloseHandle(parent);
    if (wait != WAIT_OBJECT_0) return result(false, "O editor não encerrou; instalação cancelada.");
    HANDLE running = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\Editor.Installed.Running");
    if (running) { CloseHandle(running); return result(false, "Feche as outras instâncias do editor e tente novamente."); }
    if (!verifyPayload(attempt + "/" + manifest.fileName, manifest, error)) return result(false, error);
    QProcess installer;
    installer.setProgram(attempt + "/" + manifest.fileName);
    installer.setArguments({"/SILENT", "/NORESTART", "/SUPPRESSMSGBOXES", "/SP-",
        "/DIR=" + QDir::toNativeSeparators(applicationDir), "/LOG=" + QDir::toNativeSeparators(attempt + "/installer.log")});
    installer.start();
    if (!installer.waitForStarted(5000) || !installer.waitForFinished(-1)
        || installer.exitStatus() != QProcess::NormalExit || installer.exitCode() != 0)
        return result(false, "Instalação falhou. Consulte o log e execute novamente o instalador para reparar.");
    if (!QProcess::startDetached(application, {}, applicationDir)) return result(false, "Atualização instalada; abra o editor pelo atalho.");
    return result(true, "Atualização instalada com sucesso.");
#else
    return result(false, "Atualização disponível somente no Windows.");
#endif
}
