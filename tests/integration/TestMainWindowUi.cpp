// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QByteArray>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QFontDatabase>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QtTest/QTest>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <iostream>
#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>

#include "DiagnosticViewModel.h"
#include "ProjectViewModel.h"
#include "VideoPreviewItem.h"
#include "media/MediaProbe.h"
#include "export/ExportPipeline.h"
#include "../TestMediaFixture.h"

#ifndef EDITOR_MAIN_QML_PATH
#define EDITOR_MAIN_QML_PATH ""
#endif

class ExportFolderProbe : public QObject {
    Q_OBJECT
public:
    QUrl capturedUrl;
    int calls{0};
public slots:
    void capture(const QUrl& url) { capturedUrl = url; ++calls; }
};

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

QObject* namedObject(QObject* root, const char* objectName) {
    return root->findChild<QObject*>(QString::fromLatin1(objectName), Qt::FindChildrenRecursively);
}

QQuickItem* namedQuickItem(QQuickItem* root, const QString& objectName) {
    if (!root) return nullptr;
    if (root->objectName() == objectName) return root;
    for (QQuickItem* child : root->childItems()) {
        if (QQuickItem* match = namedQuickItem(child, objectName)) return match;
    }
    return nullptr;
}

void click(QObject* object, const char* description) {
    require(object != nullptr, description);
    const bool invoked = QMetaObject::invokeMethod(object, "click", Qt::DirectConnection);
    require(invoked, "Qt Quick control does not expose click()");
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    QTest::qWait(160);
}

void triggerMenuAction(QObject* action, QObject* menu, const char* description) {
    require(action != nullptr, description);
    const bool invoked = QMetaObject::invokeMethod(action, "click", Qt::DirectConnection);
    require(invoked, "Qt Quick menu item does not expose click()");
    QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
    if (menu && menu->property("visible").toBool()) {
        QMetaObject::invokeMethod(menu, "close", Qt::DirectConnection);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
    }
    QTest::qWait(160);
}

void forceNonNativeFileDialog(QObject* dialog) {
    require(dialog != nullptr, "File dialog is missing");
    constexpr int dontUseNativeDialog = 0x8;
    const int options = dialog->property("options").toInt();
    require(dialog->setProperty("options", options | dontUseNativeDialog),
            "Could not disable the native file dialog for the integration test");
    require((dialog->property("options").toInt() & dontUseNativeDialog) != 0,
            "File dialog did not accept the non-native test option");
}

