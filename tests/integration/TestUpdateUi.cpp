// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QGuiApplication>
#include <QQmlEngine>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QTemporaryDir>
#include <QDir>
#include <QTest>
#include <memory>
#include <iostream>
#include <stdexcept>
#include "ProjectViewModel.h"
#include "DiagnosticViewModel.h"
#include "VideoPreviewItem.h"
static void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
int main(int argc, char** argv) {
    QTemporaryDir temporary;
    qputenv("EDITOR_TEST_SETTINGS_DIR", temporary.path().toUtf8());
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    try {
        editor::app::VideoFrameProvider provider;
        editor::app::ProjectViewModel vm(&provider);
        qmlRegisterType<editor::app::DiagnosticViewModel>("Editor.Diagnostic", 1, 0, "DiagnosticViewModel");
        qmlRegisterType<editor::app::VideoPreviewItem>("Editor.Preview", 1, 0, "VideoPreviewItem");
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("projectVm", &vm);
        engine.rootContext()->setContextProperty("smokeMode", true);
        QStringList warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, &app, [&](const QList<QQmlError>& errors) {
            for (const auto& error : errors) warnings << error.toString();
        });
        QQmlComponent controller(&engine);
        controller.setData(R"QML(import QtQuick
            QtObject {
                property bool available: true
                property string state: "ready"
                property string message: "Atualização pronta"
                property string notes: "Notas em texto simples"
                property bool automaticDownloads: true
                property real progress: 1
                property int prepared: 0
                function prepareInstall() { prepared += 1 }
                function abortInstall() { state = "ready" }
                function retry() {}
                function cancel() {}
                signal helperReady()
            })QML", QUrl());
        std::unique_ptr<QObject> update(controller.create());
        require(update != nullptr, "Fake updater did not load");
        engine.rootContext()->setContextProperty("updateVm", update.get());
        QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromUtf8(EDITOR_MAIN_QML_PATH)));
        std::unique_ptr<QObject> root(component.create());
        auto* window = qobject_cast<QQuickWindow*>(root.get());
        require(window, "Main QML did not load");
        window->setFlag(Qt::Tool, true);
        window->setFlag(Qt::WindowDoesNotAcceptFocus, true);
        window->show();
        require(QTest::qWaitForWindowExposed(window), "Window was not exposed");
        auto find = [&](const char* name) { auto* item = root->findChild<QObject*>(QString::fromLatin1(name)); require(item, name); return item; };
        auto request = [&] { require(QMetaObject::invokeMethod(root.get(), "requestProjectAction", Q_ARG(QVariant, QVariant("update"))), "Update action missing"); };
        auto* unsaved = find("unsavedChangesDialog");
        vm.addTextClip("Unsaved project", 5);
        request();
        require(unsaved->property("visible").toBool() && update->property("prepared").toInt() == 0, "Unsaved project bypassed prompt");
        QMetaObject::invokeMethod(find("cancelPendingActionButton"), "clicked");
        require(update->property("prepared").toInt() == 0 && root->property("pendingProjectAction").toString().isEmpty(), "Cancel started install");
        request();
        const auto blockedPath = temporary.filePath("blocked.editorproj");
        require(QDir().mkdir(blockedPath), "Failed to create blocked-save fixture");
        vm.saveProject(blockedPath);
        QCoreApplication::processEvents();
        require(vm.hasUnsavedChanges() && update->property("prepared").toInt() == 0, "Failed save started installation");
        vm.saveProject(temporary.filePath("saved.editorproj"));
        require(QTest::qWaitFor([&] { return update->property("prepared").toInt() == 1; }, 3000), "Successful save did not continue update");
        vm.addTextClip("Discarded changes", 2);
        request();
        QMetaObject::invokeMethod(find("discardPendingActionButton"), "clicked");
        require(update->property("prepared").toInt() == 2 && root->property("updateDiscardApproved").toBool(), "Discard did not continue update");
        auto* dialog = find("updatesDialog");
        QMetaObject::invokeMethod(dialog, "open");
        require(dialog->property("visible").toBool() && find("installUpdateButton")->property("visible").toBool(), "Ready update UI missing");
        QMetaObject::invokeMethod(dialog, "close");
        update->setProperty("state", "preparing");
        request();
        require(update->property("prepared").toInt() == 2, "Preparing phase accepted duplicate install");
        require(!window->close(), "Host closed before helper was ready");
        update->setProperty("state", "ready");
        require(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        root->setProperty("allowCloseWithoutSaving", true);
        root.reset(); vm.shutdown();
        std::cout << "[UpdateUI] PASS unsaved/cancel/failed-save/save/discard/ready-dialog\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << "[UpdateUI] FAIL " << error.what() << '\n'; return 1; }
}
