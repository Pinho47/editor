// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QDir>
#include <QFont>
#include <QFontDatabase>
#include <QFileInfo>
#include <QStandardPaths>
#include <QSslSocket>
#include "UpdateService.h"
#include "UpdateConfig.h"
#include <iostream>
#include <memory>
#include <QtCore/qlogging.h>

#include "DiagnosticViewModel.h"
#include "ProjectViewModel.h"
#include "VideoFrameProvider.h"
#include "VideoPreviewItem.h"

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <timeapi.h>
#pragma comment(lib, "winmm.lib")
#endif

extern "C" {
#include <libavutil/log.h>
}

namespace {
void writeSmokeDiagnostic(const QByteArray& message, bool standardError) {
#ifdef Q_OS_WIN
    const HANDLE handle = GetStdHandle(standardError ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    if (!handle || handle == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(handle, message.constData(), static_cast<DWORD>(message.size()), &written, nullptr);
#else
    auto& stream = standardError ? std::cerr : std::cout;
    stream.write(message.constData(), message.size());
    stream.flush();
#endif
}
}

int main(int argc, char* argv[]) {

    av_log_set_level(AV_LOG_ERROR);

    bool smokeMode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--smoke") {
            smokeMode = true;
            break;
        }
    }

    if (smokeMode) {
        qInstallMessageHandler([](QtMsgType type, const QMessageLogContext& context, const QString& message) {
            writeSmokeDiagnostic(qFormatLogMessage(type, context, message).toUtf8() + '\n', true);
        });
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("Editor");
    app.setApplicationDisplayName("Editor");
    app.setOrganizationName("Editor");
    app.setApplicationVersion(EDITOR_APP_VERSION);
    if (app.arguments().contains("--update-self-test")) {
        const bool validKey = !EDITOR_ENABLE_UPDATES || QByteArray::fromBase64(EDITOR_UPDATE_PUBLIC_KEY).size() == 32;
        return editor::update::cryptoAvailable() && QSslSocket::supportsSsl() && validKey ? 0 : 1;
    }
#ifdef Q_OS_WIN
    std::unique_ptr<void, decltype(&CloseHandle)> installedMutex(nullptr, CloseHandle);
    if (!smokeMode && QFileInfo::exists(QCoreApplication::applicationDirPath() + "/editor-installation.ini"))
        installedMutex.reset(CreateMutexW(nullptr, FALSE, L"Local\\Editor.Installed.Running"));
#endif

#ifdef Q_OS_WIN
     
     
     
    timeBeginPeriod(1);
#endif

    QFontDatabase::addApplicationFont(":/Editor/fonts/Inter.ttf");
    QFont defaultFont("Inter");
    defaultFont.setPixelSize(11);
    defaultFont.setStyleHint(QFont::SansSerif);
    app.setFont(defaultFont);

    QQuickStyle::setStyle("Basic");

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("smokeMode", smokeMode);

    auto* frameProvider = new editor::app::VideoFrameProvider();
    engine.addImageProvider(QStringLiteral("preview"), frameProvider);

    qmlRegisterType<editor::app::DiagnosticViewModel>("Editor.Diagnostic", 1, 0, "DiagnosticViewModel");
    qmlRegisterType<editor::app::ProjectViewModel>("Editor.Project", 1, 0, "ProjectViewModel");
    qmlRegisterType<editor::app::VideoPreviewItem>("Editor.Preview", 1, 0, "VideoPreviewItem");

    auto projectVm = std::make_unique<editor::app::ProjectViewModel>(frameProvider);
    engine.rootContext()->setContextProperty("projectVm", projectVm.get());
    editor::update::UpdateConfig updateConfig;
    updateConfig.repository = EDITOR_UPDATE_REPOSITORY;
    updateConfig.publicKey = QByteArray::fromBase64(EDITOR_UPDATE_PUBLIC_KEY);
    updateConfig.currentVersion = EDITOR_APP_VERSION;
    updateConfig.cacheDirectory = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Editor/updates";
    updateConfig.installed = EDITOR_ENABLE_UPDATES && !smokeMode
        && QFileInfo::exists(QCoreApplication::applicationDirPath() + "/editor-installation.ini");
    editor::update::UpdateService updateService(updateConfig);
    QObject::connect(projectVm.get(), &editor::app::ProjectViewModel::exportProgressChanged,
        &updateService, [&] { updateService.setExporting(projectVm->isExporting()); });
    engine.rootContext()->setContextProperty("updateVm", &updateService);

    const QUrl qmlUrl(QStringLiteral("qrc:/Editor/Main.qml"));

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection
    );

    engine.load(qmlUrl);
    if (!smokeMode) updateService.start();

    if (engine.rootObjects().isEmpty()) {
        std::cerr << "[Editor] Erro critico: nao foi possivel carregar o arquivo QML principal.\n";
        projectVm->shutdown();
        return -1;
    }

    if (smokeMode) {
        writeSmokeDiagnostic("[Editor] Smoke test: QML carregado com sucesso. Finalizando teste headless.\n", false);
        QTimer::singleShot(250, &app, &QCoreApplication::quit);
    } else {
        for (auto* obj : engine.rootObjects()) {
            if (auto* window = qobject_cast<QQuickWindow*>(obj)) {
                window->show();
                window->raise();
                window->requestActivate();
            }
        }
    }

    std::cout << "[Editor] Aplicacao inicializada com sucesso.\n";
    int ret = app.exec();

     
     
     
    const auto rootObjects = engine.rootObjects();
    for (QObject* root : rootObjects) {
        delete root;
    }
    projectVm->shutdown();
    projectVm.reset();
#ifdef Q_OS_WIN
    timeEndPeriod(1);
#endif
    return ret;
}