void acceptFileSelection(QObject* dialog, const QString& path) {
    require(dialog != nullptr, "File dialog is missing");
    const QUrl selectedUrl = QUrl::fromLocalFile(path);
    require(dialog->setProperty("selectedFile", selectedUrl),
            "Could not select a file in the file dialog");
    dialog->setProperty("currentFile", selectedUrl);
    require(dialog->property("selectedFile").toUrl() == selectedUrl,
            "File dialog did not retain the selected local URL");
    require(QMetaObject::invokeMethod(dialog, "accepted", Qt::DirectConnection),
            "File dialog does not expose its accepted signal");
    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
    if (dialog->property("visible").toBool()) {
        QMetaObject::invokeMethod(dialog, "close", Qt::DirectConnection);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
}

bool waitUntil(const std::function<bool()>& predicate, int timeoutMs = 3000) {
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
        QThread::msleep(5);
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
    return predicate();
}

void activateQuickWindow(QQuickWindow* window) {
    if (!window) return;
    if(!window->isVisible()) window->show();
    window->raise();
    window->requestActivate();
#ifdef Q_OS_WIN
    if (!waitUntil([&] { return window->isActive(); }, 250)) {
        const HWND target = reinterpret_cast<HWND>(window->winId());
        const DWORD currentThread = GetCurrentThreadId();
        const DWORD foregroundThread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
        const bool attached = foregroundThread && foregroundThread != currentThread
            && AttachThreadInput(currentThread, foregroundThread, TRUE);
        if (IsIconic(target)) ShowWindow(target, SW_RESTORE);
        BringWindowToTop(target);
        SetForegroundWindow(target);
        SetFocus(target);
        if (attached) AttachThreadInput(currentThread, foregroundThread, FALSE);
        window->requestActivate();
    }
#endif
    require(waitUntil([&] { return window->isActive(); }, 1500),
            "Native test window could not obtain foreground focus");
}

void settleQuickWindowLayout(QQuickWindow* window) {
    if (!window) return;
    window->update();
    window->grabWindow();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
}

void movePointer(QQuickWindow* window, QQuickItem* item) {
    require(window && item, "Could not move the pointer over the Quick item");
    activateQuickWindow(window);
    const QPointF localPos = item->mapToScene(QPointF(item->width() / 2.0, item->height() / 2.0));
    QTest::mouseMove(window, localPos.toPoint());
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
}

void pressShortcut(QQuickWindow* window, Qt::Key key, Qt::KeyboardModifiers modifiers) {
    require(window != nullptr, "Could not send a shortcut to the Quick window");
    activateQuickWindow(window);
    QTest::keyClick(window, key, modifiers);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
}

void requestNewProject(QQmlEngine& engine, QObject* root) {
    QQmlExpression expression(engine.rootContext(), root,
                              QStringLiteral("requestProjectAction('new')"));
    expression.evaluate();
    require(!expression.hasError(), "Main.qml requestProjectAction('new') failed");
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
}

QVariant evaluateQml(QQmlEngine& engine, QObject* scope, const QString& source) {
    QQmlExpression expression(engine.rootContext(), scope, source);
    const QVariant result = expression.evaluate();
    if (expression.hasError()) {
        throw std::runtime_error(expression.error().toString().toStdString());
    }
    return result;
}

void openProjectProperties(QObject* root) {
    QObject* menuButton = namedObject(root, "projectMenuButton");
    QObject* menu = namedObject(root, "projectMenu");
    QObject* propertiesAction = namedObject(root, "projectPropertiesMenuItem");
    QObject* dialog = namedObject(root, "projectPropertiesDialog");
    require(menu && propertiesAction && dialog, "Project properties menu or dialog is missing");
    click(menuButton, "Project options button is missing");
    require(menu->property("visible").toBool(), "Project options menu did not open");
    click(propertiesAction, "Project properties menu action is missing");
    if (menu->property("visible").toBool()) {
        QMetaObject::invokeMethod(menu, "close", Qt::DirectConnection);
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    require(dialog->property("visible").toBool(), "Project properties dialog did not open");
}

int clipCount(const QVariantList& tracks) {
    int count = 0;
    for (const QVariant& trackValue : tracks) {
        count += trackValue.toMap().value("clips").toList().size();
    }
    return count;
}

}  

int main(int argc, char* argv[]) {
    QTemporaryDir settingsDirectory;
    if (!settingsDirectory.isValid()) return 1;
    qputenv("EDITOR_TEST_SETTINGS_DIR", settingsDirectory.path().toLocal8Bit());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());
    QStandardPaths::setTestModeEnabled(true);
    QGuiApplication app(argc, argv);
    QFontDatabase::addApplicationFont(QFileInfo(QString::fromUtf8(EDITOR_MAIN_QML_PATH)).dir().filePath("fonts/Inter.ttf"));
    QFont appFont("Inter");
    appFont.setPixelSize(11);
    app.setFont(appFont);
    app.setApplicationName(QStringLiteral("Editor"));
    app.setOrganizationName(QStringLiteral("Editor"));
    QQuickStyle::setStyle("Basic");

    try {
        const bool previewTextOnly = app.arguments().contains(QStringLiteral("--preview-text-only"));
        const bool gpuPreviewOnly = app.arguments().contains(QStringLiteral("--gpu-preview-only"));
        const QString qmlPath = argc >= 2 && !previewTextOnly && !gpuPreviewOnly
            ? QString::fromLocal8Bit(argv[1])
            : QString::fromUtf8(EDITOR_MAIN_QML_PATH);
        require(!qmlPath.isEmpty(), "Main.qml path was not configured");

        editor::app::VideoFrameProvider frameProvider;
        {
            editor::app::ProjectViewModel interruptedSession(&frameProvider);
            interruptedSession.addTextClip(QStringLiteral("recovery dialog integration"), 4.0);
            require(QMetaObject::invokeMethod(&interruptedSession, "performAutosave", Qt::DirectConnection),
                    "Could not create an autosave fixture for the recovery dialog");
        }
        editor::app::ProjectViewModel projectVm(&frameProvider);
        require(projectVm.autosaveRecoveryAvailable(),
                "Main window ViewModel did not discover the recovery fixture");

        qmlRegisterType<editor::app::DiagnosticViewModel>("Editor.Diagnostic", 1, 0, "DiagnosticViewModel");
        qmlRegisterType<editor::app::VideoPreviewItem>("Editor.Preview", 1, 0, "VideoPreviewItem");

        QQmlEngine engine;
        engine.rootContext()->setContextProperty("projectVm", &projectVm);
        engine.rootContext()->setContextProperty("smokeMode", true);

        QQmlComponent component(&engine, QUrl::fromLocalFile(qmlPath));
        if (!component.isReady()) {
            std::cerr << component.errorString().toStdString() << '\n';
            throw std::runtime_error("Main.qml failed to load");
        }
        std::unique_ptr<QObject> root(component.create());
        if (!root) {
            std::cerr << component.errorString().toStdString() << '\n';
            throw std::runtime_error("Main.qml failed to create");
        }
        auto* window = qobject_cast<QQuickWindow*>(root.get());
        require(window != nullptr, "Main.qml root is not a QQuickWindow");
        require(!window->isVisible(), "Main.qml smoke instance unexpectedly opened a visible window");

        QObject* dialog = namedObject(root.get(), "unsavedChangesDialog");
        QObject* cancelButton = namedObject(root.get(), "cancelPendingActionButton");
        QObject* discardButton = namedObject(root.get(), "discardPendingActionButton");
        QObject* saveButton = namedObject(root.get(), "savePendingActionButton");
        require(dialog && cancelButton && discardButton && saveButton,
                "Unsaved project dialog or one of its decision buttons is missing");

        QObject* recoveryDialog = namedObject(root.get(), "autosaveRecoveryDialog");
        QObject* recoverButton = namedObject(root.get(), "recoverAutosaveButton");
        QObject* discardRecoveryButton = namedObject(root.get(), "discardAutosaveRecoveryButton");
        require(recoveryDialog && recoverButton && discardRecoveryButton,
                "Autosave recovery dialog controls are missing");
        require(!recoveryDialog->property("visible").toBool(),
                "Smoke mode unexpectedly opened the autosave recovery modal");
        require(QMetaObject::invokeMethod(recoveryDialog, "open", Qt::DirectConnection),
                "Autosave recovery modal does not expose open()");
        require(waitUntil([&] { return recoveryDialog->property("visible").toBool(); }),
                "Autosave recovery modal did not open");
        click(recoverButton, "Recover autosave button could not be clicked");
        require(!recoveryDialog->property("visible").toBool()
                    && !projectVm.autosaveRecoveryAvailable()
                    && projectVm.hasUnsavedChanges()
                    && clipCount(projectVm.tracks()) == 1,
                "Recovery dialog button did not restore the autosaved project");
        projectVm.newProject();

        QObject* timelinePanel = namedObject(root.get(), "timelinePanel");
        QObject* timelineToolbar = namedObject(root.get(), "timelineToolbar");
        QObject* timelineFitButton = namedObject(root.get(), "timelineFitButton");
        QObject* timelineZoomInButton = namedObject(root.get(), "timelineZoomInButton");
        QObject* timelineZoomSlider = namedObject(root.get(), "timelineZoomSlider");
        QObject* timelineActionsButton = namedObject(root.get(), "timelineActionsButton");
        QObject* timelineActionsMenu = namedObject(root.get(), "timelineActionsMenu");
        QObject* addTitleAction = namedObject(root.get(), "timelineAddTitleAction");
        QObject* duplicateAction = namedObject(root.get(), "timelineDuplicateAction");
        QObject* rippleDeleteAction = namedObject(root.get(), "timelineRippleDeleteAction");
        QObject* addVideoTrackAction = namedObject(root.get(), "timelineAddVideoTrackAction");
        QObject* addAudioTrackAction = namedObject(root.get(), "timelineAddAudioTrackAction");
        QObject* timelineScroll = namedObject(root.get(), "timelineScroll");
        require(timelinePanel && timelineToolbar
                    && timelineFitButton && timelineZoomInButton && timelineZoomSlider
                    && timelineActionsButton && timelineActionsMenu && addTitleAction
                    && duplicateAction && rippleDeleteAction && addVideoTrackAction
                    && addAudioTrackAction && timelineScroll,
                "Editing controls were not moved into the player toolbar");
        require(timelineFitButton->property("iconName").toString() == QStringLiteral("timelineFit"),
                "Timeline fit control is not using its timeline-specific icon");
        require(timelineScroll->property("y").toDouble() < 2.0,
                "Timeline retained the removed toolbar row above its content");
        pressShortcut(window, Qt::Key_C, Qt::NoModifier);
        require(timelinePanel->property("activeTool").toString() == QStringLiteral("razor"),
                "Razor shortcut did not select the razor tool");
        pressShortcut(window, Qt::Key_V, Qt::NoModifier);
        require(timelinePanel->property("activeTool").toString() == QStringLiteral("select"),
                "Selection shortcut did not restore the selection tool");
        const double zoomBeforeToolbar = timelinePanel->property("pixelsPerSecond").toDouble();
        click(timelineZoomInButton, "Timeline zoom button could not be clicked in the player toolbar");
        require(timelinePanel->property("pixelsPerSecond").toDouble() > zoomBeforeToolbar,
                "Player toolbar zoom control did not update timeline scale");

        click(timelineActionsButton, "Timeline actions button is missing from the player toolbar");
        require(timelineActionsMenu->property("visible").toBool(),
                "Timeline actions menu did not open from the player toolbar");
        triggerMenuAction(addTitleAction, timelineActionsMenu, "Add title action is missing");
        require(projectVm.isSelectedClipText() && clipCount(projectVm.tracks()) == 1,
                "Add title action in the player toolbar did not add a text clip");
        {
            auto* editorItem = namedQuickItem(window->contentItem(), QStringLiteral("previewTextEditor"));
            require(editorItem, "Direct text editor is missing");
            const QString textId = projectVm.selectedClipId();
            projectVm.seek(1);
            projectVm.selectClip(QString());
            settleQuickWindowLayout(window);
            auto region = projectVm.previewTextItems(editorItem->width(), editorItem->height()).last().toMap();
            QPoint start = editorItem->mapToScene(QPointF(region["x"].toDouble() + region["width"].toDouble() / 2,
                region["y"].toDouble() + region["height"].toDouble() / 2)).toPoint();
            activateQuickWindow(window);
            QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
            QTest::mouseMove(window, start + QPoint(60, 25), 30);
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, start + QPoint(60, 25));
            require(projectVm.selectedClipId() == textId, "Clicking preview text did not select the clip");
            require(projectVm.selectedClipProps()["positionX"].toDouble() > 50,
                "Dragging preview text did not move it");
            settleQuickWindowLayout(window);
            region = projectVm.previewTextItems(editorItem->width(), editorItem->height()).last().toMap();
            start = editorItem->mapToScene(QPointF(region["x"].toDouble() + region["width"].toDouble(),
                region["y"].toDouble() + region["height"].toDouble())).toPoint();
            activateQuickWindow(window);
            QTest::mouseMove(window,start);
            QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
            QTest::qWait(20);
            QTest::mouseMove(window, start + QPoint(40, 20), 30);
            QTest::qWait(20);
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, start + QPoint(40, 20));
            require(projectVm.selectedClipProps()["scale"].toDouble() > 1.05,
                "Dragging a preview corner did not resize the text");
            const QString evidenceDir = QDir::current().filePath(QStringLiteral("_audit/preview-text"));
            QDir().mkpath(evidenceDir);
            require(window->grabWindow().save(QDir(evidenceDir).filePath(QStringLiteral("resized-text.png"))),
                "Could not save the preview text interaction screenshot");
            projectVm.undo();
            require(projectVm.selectedClipProps()["scale"].toDouble() == 1,
                "Resize undo did not restore scale in one step");
            projectVm.undo();
            require(projectVm.selectedClipProps()["positionX"].toDouble() == 0,
                "Move undo did not restore position in one step");
            std::cout << "[TestMainWindowUi] Preview text selection, native drag, resize and undo: OK\n";
        }
        if (previewTextOnly) {
            root.reset();
            projectVm.shutdown();
            return 0;
        }
        if(gpuPreviewOnly) {
            projectVm.newProject();
            const QString external=qEnvironmentVariable("EDITOR_GPU_TEST_MEDIA");
            const auto media=external.isEmpty() ? test_support::ensureVideoFixture()
                : std::filesystem::path(external.toStdU16String());
            require(!media.empty(),"Missing GPU UI fixture");
            projectVm.setPreviewVolume(0);
            projectVm.importMedia(QString::fromStdU16String(media.u16string()));
            projectVm.addClip(projectVm.assets().first().toMap()["id"].toString(),0,0);
            projectVm.seek(1); projectVm.addTextClip(QStringLiteral("PRÉVIA GPU + TEXTO"),3);
            auto* preview=qobject_cast<editor::app::VideoPreviewItem*>(namedObject(root.get(),"gpuPreview"));
            require(preview && waitUntil([&] { return preview->nativeReady(); }),"GPU preview device was not initialized");
            int presented=0;
            QObject::connect(preview,&editor::app::VideoPreviewItem::scenePresented,&projectVm,[&](double) { ++presented; });
            projectVm.setGpuPreviewEnabled(true);
            require(waitUntil([&] { return presented>0; }),"QML did not forward GPU scenes to the preview");
            bool wasBuffering=false; int preparations=0;
            QObject::connect(&projectVm,&editor::app::ProjectViewModel::playbackBufferingChanged,&projectVm,[&] {
                if(projectVm.playbackBuffering() && !wasBuffering) ++preparations;
                wasBuffering=projectVm.playbackBuffering();
            });
            projectVm.play(); require(waitUntil([&] { return !projectVm.playbackBuffering(); }),"GPU preview did not start");
            QTest::qWait(2000);
            for (const QString& q : {QStringLiteral("half"), QStringLiteral("quarter"), QStringLiteral("full")}) {
                const int before = presented;
                projectVm.setPreviewQuality(q);
                require(waitUntil([&] { return !projectVm.playbackBuffering() && presented > before + 2; }),
                        "GPU preview failed after quality switch");
            }
            QTest::qWait(1000); projectVm.pause();
            std::cout << "[GPU playback] preparations=" << preparations << " presented=" << presented
                << " position=" << projectVm.currentPositionSeconds() << '\n';
            require(preparations>=1 && preparations<=4,"GPU playback entered unexpected preparations");
            require(projectVm.gpuPreviewEnabled() && presented>5,"GPU preview silently fell back or stopped presenting");
            const QString directory=QDir::current().filePath("_audit/gpu-preview"); QDir().mkpath(directory);
            require(window->grabWindow().save(QDir(directory).filePath("main-window.png")),"Could not save GPU UI screenshot");
            root.reset(); projectVm.shutdown();
            std::cout<<"[TestMainWindowUi] Main.qml GPU preview, native video, title and playback OK\n";
            return 0;
        }
        click(timelineActionsButton, "Timeline actions button could not reopen");
        triggerMenuAction(duplicateAction, timelineActionsMenu, "Duplicate action is missing");
        require(clipCount(projectVm.tracks()) == 2,
                "Duplicate action in the player toolbar did not add a clip");
        click(timelineActionsButton, "Timeline actions button could not reopen for ripple delete");
        triggerMenuAction(rippleDeleteAction, timelineActionsMenu, "Ripple delete action is missing");
        require(clipCount(projectVm.tracks()) == 1,
                "Ripple delete action in the player toolbar did not remove a clip");
        click(timelineFitButton, "Timeline fit button could not be clicked in the player toolbar");
        require(timelinePanel->property("pixelsPerSecond").toDouble() > 0.0,
                "Timeline fit button did not leave the timeline at a valid zoom");

        int trackCount = projectVm.tracks().size();
        click(timelineActionsButton, "Timeline actions button could not reopen for adding a video track");
        triggerMenuAction(addVideoTrackAction, timelineActionsMenu, "Add video track action is missing");
        require(projectVm.tracks().size() == trackCount + 1,
                "Toolbar menu did not add a video track");
        ++trackCount;
        click(timelineActionsButton, "Timeline actions button could not reopen for adding an audio track");
        triggerMenuAction(addAudioTrackAction, timelineActionsMenu, "Add audio track action is missing");
        require(projectVm.tracks().size() == trackCount + 1,
                "Toolbar menu did not add an audio track");
        projectVm.newProject();

        projectVm.addTextClip(QStringLiteral("cancel keeps project"), 5.0);
        require(projectVm.hasUnsavedChanges() && clipCount(projectVm.tracks()) == 1,
                "Could not prepare a dirty project for the cancel path");
        QObject* opacityControls = namedObject(root.get(), "clipOpacityControls");
        QObject* speedControls = namedObject(root.get(), "clipSpeedControls");
        QObject* volumeControls = namedObject(root.get(), "clipVolumeControls");
        require(opacityControls && speedControls && volumeControls,
                "Inspector clip property groups are missing");
        require(opacityControls->property("visible").toBool()
                    && !speedControls->property("visible").toBool()
                    && !volumeControls->property("visible").toBool(),
                "Text clip exposed unsupported speed or volume controls in the Inspector");
        requestNewProject(engine, root.get());
        require(dialog->property("visible").toBool(),
                "New project did not open the unsaved changes dialog");
        require(root->property("pendingProjectAction").toString() == QStringLiteral("new"),
                "New project request was not retained while awaiting a decision");
        click(cancelButton, "Cancel decision button is missing");
        require(!dialog->property("visible").toBool()
                    && root->property("pendingProjectAction").toString().isEmpty()
                    && projectVm.hasUnsavedChanges()
                    && clipCount(projectVm.tracks()) == 1,
                "Cancel did not preserve the edited project and clear the pending action");

        requestNewProject(engine, root.get());
        click(discardButton, "Discard decision button is missing");
        require(projectVm.projectName() == QStringLiteral("Novo Projeto")
                    && !projectVm.hasUnsavedChanges()
                    && clipCount(projectVm.tracks()) == 0
                    && root->property("pendingProjectAction").toString().isEmpty(),
                "Discard did not create a clean project");

        QTemporaryDir temporaryDirectory;
        require(temporaryDirectory.isValid(), "Could not create a temporary project directory");
        const QString savedPath = temporaryDirectory.filePath(QStringLiteral("main-window-flow.editorproj"));
        projectVm.addTextClip(QStringLiteral("saved before new project"), 5.0);
        projectVm.saveProject(savedPath);
        require(QFileInfo::exists(savedPath) && projectVm.hasSavedProjectPath()
                    && !projectVm.hasUnsavedChanges(),
                "Could not establish a saved project path for the save path");

        projectVm.addTextClip(QStringLiteral("pending edit"), 5.0);
        require(projectVm.hasUnsavedChanges(), "Could not prepare the dirty saved project");
        requestNewProject(engine, root.get());
        require(dialog->property("visible").toBool(),
                "Saved project edit did not open the unsaved changes dialog");
        click(saveButton, "Save decision button is missing");
        require(waitUntil([&] {
            return !projectVm.hasSavedProjectPath()
                && !projectVm.hasUnsavedChanges()
                && root->property("pendingProjectAction").toString().isEmpty();
        }), "Save decision did not finish saving before starting a new project");
        require(QFileInfo(savedPath).size() > 0 && clipCount(projectVm.tracks()) == 0,
                "Save decision did not persist the edited project and reset the editor");

        const int originalWidth = projectVm.projectWidth();
        const int originalHeight = projectVm.projectHeight();
        const double originalFps = projectVm.projectFps();
        const int originalBitrate = projectVm.projectBitrateMbps();
        openProjectProperties(root.get());
        QObject* verticalPreset = namedObject(root.get(), "presetVertical");
        QObject* widthInput = namedObject(root.get(), "projectWidthInput");
        QObject* heightInput = namedObject(root.get(), "projectHeightInput");
        QObject* cancelProperties = namedObject(root.get(), "cancelProjectPropertiesButton");
        require(verticalPreset && widthInput && heightInput && cancelProperties,
                "Project properties preset controls are missing");
        click(verticalPreset, "Vertical project preset is missing");
        require(widthInput->property("text").toString() == QStringLiteral("1080")
                    && heightInput->property("text").toString() == QStringLiteral("1920"),
                "Vertical preset did not fill the project dimensions");
        click(cancelProperties, "Project properties cancel button is missing");
        require(!namedObject(root.get(), "projectPropertiesDialog")->property("visible").toBool()
                    && projectVm.projectWidth() == originalWidth
                    && projectVm.projectHeight() == originalHeight
                    && projectVm.projectFps() == originalFps
                    && projectVm.projectBitrateMbps() == originalBitrate,
                "Cancel applied project property edits");

        openProjectProperties(root.get());
        QObject* fourKPreset = namedObject(root.get(), "preset4k60");
        QObject* saveAsDefault = namedObject(root.get(), "saveProjectSettingsAsDefault");
        QObject* applyProperties = namedObject(root.get(), "applyProjectPropertiesButton");
        require(fourKPreset && saveAsDefault && applyProperties,
                "4K preset or project properties apply controls are missing");
        click(fourKPreset, "4K project preset is missing");
        require(widthInput->property("text").toString() == QStringLiteral("3840")
                    && heightInput->property("text").toString() == QStringLiteral("2160"),
                "4K preset did not fill the project dimensions");
        if (saveAsDefault->property("checked").toBool()) {
            click(saveAsDefault, "Save project defaults checkbox is missing");
        }
        click(applyProperties, "Apply project properties button is missing");
        require(!namedObject(root.get(), "projectPropertiesDialog")->property("visible").toBool()
                    && projectVm.projectWidth() == 3840
                    && projectVm.projectHeight() == 2160
                    && projectVm.projectFps() == 60.0
                    && projectVm.projectBitrateMbps() == 40,
                "Applying the 4K preset did not update the project settings");

        QObject* exportButton = namedObject(root.get(), "exportButton");
        QObject* exportDialog = namedObject(root.get(), "exportDialog");
        require(exportButton && exportDialog, "Export button or dialog is missing");
        click(exportButton, "Export button could not be clicked");
        require(exportDialog->property("visible").toBool(), "Export button did not open its dialog");

        {
            const int exportSavedWidth = projectVm.projectWidth(), exportSavedHeight = projectVm.projectHeight();
            const double exportSavedFps = projectVm.projectFps();
            const int exportSavedBitrate = projectVm.projectBitrateMbps();
            require(QMetaObject::invokeMethod(exportDialog, "close"), "Cannot close export settings");
            projectVm.applyProjectSettings(1080, 1920, 30000.0 / 1001, 500, false);
            require(QMetaObject::invokeMethod(exportDialog, "open"), "Cannot reopen export settings");
            auto* frameRateControl = namedObject(root.get(), "exportFpsCombo");
            auto* resolutionControl = namedObject(root.get(), "exportResolutionCombo");
            auto* bitrateControl = namedObject(root.get(), "exportBitrateCombo");
            require(frameRateControl && resolutionControl && bitrateControl, "Export settings controls missing");
            require(frameRateControl->property("currentIndex").toInt() == 3
                && std::abs(evaluateQml(engine, frameRateControl, QStringLiteral("rates[3]")).toDouble() - 30000.0 / 1001) < 1e-6,
                "Export dialog did not preserve fractional project FPS");
            require(evaluateQml(engine, resolutionControl, QStringLiteral("options[0].w === 1080 && options[0].h === 1920")).toBool(),
                "Export dialog did not preserve portrait project resolution");
            require(bitrateControl->property("currentIndex").toInt() == 8, "Export dialog lost the 500 Mbps option");
            require(QMetaObject::invokeMethod(exportDialog, "close"), "Cannot close export settings");
            projectVm.applyProjectSettings(exportSavedWidth, exportSavedHeight, exportSavedFps, exportSavedBitrate, false);
            require(QMetaObject::invokeMethod(exportDialog, "open"), "Cannot restore export settings");
        }

        QObject* capabilitiesLoader = namedObject(root.get(), "encoderCapabilitiesLoader");
        QObject* codecCombo = namedObject(root.get(), "exportCodecCombo");
        QObject* encoderCombo = namedObject(root.get(), "exportEncoderCombo");
        QObject* outputPathField = namedObject(root.get(), "exportFilePathField");
        QObject* startExportButton = namedObject(root.get(), "startExportButton");
        QObject* closeExportButton = namedObject(root.get(), "closeExportDialogButton");
        require(capabilitiesLoader && codecCombo && encoderCombo && outputPathField
                    && startExportButton && closeExportButton,
                "Export dialog capability or control objects are missing");
        require(waitUntil([&] { return !capabilitiesLoader->property("item").isNull(); }, 5000),
                "Export dialog did not load local encoder capabilities");
        require(waitUntil([&] {
                    const auto* vm = capabilitiesLoader->property("item").value<QObject*>();
                    return vm && !vm->property("isRefreshing").toBool();
                }, 15000), "Export encoder discovery did not finish");
        require(evaluateQml(engine, exportDialog, QStringLiteral("codecAvailable(0)")).toBool(),
                "H.264 is not available in the export dialog on this machine");

        const QObject* capabilitiesVm = capabilitiesLoader->property("item").value<QObject*>();
        require(capabilitiesVm != nullptr, "Export dialog capability ViewModel is null");
        const QVariantList capabilities = capabilitiesVm->property("encoderCapabilities").toList();
        for (const QVariant& value : capabilities) {
            const QVariantMap capability = value.toMap();
            const bool available = capability.value("available").toBool();
            const bool hasReason = !capability.value("unavailableReason").toString().isEmpty();
            require(available ? !hasReason : hasReason,
                    "Encoder capability reason does not match its availability state");
        }
        const std::array<const char*, 5> backendPrefixes = {
            "", "NVIDIA NVENC", "AMD AMF", "Intel Quick Sync", "Software (CPU)"
        };
        const auto capabilityAvailable = [&](const char* backendPrefix) {
            if (backendPrefix[0] == '\0') {
                for (const QVariant& value : capabilities) {
                    const QVariantMap capability = value.toMap();
                    if (capability.value("codec").toString() == QStringLiteral("H.264")
                        && capability.value("available").toBool()) return true;
                }
                return false;
            }
            for (const QVariant& value : capabilities) {
                const QVariantMap capability = value.toMap();
                if (capability.value("codec").toString() == QStringLiteral("H.264")
                    && capability.value("backend").toString().startsWith(QString::fromLatin1(backendPrefix))
                    && capability.value("available").toBool()) return true;
            }
            return false;
        };
        require(startExportButton->property("enabled").toBool() == false,
                "Export should be disabled until an output path is entered");
        for (int index = 0; index < static_cast<int>(backendPrefixes.size()); ++index) {
            const QString function = QStringLiteral("encoderAvailable(%1, 0)").arg(index);
            const bool uiAvailable = evaluateQml(engine, exportDialog, function).toBool();
            require(uiAvailable == capabilityAvailable(backendPrefixes[static_cast<size_t>(index)]),
                    "Export dialog encoder availability does not match local capabilities");
            const QString labelFunction = QStringLiteral("encoderLabel(%1)").arg(index);
            const QString label = evaluateQml(engine, exportDialog, labelFunction).toString();
            require(uiAvailable || label.contains(QStringLiteral("indisponível")),
                    "Unavailable encoder is not labeled in the export dialog");
        }

        outputPathField->setProperty("text", QStringLiteral("C:/temp/editor-test-output.mp4"));
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        const int automaticCodecIndex = codecCombo->property("currentIndex").toInt();
        const int automaticEncoderIndex = encoderCombo->property("currentIndex").toInt();
        const bool automaticEnabled = evaluateQml(
            engine, exportDialog,
            QStringLiteral("codecAvailable(%1) && encoderAvailable(%2, %1)")
                .arg(automaticCodecIndex).arg(automaticEncoderIndex)
        ).toBool();
        require(startExportButton->property("enabled").toBool() == automaticEnabled,
                "Export button availability does not match the automatic encoder option");

        codecCombo->setProperty("currentIndex", 2);
        encoderCombo->setProperty("currentIndex", 1);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        const int explicitCodecIndex = codecCombo->property("currentIndex").toInt();
        const int explicitEncoderIndex = encoderCombo->property("currentIndex").toInt();
        const bool explicitEncoderEnabled = evaluateQml(
            engine, exportDialog,
            QStringLiteral("codecAvailable(%1) && encoderAvailable(%2, %1)")
                .arg(explicitCodecIndex).arg(explicitEncoderIndex)
        ).toBool();
        require(startExportButton->property("enabled").toBool() == explicitEncoderEnabled,
                "Export button did not block an unavailable codec/encoder pair");
        click(closeExportButton, "Export dialog close button is missing");
        require(!exportDialog->property("visible").toBool(), "Export dialog close button did not close it");

        QObject* projectMenuButton = namedObject(root.get(), "projectMenuButton");
        QObject* projectMenu = namedObject(root.get(), "projectMenu");
        QObject* mediaPanelSlot = namedObject(root.get(), "mediaPanelSlot");
        QObject* mediaPanelLoader = namedObject(root.get(), "mediaBinPanelLoader");
        QObject* playerPanel = namedObject(root.get(), "playerPanel");
        QObject* topHorizontalSplit = namedObject(root.get(), "topHorizontalSplit");
        QObject* inspectorPanelSlot = namedObject(root.get(), "inspectorPanelSlot");
        QObject* inspectorPanelLoader = namedObject(root.get(), "inspectorPanelLoader");
        QObject* toggleMediaPanel = namedObject(root.get(), "toggleMediaPanelMenuItem");
        QObject* toggleInspectorPanel = namedObject(root.get(), "toggleInspectorPanelMenuItem");
        QObject* restorePanels = namedObject(root.get(), "restorePanelsMenuItem");
        QObject* hardwareDiagnosticsMenuItem = namedObject(root.get(), "hardwareDiagnosticsMenuItem");
        require(projectMenuButton && projectMenu && mediaPanelSlot && mediaPanelLoader
                    && playerPanel && topHorizontalSplit && inspectorPanelSlot && inspectorPanelLoader
                    && toggleMediaPanel && toggleInspectorPanel && restorePanels
                    && hardwareDiagnosticsMenuItem,
                "Workspace panel or diagnostics menu items are missing");

        window->show();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
        require(window->isVisible(), "Main window could not be shown for workspace layout validation");
        click(projectMenuButton, "Project and panels menu button is missing");
        require(projectMenu->property("visible").toBool(), "Project and panels menu did not open");
        const double playerWidthBeforeMediaHide = playerPanel->property("width").toDouble();
        click(toggleMediaPanel, "Media panel visibility action could not be triggered");
        settleQuickWindowLayout(window);
        require(!root->property("mediaPanelVisible").toBool()
                    && !mediaPanelSlot->property("visible").toBool()
                    && !mediaPanelLoader->property("visible").toBool()
                    && topHorizontalSplit->property("count").toInt() == 2,
                "Media panel did not hide from the workspace menu");
        require(playerPanel->property("width").toDouble() > playerWidthBeforeMediaHide + 100.0,
                "Hiding media did not give the preview more workspace width");
        click(projectMenuButton, "Project and panels menu button could not reopen");
        click(toggleMediaPanel, "Media panel could not be restored from the workspace menu");
        settleQuickWindowLayout(window);
        require(root->property("mediaPanelVisible").toBool()
                    && mediaPanelSlot->property("visible").toBool()
                    && mediaPanelLoader->property("visible").toBool()
                    && topHorizontalSplit->property("count").toInt() == 3
                    && mediaPanelSlot->property("width").toDouble() >= 220.0,
                "Media panel did not return after the workspace toggle");

        const double playerWidthBeforeInspectorHide = playerPanel->property("width").toDouble();
        click(projectMenuButton, "Project and panels menu button could not reopen");
        click(toggleInspectorPanel, "Properties panel visibility action could not be triggered");
        settleQuickWindowLayout(window);
        require(!root->property("inspectorPanelVisible").toBool()
                    && !inspectorPanelSlot->property("visible").toBool()
                    && !inspectorPanelLoader->property("visible").toBool()
                    && topHorizontalSplit->property("count").toInt() == 2,
                "Properties panel did not hide from the workspace menu");
        require(playerPanel->property("width").toDouble() > playerWidthBeforeInspectorHide + 100.0,
                "Hiding properties did not give the preview more workspace width");
        click(projectMenuButton, "Project and panels menu button could not reopen");
        click(restorePanels, "Restore panels action could not be triggered");
        settleQuickWindowLayout(window);
        require(root->property("mediaPanelVisible").toBool()
                    && root->property("inspectorPanelVisible").toBool()
                    && mediaPanelLoader->property("visible").toBool()
                    && inspectorPanelLoader->property("visible").toBool()
                    && mediaPanelSlot->property("visible").toBool()
                    && inspectorPanelSlot->property("visible").toBool()
                    && topHorizontalSplit->property("count").toInt() == 3
                    && mediaPanelSlot->property("width").toDouble() >= 220.0
                    && inspectorPanelSlot->property("width").toDouble() >= 200.0,
                "Restore panels action did not bring back the default workspace");

        QQuickItem* shortcutFocusTarget = qobject_cast<QQuickItem*>(projectMenuButton);
        require(shortcutFocusTarget != nullptr, "Project and panels button cannot receive keyboard focus");
        activateQuickWindow(window);
        shortcutFocusTarget->forceActiveFocus();
        require(waitUntil([&] { return window->activeFocusItem() == shortcutFocusTarget; }, 1000),
                "Project and panels button did not receive active focus before shortcut tests");
        const double playerWidthBeforeSearchReveal = playerPanel->property("width").toDouble();
        pressShortcut(window, Qt::Key_1, Qt::ControlModifier);
        settleQuickWindowLayout(window);
        const bool mediaHiddenAndExpanded = waitUntil([&] {
            return !root->property("mediaPanelVisible").toBool()
                && topHorizontalSplit->property("count").toInt() == 2
                && playerPanel->property("width").toDouble() > playerWidthBeforeSearchReveal + 100.0;
        }, 1000);
        if (!mediaHiddenAndExpanded) {
            const QVariant detachedSlot = root->property("detachedMediaPanelSlot");
            const QQuickItem* focusItem = window->activeFocusItem();
            throw std::runtime_error(QStringLiteral(
                "Ctrl+1 did not hide media (visible=%1, splitCount=%2, slotVisible=%3, detached=%4, previewWidth=%5/%6, active=%7, focus=%8)")
                .arg(root->property("mediaPanelVisible").toBool())
                .arg(topHorizontalSplit->property("count").toInt())
                .arg(mediaPanelSlot->property("visible").toBool())
                .arg(detachedSlot.value<QObject*>() != nullptr)
                .arg(playerPanel->property("width").toDouble())
                .arg(playerWidthBeforeSearchReveal)
                .arg(window->isActive())
                .arg(focusItem ? focusItem->objectName() : QStringLiteral("<none>"))
                .toStdString());
        }
        QObject* mediaSearchInput = namedObject(root.get(), "mediaSearchInput");
        require(mediaSearchInput != nullptr, "Media search field is missing");
        pressShortcut(window, Qt::Key_F, Qt::ControlModifier);
        settleQuickWindowLayout(window);
        activateQuickWindow(window);
        const bool searchRevealedAndFocused = waitUntil([&] {
            return root->property("mediaPanelVisible").toBool()
                && mediaPanelSlot->property("visible").toBool()
                && topHorizontalSplit->property("count").toInt() == 3
                && mediaSearchInput->property("activeFocus").toBool();
        }, 1000);
        if (!searchRevealedAndFocused) {
            throw std::runtime_error(QStringLiteral(
                "Ctrl+F did not reveal and focus media search (panel=%1, slot=%2, split=%3, activeFocus=%4, visible=%5, enabled=%6, focus=%7, windowActive=%8, focusItem=%9)")
                .arg(root->property("mediaPanelVisible").toBool())
                .arg(mediaPanelSlot->property("visible").toBool())
                .arg(topHorizontalSplit->property("count").toInt())
                .arg(mediaSearchInput->property("activeFocus").toBool())
                .arg(mediaSearchInput->property("visible").toBool())
                .arg(mediaSearchInput->property("enabled").toBool())
                .arg(mediaSearchInput->property("focus").toBool())
                .arg(window->isActive())
                .arg(window->activeFocusItem() ? window->activeFocusItem()->objectName() : QStringLiteral("<none>"))
                .toStdString());
        }
        pressShortcut(window, Qt::Key_2, Qt::ControlModifier);
        require(root->property("inspectorPanelVisible").toBool(),
                "Ctrl+2 changed the workspace while a text field had focus");
        shortcutFocusTarget->forceActiveFocus();
        require(waitUntil([&] { return window->activeFocusItem() == shortcutFocusTarget; }, 1000),
                "Project and panels button did not regain focus before Ctrl+2");
        const double playerWidthBeforeInspectorShortcut = playerPanel->property("width").toDouble();
        pressShortcut(window, Qt::Key_2, Qt::ControlModifier);
        settleQuickWindowLayout(window);
        require(waitUntil([&] {
                    return !root->property("inspectorPanelVisible").toBool()
                        && topHorizontalSplit->property("count").toInt() == 2
                        && playerPanel->property("width").toDouble() > playerWidthBeforeInspectorShortcut + 100.0;
                }, 1000),
                "Ctrl+2 did not hide properties and expand the preview");
        shortcutFocusTarget->forceActiveFocus();
        require(waitUntil([&] { return window->activeFocusItem() == shortcutFocusTarget; }, 1000),
                "Project and panels button did not regain focus before restoring Ctrl+2");
        pressShortcut(window, Qt::Key_2, Qt::ControlModifier);
        settleQuickWindowLayout(window);
        const bool inspectorRestored = waitUntil([&] {
            return root->property("inspectorPanelVisible").toBool()
                && topHorizontalSplit->property("count").toInt() == 3;
        }, 1000);
        if (!inspectorRestored) {
            const QVariant detachedSlot = root->property("detachedInspectorPanelSlot");
            const QQuickItem* focusItem = window->activeFocusItem();
            throw std::runtime_error(QStringLiteral(
                "Ctrl+2 did not restore properties (visible=%1, splitCount=%2, slotVisible=%3, detached=%4, active=%5, focus=%6)")
                .arg(root->property("inspectorPanelVisible").toBool())
                .arg(topHorizontalSplit->property("count").toInt())
                .arg(inspectorPanelSlot->property("visible").toBool())
                .arg(detachedSlot.value<QObject*>() != nullptr)
                .arg(window->isActive())
                .arg(focusItem ? focusItem->objectName() : QStringLiteral("<none>"))
                .toStdString());
        }

        shortcutFocusTarget->forceActiveFocus();
        require(waitUntil([&] { return window->activeFocusItem() == shortcutFocusTarget; }, 1000),
                "Project and panels button did not regain focus before full-focus shortcuts");
        const double playerWidthBeforeFullFocus = playerPanel->property("width").toDouble();
        pressShortcut(window, Qt::Key_1, Qt::ControlModifier);
        pressShortcut(window, Qt::Key_2, Qt::ControlModifier);
        settleQuickWindowLayout(window);
        require(waitUntil([&] {
                    return !root->property("mediaPanelVisible").toBool()
                        && !root->property("inspectorPanelVisible").toBool()
                        && topHorizontalSplit->property("count").toInt() == 1
                        && playerPanel->property("width").toDouble() > playerWidthBeforeFullFocus + 300.0;
                }, 1000),
                "Hiding both side panels did not give the preview the full workspace");
        click(projectMenuButton, "Project and panels menu button could not open in full focus mode");
        click(restorePanels, "Restore panels action could not restore the full workspace");
        settleQuickWindowLayout(window);
        require(waitUntil([&] {
                    return root->property("mediaPanelVisible").toBool()
                        && root->property("inspectorPanelVisible").toBool()
                        && topHorizontalSplit->property("count").toInt() == 3;
                }, 1000),
                "Restoring both panels did not return the full workspace");
        QObject* lightThemeAction = namedObject(root.get(), "lightThemeMenuItem");
        QObject* darkThemeAction = namedObject(root.get(), "darkThemeMenuItem");
        require(lightThemeAction && darkThemeAction, "Theme menu actions are missing");
        for (const QString mode : {QString("light"), QString("dark")}) {
            click(projectMenuButton, "Project menu did not open for theme selection");
            click(mode == "light" ? lightThemeAction : darkThemeAction,
                  "Theme action could not be clicked");
            require(projectVm.themeMode() == mode, "Theme menu did not update the application");
            editor::app::ProjectViewModel reopened;
            require(reopened.themeMode() == mode, "Theme did not persist across ViewModel recreation");
            reopened.shutdown();
        }
        shortcutFocusTarget->forceActiveFocus();
        activateQuickWindow(window);
        const auto previousVisibility = window->visibility();
        QTest::keyClick(window, Qt::Key_F11);
        require(waitUntil([&] { return window->visibility() == QWindow::FullScreen; }),
                "F11 did not enter fullscreen");
        QTest::keyClick(window, Qt::Key_F11);
        require(waitUntil([&] { return window->visibility() == previousVisibility; }),
                "F11 did not restore the window");
        window->hide();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);

        QObject* hardwareDialog = namedObject(root.get(), "hardwareDialog");
        click(projectMenuButton, "Project and panels menu button could not reopen");
        click(hardwareDiagnosticsMenuItem, "GPU diagnostics menu action is missing");
        require(waitUntil([&] { return hardwareDialog && hardwareDialog->property("visible").toBool(); }),
                "GPU diagnostics menu action did not open its dialog");
        QObject* diagnosticPanel = namedObject(root.get(), "diagnosticPanel");
        QObject* diagnosticVm = namedObject(root.get(), "diagnosticViewModel");
        require(waitUntil([&] { return diagnosticPanel && diagnosticVm; }),
                "GPU diagnostics panel or its encoder ViewModel did not load");
        require(waitUntil([&] { return !diagnosticVm->property("isRefreshing").toBool(); }, 15000),
                "GPU diagnostics refresh did not finish");
        const QVariantList diagnosticCapabilities = diagnosticVm->property("encoderCapabilities").toList();
        require(!diagnosticCapabilities.isEmpty(), "GPU diagnostics panel has no encoder capability rows");
        for (const QVariant& value : diagnosticCapabilities) {
            const QVariantMap capability = value.toMap();
            const bool available = capability.value("available").toBool();
            const bool hasReason = !capability.value("unavailableReason").toString().isEmpty();
            require(available ? !hasReason : hasReason,
                    "GPU diagnostics panel did not expose the encoder availability reason");
        }
        require(QMetaObject::invokeMethod(hardwareDialog, "close", Qt::DirectConnection),
                "GPU diagnostics dialog does not expose close()");
        require(waitUntil([&] { return !hardwareDialog->property("visible").toBool(); }),
                "GPU diagnostics dialog did not close");

        const std::filesystem::path testMedia = test_support::ensureVideoFixture();
        require(!testMedia.empty(), "Could not create the end-to-end video fixture");
        QTemporaryDir longMediaDirectory;
        require(longMediaDirectory.isValid(), "Could not create the long-name media directory");
        const QString testMediaPath = longMediaDirectory.filePath(QStringLiteral("captura_de_video_com_nome_longo_para_validar_o_layout_responsivo_sem_perder_os_detalhes_do_arquivo.mp4"));
        require(QFile::copy(QString::fromStdWString(testMedia.wstring()), testMediaPath), "Could not copy the long-name media fixture");
        require(QFileInfo::exists(testMediaPath), "End-to-end video fixture does not exist");

        QObject* importButton = namedObject(root.get(), "mediaBinImportButton");
        QObject* importDialog = namedObject(root.get(), "mediaImportDialog");
        require(importButton && importDialog, "Media import button or file dialog is missing");
        forceNonNativeFileDialog(importDialog);
        click(importButton, "Media import button could not be clicked");
        require(waitUntil([&] { return importDialog->property("visible").toBool(); }),
                "Media import button did not open its file dialog");
        acceptFileSelection(importDialog, testMediaPath);
        require(waitUntil([&] { return projectVm.assets().size() == 1; }, 10000),
                "Accepting the media file did not import it into the project");
        const QVariantMap importedAsset = projectVm.assets().first().toMap();
        require(importedAsset.value("hasVideo").toBool()
                    && importedAsset.value("resolution").toString() == QStringLiteral("320x180")
                    && importedAsset.value("codec").toString() == QStringLiteral("h264"),
                "Imported asset metadata does not match the H.264 source fixture");

        QObject* mediaBinPanel = namedObject(root.get(), "mediaBinPanel");
        QObject* mediaDropArea = namedObject(root.get(), "mediaDropArea");
        QObject* mediaDropOverlay = namedObject(root.get(), "mediaDropOverlay");
        require(mediaBinPanel && mediaDropArea && mediaDropOverlay,
                "Media library drag-and-drop target is missing");
        const QString droppedFirstPath = longMediaDirectory.filePath(QStringLiteral("dropped video 01.mp4"));
        const QString droppedSecondPath = longMediaDirectory.filePath(QStringLiteral("dropped video 02.mp4"));
        require(QFile::copy(QString::fromStdWString(testMedia.wstring()), droppedFirstPath)
                    && QFile::copy(QString::fromStdWString(testMedia.wstring()), droppedSecondPath),
                "Could not create the multi-file drag-and-drop fixtures");
        const QVariantList droppedUrls = {
            QVariant::fromValue(QUrl::fromLocalFile(droppedFirstPath)),
            QVariant::fromValue(QUrl::fromLocalFile(droppedSecondPath))
        };
        const QVariantList remoteUrls = {
            QVariant::fromValue(QUrl(QStringLiteral("https://example.invalid/remote.mp4")))
        };
        QVariant hasLocalFile;
        QVariant hasRemoteFile;
        require(QMetaObject::invokeMethod(
                    mediaBinPanel, "hasLocalFileUrl", Qt::DirectConnection,
                    Q_RETURN_ARG(QVariant, hasLocalFile),
                    Q_ARG(QVariant, QVariant::fromValue(droppedUrls)))
                    && QMetaObject::invokeMethod(
                        mediaBinPanel, "hasLocalFileUrl", Qt::DirectConnection,
                        Q_RETURN_ARG(QVariant, hasRemoteFile),
                        Q_ARG(QVariant, QVariant::fromValue(remoteUrls)))
                    && hasLocalFile.toBool() && !hasRemoteFile.toBool(),
                "Media drop target did not accept local files and reject remote URLs");
        mediaBinPanel->setProperty("mediaDropActive", true);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
        require(mediaDropOverlay->property("visible").toBool(),
                "Media drop target did not show its import prompt while active");
        mediaBinPanel->setProperty("mediaDropActive", false);

        QMetaObject::invokeMethod(root.get(), "setMediaPanelVisible", Q_ARG(QVariant, QVariant(true)));
        window->show();
        settleQuickWindowLayout(window);
        activateQuickWindow(window);
        QQuickItem* mediaDropItem = namedQuickItem(window->contentItem(), QStringLiteral("mediaDropArea"));
        require(mediaDropItem && mediaDropItem->width() > 0.0 && mediaDropItem->height() > 0.0,
                "Media drop target has no visible geometry for a Qt drag event");
        QMimeData localDragData;
        localDragData.setUrls({QUrl::fromLocalFile(droppedFirstPath),
                               QUrl::fromLocalFile(droppedSecondPath)});
        const QPoint dropPosition = mediaDropItem->mapToScene(
            QPointF(mediaDropItem->width() / 2.0, mediaDropItem->height() / 2.0)).toPoint();
        QDragEnterEvent localDragEnter(dropPosition, Qt::CopyAction, &localDragData,
                                       Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &localDragEnter);
        require(localDragEnter.isAccepted(),
                "Qt drag-enter event was not accepted for local media files");
        QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
        require(mediaDropOverlay->property("visible").toBool(),
                "Qt drag-enter event did not show the media import prompt");
        QDragMoveEvent localDragMove(dropPosition, Qt::CopyAction, &localDragData,
                                     Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &localDragMove);
        QDropEvent localDrop(dropPosition, Qt::CopyAction, &localDragData,
                             Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &localDrop);
        require(localDrop.isAccepted()
                    && waitUntil([&] { return projectVm.assets().size() == 3; }, 10000),
                "Dropping two local media files through Qt did not import both into the library");

        QMimeData remoteDragData;
        remoteDragData.setUrls({QUrl(QStringLiteral("https://example.invalid/remote.mp4"))});
        QDragEnterEvent remoteDragEnter(dropPosition, Qt::CopyAction, &remoteDragData,
                                        Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &remoteDragEnter);
        require(!remoteDragEnter.isAccepted()
                    && !mediaDropOverlay->property("visible").toBool(),
                "Qt drag-enter event accepted a remote URL as local media");

        const int restoredWindowWidth = window->width();
        window->setWidth(860);
        QMetaObject::invokeMethod(root.get(), "setMediaPanelVisible", Q_ARG(QVariant, QVariant(true)));
        window->show();
        settleQuickWindowLayout(window);
        require(waitUntil([&] {
            return namedQuickItem(window->contentItem(),QStringLiteral("mediaAssetCard"))
                && namedQuickItem(window->contentItem(),QStringLiteral("mediaAssetNameText"))
                && namedQuickItem(window->contentItem(),QStringLiteral("mediaAssetMetadataText"));
        },5000),
                "Media library did not materialize an imported asset after its asynchronous update");
        QQuickItem* mediaAssetCard = namedQuickItem(
            window->contentItem(), QStringLiteral("mediaAssetCard"));
        QQuickItem* mediaAssetName = namedQuickItem(
            window->contentItem(), QStringLiteral("mediaAssetNameText"));
        QQuickItem* mediaAssetMetadata = namedQuickItem(
            window->contentItem(), QStringLiteral("mediaAssetMetadataText"));
        require(mediaAssetCard && mediaAssetName && mediaAssetMetadata,
                "Media asset text items are missing at the narrow workspace width");
        require(mediaAssetName->property("truncated").toBool()
                    || mediaAssetMetadata->property("truncated").toBool(),
                "The narrow media panel did not exercise its text-elision path");
        require(!mediaAssetCard->property("fullDetailsTooltipRequested").toBool(),
                "The full media tooltip appeared before the pointer reached the truncated info");
        const QString fullAssetTooltip = mediaAssetCard->property("fullDetailsTooltipText").toString();
        require(fullAssetTooltip.contains(importedAsset.value("name").toString())
                    && fullAssetTooltip.contains(QStringLiteral("320x180"))
                    && fullAssetTooltip.contains(QStringLiteral("h264")),
                "The media tooltip does not retain the full asset name and metadata");
        movePointer(window, mediaAssetName);
        const bool tooltipRequested = waitUntil(
            [&] { return mediaAssetCard->property("fullDetailsTooltipRequested").toBool(); });
        if (!tooltipRequested) {
            const QPointF pointerScenePosition = mediaAssetName->mapToScene(
                QPointF(mediaAssetName->width() / 2.0, mediaAssetName->height() / 2.0));
            throw std::runtime_error(QStringLiteral(
                "Hovering truncated media info did not request the complete tooltip (name=%1, metadata=%2, point=%3x%4, window=%5x%6, cardHover=%7, infoHover=%8, active=%9)")
                .arg(mediaAssetName->property("truncated").toBool())
                .arg(mediaAssetMetadata->property("truncated").toBool())
                .arg(pointerScenePosition.x())
                .arg(pointerScenePosition.y())
                .arg(window->width())
                .arg(window->height())
                .arg(mediaAssetCard->property("cardHoverActive").toBool())
                .arg(mediaAssetCard->property("infoHoverActive").toBool())
                .arg(window->isActive()).toStdString());
        }
        window->setWidth(restoredWindowWidth);
        settleQuickWindowLayout(window);

        QObject* insertAssetButton = namedQuickItem(
            window->contentItem(), QStringLiteral("mediaBinInsertAssetButton"));
        require(insertAssetButton, "Media bin Insert button is missing after import");
        click(insertAssetButton, "Media bin Insert button could not be clicked");
        require(clipCount(projectVm.tracks()) == 1,
                "Media bin Insert button did not add the imported video to the timeline");
        require(waitUntil([&] {
                    const QVariantMap selectedProps = projectVm.selectedClipProps();
                    return !projectVm.selectedClipId().isEmpty()
                        && selectedProps.value("hasVideo").toBool()
                        && !selectedProps.value("name").toString().isEmpty();
                }),
                "Media bin Insert did not select the new clip for the Inspector");
        QQuickItem* inspectorProperties = namedQuickItem(
            window->contentItem(), QStringLiteral("inspectorClipProperties"));
        QQuickItem* inspectorEmptyState = namedQuickItem(
            window->contentItem(), QStringLiteral("inspectorEmptyState"));
        require(inspectorProperties && inspectorEmptyState,
                "Inspector selection and empty-state items are missing");
        require(waitUntil([&] {
                    return inspectorProperties->isVisible() && !inspectorEmptyState->isVisible();
                }),
                "Inspector did not replace its empty state with clip properties after Insert");
        require(waitUntil([&] { return !projectVm.previewFrameUrl().isEmpty(); }, 10000),
                "Inserted video did not produce a preview frame");

        for (const auto& entry : std::vector<std::pair<const char*, const char*>>{
                 {"zoomEasingSelector", "zoomEasing"},
                 {"effectPresetSelector", "effectPreset"}}) {
            QObject* selector = namedObject(root.get(), entry.first);
            require(selector, "Visual adjustment selector is missing");
            const int original = projectVm.selectedClipProps().value(entry.second).toInt();
            const int value = original == 0 ? 1 : 0;
            selector->setProperty("currentIndex", value);
            require(QMetaObject::invokeMethod(selector, "activated", Q_ARG(int, value)),
                    "Visual adjustment selector could not activate");
            require(projectVm.selectedClipProps().value(entry.second).toInt() == value,
                    "Visual adjustment selector did not update the clip");
            projectVm.undo();
        }

        QObject* saveProjectButton = namedObject(root.get(), "saveProjectButton");
        QObject* saveProjectDialog = namedObject(root.get(), "saveProjectDialog");
        require(saveProjectButton && saveProjectDialog,
                "Save project button or file dialog is missing");
        forceNonNativeFileDialog(saveProjectDialog);
        click(saveProjectButton, "Save project button could not be clicked");
        require(waitUntil([&] { return saveProjectDialog->property("visible").toBool(); }),
                "Save project button did not open Save As");
        acceptFileSelection(saveProjectDialog, savedPath);
        require(waitUntil([&] {
            return projectVm.hasSavedProjectPath() && !projectVm.hasUnsavedChanges();
        }), "Save As did not save the imported timeline project");
        require(QFileInfo(savedPath).size() > 0 && clipCount(projectVm.tracks()) == 1,
                "Saved project file or imported timeline clip is missing");

        requestNewProject(engine, root.get());
        require(projectVm.assets().isEmpty() && clipCount(projectVm.tracks()) == 0,
                "New project did not clear the imported timeline before reopening");
        QObject* openProjectButton = namedObject(root.get(), "openProjectButton");
        QObject* openProjectDialog = namedObject(root.get(), "openProjectDialog");
        require(openProjectButton && openProjectDialog,
                "Open project button or file dialog is missing");
        forceNonNativeFileDialog(openProjectDialog);
        click(openProjectButton, "Open project button could not be clicked");
        require(waitUntil([&] { return openProjectDialog->property("visible").toBool(); }),
                "Open project button did not open its file dialog");
        acceptFileSelection(openProjectDialog, savedPath);
        require(waitUntil([&] {
            return projectVm.assets().size() == 3 && clipCount(projectVm.tracks()) == 1;
        }), "Opening the saved project did not restore its media and timeline");
        require(!projectVm.hasUnsavedChanges(), "Opening the saved project left it dirty");

        click(exportButton, "Export button could not be reopened for the end-to-end export");
        require(waitUntil([&] { return exportDialog->property("visible").toBool(); }),
                "Export dialog did not reopen for the end-to-end export");
        require(waitUntil([&] { return !capabilitiesLoader->property("item").isNull(); }, 5000),
                "Export dialog capabilities were not available for the end-to-end export");
        QObject* resolutionCombo = namedObject(root.get(), "exportResolutionCombo");
        QObject* fpsCombo = namedObject(root.get(), "exportFpsCombo");
        QObject* bitrateCombo = namedObject(root.get(), "exportBitrateCombo");
        QObject* audioBitrateCombo = namedObject(root.get(), "exportAudioBitrateCombo");
        QObject* audioSampleRateCombo = namedObject(root.get(), "exportAudioSampleRateCombo");
        QObject* audioChannelsCombo = namedObject(root.get(), "exportAudioChannelsCombo");
        require(resolutionCombo && fpsCombo && bitrateCombo,
                "Export resolution, frame rate or bitrate selector is missing");
        require(audioBitrateCombo && audioSampleRateCombo && audioChannelsCombo, "Audio export selectors are missing");
        require(audioBitrateCombo->property("currentIndex").toInt() == 4
            && audioSampleRateCombo->property("currentIndex").toInt() == 1
            && audioChannelsCombo->property("currentIndex").toInt() == 1, "Default audio export settings changed");
        audioBitrateCombo->setProperty("currentIndex", 5);
        audioSampleRateCombo->setProperty("currentIndex", 0);
        audioChannelsCombo->setProperty("currentIndex", 0);

        require(!projectVm.revealExportedFile(), "Folder action opened before a successful export");
        const QString exportedPath = temporaryDirectory.filePath(QStringLiteral("renderização final.mp4"));
        outputPathField->setProperty("text", exportedPath);
        const int hdResolutionIndex = evaluateQml(engine, resolutionCombo,
            QStringLiteral("options.findIndex(function(o) { return o.w === 1280 && o.h === 720; })")).toInt();
        require(hdResolutionIndex >= 0, "720p resolution option is missing");
        resolutionCombo->setProperty("currentIndex", hdResolutionIndex);
        fpsCombo->setProperty("currentIndex", 0);
        bitrateCombo->setProperty("currentIndex", 0);
        codecCombo->setProperty("currentIndex", 0);
        const bool nvidiaH264Available = evaluateQml(
            engine, exportDialog, QStringLiteral("encoderAvailable(1, 0)")).toBool();
        const bool nvidiaHevcAvailable = evaluateQml(
            engine, exportDialog, QStringLiteral("encoderAvailable(1, 1)")).toBool();
        encoderCombo->setProperty("currentIndex", nvidiaH264Available ? 1 : 0);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
        require(startExportButton->property("enabled").toBool(),
                "Export remained disabled for the locally available H.264 automatic encoder");

        bool exportFinished = false;
        bool exportSucceeded = false;
        QString exportMessage;
        QString usedEncoderStatus;
        int loggedExportPercent=-1;
        const QMetaObject::Connection encoderStatusConnection = QObject::connect(
            &projectVm, &editor::app::ProjectViewModel::exportProgressChanged, &app,
            [&] {
                const int percent=static_cast<int>(projectVm.exportProgress()*100)/10*10;
                if(percent!=loggedExportPercent || !projectVm.isExporting()) {
                    loggedExportPercent=percent;
                    std::cerr << "[UiExport] progress=" << percent << " active=" << projectVm.isExporting() << " status=" << projectVm.exportStatus().toStdString() << std::endl;
                }
                if (projectVm.exportStatus().startsWith(QStringLiteral("Codificando com:"))) {
                    usedEncoderStatus = projectVm.exportStatus();
                }
            });
        const QMetaObject::Connection exportConnection = QObject::connect(
            &projectVm, &editor::app::ProjectViewModel::exportFinished, &app,
            [&](bool succeeded, const QString& message) {
                exportFinished = true;
                exportSucceeded = succeeded;
                exportMessage = message;
            });
        QElapsedTimer exportWall; exportWall.start();
        click(startExportButton, "Start Export button could not be clicked");
        require(waitUntil([&] { return exportFinished; }, 60000),
                "Export did not finish within 60 seconds");
        QObject::disconnect(exportConnection);
        QObject::disconnect(encoderStatusConnection);
        require(exportSucceeded,
                (std::string("UI export failed: ") + exportMessage.toStdString()).c_str());
        require(!usedEncoderStatus.isEmpty(), "UI export did not report the encoder it used");
        if (nvidiaH264Available) {
            require(usedEncoderStatus.contains(QStringLiteral("NVIDIA NVENC")),
                    "UI selected NVIDIA H.264 but the export did not use NVENC");
        }
        require(QFileInfo(exportedPath).size() > 1024,
                "UI export did not produce a non-empty MP4 file");

        require(projectVm.exportElapsedSeconds()>0 && projectVm.exportElapsedSeconds()<=exportWall.elapsed()/1000.0+.1,
                "Export duration was not measured over the real export");
        require(projectVm.exportedFilePath()==exportedPath,"Completed output path does not match the rendered file");
        const double completedSeconds=projectVm.exportElapsedSeconds();
        QTest::qWait(70);
        require(projectVm.exportElapsedSeconds()==completedSeconds,"Completed export timer kept running");
        QObject* showFolder=namedObject(root.get(),"showExportFolderButton");
        QObject* elapsedLabel=namedObject(root.get(),"exportElapsedLabel");
        require(showFolder && showFolder->property("visible").toBool() && showFolder->property("enabled").toBool(),
                "Successful export did not offer its output folder");
        require(!startExportButton->property("visible").toBool(),"Successful export still shows Start Export");
        require(elapsedLabel && elapsedLabel->property("visible").toBool()
                    && elapsedLabel->property("text").toString().contains(QStringLiteral("Tempo de exportação:")),
                "Successful export did not show elapsed time");
        require(!outputPathField->property("enabled").toBool(),"Completed output controls remained editable");
        require(evaluateQml(engine,exportDialog,QStringLiteral("formatExportDuration(61)")).toString()==QStringLiteral("1 min 01 s"),
                "Export minute duration formatting is wrong");
        require(evaluateQml(engine,exportDialog,QStringLiteral("formatExportDuration(3661)")).toString()==QStringLiteral("1 h 01 min 01 s"),
                "Export hour duration formatting is wrong");
        ExportFolderProbe folderProbe;
        QDesktopServices::setUrlHandler("file",&folderProbe,"capture");
        click(showFolder,"Output folder button could not be clicked");
        QDesktopServices::unsetUrlHandler("file");
        require(folderProbe.calls==1 && folderProbe.capturedUrl.toLocalFile()==QFileInfo(exportedPath).absolutePath(),
                "Output folder button did not open the actual exported file directory");
        const QString captures=qEnvironmentVariable("EDITOR_EXPORT_CAPTURE_DIR");
        if (!captures.isEmpty()) {
            QDir().mkpath(captures); window->show(); window->requestActivate();
            for (const QSize size : {QSize(860,560),QSize(1280,720)}) {
                for (const QString mode : {QString("dark"),QString("light")}) {
                    projectVm.setThemeMode(mode); window->resize(size); QTest::qWait(150);
                    require(window->grabWindow().save(captures+QString("/completed-%1-%2.png").arg(size.width()).arg(mode)),"Completion screenshot failed");
                }
            }
            window->hide();
        }
        require(QMetaObject::invokeMethod(exportDialog,"close",Qt::DirectConnection),"Export dialog did not close");
        require(QMetaObject::invokeMethod(exportDialog,"open",Qt::DirectConnection),"Export dialog did not reopen");
        QCoreApplication::processEvents(QEventLoop::AllEvents,100);
        require(startExportButton->property("visible").toBool() && !showFolder->property("visible").toBool()
                    && outputPathField->property("enabled").toBool(),"Reopening export did not prepare a new render");
        projectVm.startExportWithOptions(exportedPath,0,720,30,8,"h264","auto");
        require(!exportDialog->property("exportCompleted").toBool() && !showFolder->property("visible").toBool()
                    && startExportButton->property("visible").toBool(),"A failed export offered a success action instead of retry");
        require(projectVm.exportedFilePath().isEmpty(),"Failed export retained the previous completed path");
        require(!projectVm.exportCanRetryOnCpu(), "Invalid parameters incorrectly offered a CPU retry");
        require(QMetaObject::invokeMethod(exportDialog,"close",Qt::DirectConnection),"Export error dialog did not close");
        std::cout << "[TestMainWindowUi] Completion duration=" << completedSeconds << " s, output folder, retry and reopen states: OK\n";

        editor::media::MediaProbe exportProbe;
        const auto exportedInfo = exportProbe.probe(std::filesystem::path(exportedPath.toStdWString()));
        require(exportedInfo.isOk(), "UI export could not be reopened by MediaProbe");
        const auto* exportedVideo = exportedInfo.value().primaryVideo();
        require(exportedVideo && exportedVideo->codecName == "h264"
                    && exportedVideo->width == 1280 && exportedVideo->height == 720,
                "UI export codec or resolution does not match the selected H.264 720p options");
        require(std::abs(exportedInfo.value().durationSeconds - 12.0) < 0.2,
                "UI export duration does not match the imported timeline");
        require(exportedInfo.value().hasAudio() && exportedInfo.value().primaryAudio()->sampleRate == 44100
            && exportedInfo.value().primaryAudio()->channels == 1 && usedEncoderStatus.contains("256 kbps"),
            "UI export ignored selected audio bitrate, sample rate or mono channels");

        if (nvidiaHevcAvailable) {
            editor::exporter::ExportSettings probeSettings;
            probeSettings.outputPath = temporaryDirectory.filePath("hevc-capability-probe.mp4").toStdString();
            probeSettings.width = 1280; probeSettings.height = 720;
            probeSettings.fps = editor::core::Rational(30, 1);
            probeSettings.bitrateMbps = 500; probeSettings.videoCodec = "hevc";
            probeSettings.encoderPreference = "nvidia"; probeSettings.enableAudio = false;
            editor::exporter::ExportPipeline capabilityProbe;
            const auto opened = capabilityProbe.initialize(probeSettings);
            const bool hardwareRejected = !opened && capabilityProbe.videoEncoderUnavailable();
            capabilityProbe.abort();
            if (hardwareRejected) {
                if (!captures.isEmpty()) {
                    window->show(); window->requestActivate(); QTest::qWait(250);
                }
                require(QMetaObject::invokeMethod(exportDialog, "open"), "Cannot reopen export for hardware recovery");
                require(waitUntil([&] {
                    return evaluateQml(engine, exportDialog, QStringLiteral("encoderAvailable(4, 1)")).toBool();
                }, 15000), "HEVC software capability did not finish loading");
                const QString retryPath = temporaryDirectory.filePath("hevc-cpu-retry.mp4");
                outputPathField->setProperty("text", retryPath);
                resolutionCombo->setProperty("currentIndex", hdResolutionIndex);
                fpsCombo->setProperty("currentIndex", 0);
                bitrateCombo->setProperty("currentIndex", 8);
                codecCombo->setProperty("currentIndex", 1);
                encoderCombo->setProperty("currentIndex", 1);
                audioChannelsCombo->setProperty("currentIndex", 1);
                audioBitrateCombo->setProperty("currentIndex", 6);
                audioSampleRateCombo->setProperty("currentIndex", 2);
                if (!captures.isEmpty()) {
                    auto* scroll = namedObject(root.get(), "exportSettingsScroll");
                    auto* flickable = scroll ? scroll->property("contentItem").value<QObject*>() : nullptr;
                    require(flickable && flickable->setProperty("contentY", std::max(0.0,
                        flickable->property("contentHeight").toDouble() - flickable->property("height").toDouble())),
                        "Cannot scroll to audio export settings");
                    window->show(); window->requestActivate(); QTest::qWait(500);
                    require(exportDialog->property("opacity").toDouble() > .99, "Audio settings captured before dialog transition completed");
                    require(window->grabWindow().save(captures + "/audio-settings.png"), "Cannot capture audio export settings");
                    flickable->setProperty("contentY", 0); window->hide();
                }
                click(startExportButton, "Cannot start the rejected HEVC/NVIDIA configuration");
                require(waitUntil([&] { return projectVm.exportCanRetryOnCpu() && !projectVm.isExporting(); }, 15000),
                    "Hardware initialization failure did not offer a CPU retry");
                QCoreApplication::processEvents();
                auto* errorLabel = namedObject(root.get(), "exportErrorLabel");
                auto* progressSection = namedObject(root.get(), "exportProgressSection");
                require(errorLabel && errorLabel->property("visible").toBool()
                    && errorLabel->property("text").toString().contains("500 Mbps")
                    && errorLabel->property("text").toString().contains("1280")
                    && !errorLabel->property("truncated").toBool()
                    && errorLabel->property("lineCount").toInt() > 1
                    && errorLabel->property("height").toReal() + .5 >= errorLabel->property("contentHeight").toReal(),
                    "Hardware rejection message is missing or truncated");
                require(progressSection && !progressSection->property("visible").toBool(), "Failed export still shows misleading 0% progress");
                require(startExportButton->property("text").toString() == "Tentar por CPU", "CPU recovery action is missing");
                bitrateCombo->setProperty("currentIndex", 4);
                QCoreApplication::processEvents();
                require(!exportDialog->property("canRetryOnCpu").toBool(), "Edited export options still use the stale failure action");
                bitrateCombo->setProperty("currentIndex", 8);
                QCoreApplication::processEvents();
                require(exportDialog->property("canRetryOnCpu").toBool(), "Restoring failed options lost CPU recovery");
                audioSampleRateCombo->setProperty("currentIndex", 1);
                QCoreApplication::processEvents();
                require(!exportDialog->property("canRetryOnCpu").toBool(), "Changing audio settings retained the stale CPU recovery action");
                audioSampleRateCombo->setProperty("currentIndex", 2);
                QCoreApplication::processEvents();
                require(exportDialog->property("canRetryOnCpu").toBool(), "Restoring audio settings lost CPU recovery");
                if (!captures.isEmpty()) {
                    window->show(); window->requestActivate(); QTest::qWait(150);
                    require(window->grabWindow().save(captures + "/hardware-rejection.png"), "Could not capture encoder failure");
                    window->hide();
                }
                QString retryEncoder;
                const auto recoveryStatus = QObject::connect(&projectVm, &editor::app::ProjectViewModel::exportProgressChanged, &app, [&] {
                    if (projectVm.exportStatus().startsWith("Codificando com:")) retryEncoder = projectVm.exportStatus();
                });
                click(startExportButton, "Cannot retry the rejected export on CPU");
                require(waitUntil([&] { return !projectVm.isExporting() && exportDialog->property("exportCompleted").toBool(); }, 60000),
                    "CPU recovery did not finish successfully");
                QObject::disconnect(recoveryStatus);
                require(retryEncoder.contains("Software x265"), "CPU recovery used the wrong encoder");
                require(encoderCombo->property("currentIndex").toInt() == 4 && bitrateCombo->property("currentIndex").toInt() == 8,
                    "CPU recovery changed the selected bitrate or did not select software");
                const auto recovered = exportProbe.probe(std::filesystem::path(retryPath.toStdWString()));
                require(recovered && recovered.value().primaryVideo()->codecName == "hevc"
                    && recovered.value().primaryVideo()->width == 1280 && recovered.value().primaryVideo()->height == 720,
                    "CPU recovery changed codec or resolution");
                require(recovered.value().hasAudio() && recovered.value().primaryAudio()->sampleRate == 96000
                    && recovered.value().primaryAudio()->channels == 2 && retryEncoder.contains("320 kbps")
                    && audioBitrateCombo->property("currentIndex").toInt() == 6,
                    "CPU recovery changed selected audio settings");
                require(!projectVm.exportCanRetryOnCpu(), "Successful recovery retained the error action");
                require(QMetaObject::invokeMethod(exportDialog, "close"), "Cannot close recovered export dialog");
                std::cout << "[TestMainWindowUi] HEVC/NVIDIA rejection -> explicit CPU retry at 500 Mbps: OK\n";
            }
        }

        projectVm.newProject();
        projectVm.addTextClip(QStringLiteral("discard on close"), 2.0);
        require(QMetaObject::invokeMethod(&projectVm, "performAutosave", Qt::DirectConnection),
                "Could not prepare the close-discard autosave fixture");
        const QString closeDiscardAutosavePath = settingsDirectory.filePath(
            QStringLiteral("editor_unsaved.editorproj.autosave.editorproj"));
        require(QFileInfo::exists(closeDiscardAutosavePath),
                "Close-discard autosave fixture was not created");
        evaluateQml(engine, root.get(), QStringLiteral("requestProjectAction('close')"));
        require(dialog->property("visible").toBool(),
                "Closing a dirty project did not ask whether to save");
        click(discardButton, "Discard-on-close button could not be clicked");
        require(QFileInfo::exists(closeDiscardAutosavePath) == false
                    && root->property("pendingProjectAction").toString().isEmpty(),
                "Discard on close left a recoverable autosave behind");

        std::cout << "[TestMainWindowUi] Main.qml project lifecycle, file dialogs, media import, preview, project round trip and H.264 export ("
                  << usedEncoderStatus.toStdString() << "): OK\n";
        root.reset();
        std::cerr << "[TestMainWindowUi] Root destroyed.\n";
        projectVm.shutdown();
        std::cerr << "[TestMainWindowUi] ViewModel shutdown completed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "[TestMainWindowUi] " << error.what() << '\n';
        return 1;
    }
}

#include "TestMainWindowUi.moc"
