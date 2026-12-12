// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QGuiApplication>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QFileInfo>
#include <QDir>
#include <QTest>
#include <QThread>
#include <QTimer>
#include <QPointer>
#include <QSignalSpy>
#ifdef EDITOR_TEST_QPA_ACTIVATION
#include <qpa/qwindowsysteminterface.h>
#endif
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include "ProjectViewModel.h"
#include "DiagnosticViewModel.h"
#include "VideoPreviewItem.h"
#include "TestMediaFixture.h"

static void require(bool ok, const QString& message) {
    if (!ok) {
#ifdef Q_OS_WIN
        DWORD foregroundProcess = 0;
        const HWND foreground = GetForegroundWindow();
        GetWindowThreadProcessId(foreground, &foregroundProcess);
        std::cerr << "[Pointer] assertion foreground pid=" << foregroundProcess << " test pid=" << GetCurrentProcessId()
                  << " foreground=" << foreground << " active=" << GetActiveWindow() << std::endl;
#endif
        throw std::runtime_error(message.toStdString());
    }
}
static QQuickItem* item(QQuickItem* parent, const QString& name) {
    if (!parent) return nullptr;
    if (parent->objectName() == name && parent->isVisible()) return parent;
    for (auto* child : parent->childItems()) if (auto* match = item(child, name)) return match;
    return nullptr;
}
static void settle(int ms = 35) { QTest::qWait(ms); }
static void activate(QQuickWindow* window) {
    window->raise();
    window->requestActivate();
#ifdef Q_OS_WIN
    const HWND target = reinterpret_cast<HWND>(window->winId());
    if (GetForegroundWindow() != target) {
        const DWORD currentThread = GetCurrentThreadId();
        const DWORD foregroundThread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
        const bool attached = foregroundThread && foregroundThread != currentThread
            && AttachThreadInput(currentThread, foregroundThread, TRUE);
        BringWindowToTop(target);
        SetForegroundWindow(target);
        SetFocus(target);
        if (attached) AttachThreadInput(currentThread, foregroundThread, FALSE);
        window->requestActivate();
    }
#endif
    bool active = QTest::qWaitForWindowActive(window, 2000);
#ifdef Q_OS_WIN
#ifdef EDITOR_TEST_QPA_ACTIVATION
    if (!active) {
        std::cerr << "[Pointer] system focus unavailable; using Qt window activation" << std::endl;
        QWindowSystemInterface::handleFocusWindowChanged(window, Qt::ActiveWindowFocusReason);
        QWindowSystemInterface::flushWindowSystemEvents();
        active = QTest::qWaitForWindowActive(window, 2000) || window->isActive();
    }
#endif
    if (!active) {
        DWORD foregroundProcess = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
        std::cerr << "[Pointer] foreground pid=" << foregroundProcess << " test pid=" << GetCurrentProcessId()
                  << " target enabled=" << IsWindowEnabled(target) << " visible=" << IsWindowVisible(target)
                  << " foregroundIsTarget=" << (GetForegroundWindow() == target) << std::endl;
    }
#endif
    require(active, "Pointer test could not obtain native window focus");
}
static QQuickItem* readyItem(QQuickWindow* window, const QString& name) {
    activate(window);
    window->update(); window->grabWindow(); settle(20);
    QElapsedTimer timer; timer.start();
    QQuickItem* result = nullptr;
    while (timer.elapsed() < 3000) {
        result = item(window->contentItem(), name);
        if (result && result->width() > 1 && result->height() > 1) return result;
        settle(20); window->update();
    }
    require(false, "Pointer target did not become ready: " + name);
    return nullptr;
}
static void click(QQuickWindow* window, const QString& name) {
    auto* button = readyItem(window, name);
    require(button && button->isVisible() && button->isEnabled(), "Unavailable pointer target: " + name);
    activate(window);
    require(button->width()>1 && button->height()>1,"Pointer target has no hit area: "+name);
    const QPoint point = button->mapToScene(QPointF(button->width()/2, button->height()/2)).toPoint();
    QTest::mouseMove(window, point);
    settle(30);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
    settle(160);
    std::cout << "[Pointer] click " << name.toStdString() << std::endl;
}
static bool focusStolenByAnotherProcess() {
#ifdef Q_OS_WIN
    DWORD foregroundProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
    return foregroundProcess != 0 && foregroundProcess != GetCurrentProcessId();
#else
    return false;
#endif
}
static void menuAction(QQuickWindow* window, const QString& action, const std::function<bool()>& done,
                       const QString& message) {
    for (int attempt = 0; attempt < 4; ++attempt) {
        try {
            click(window, "previewMoreButton");
            click(window, action);
        } catch (const std::exception&) {
            if (!focusStolenByAnotherProcess() || attempt == 3) throw;
        }
        if (done()) return;
        if (!focusStolenByAnotherProcess()) break;
        std::cout << "[Pointer] focus taken by another process during menu; retrying" << std::endl;
        QTest::keyClick(window, Qt::Key_Escape);
        settle(150);
    }
    require(done(), message);
}
static QVariantMap firstClip(editor::app::ProjectViewModel& vm) {
    return vm.tracks().first().toMap().value("clips").toList().first().toMap();
}
static int clipCount(editor::app::ProjectViewModel& vm) {
    int count = 0;
    for (const auto& track : vm.tracks()) count += track.toMap().value("clips").toList().size();
    return count;
}
static bool focusTakenByOtherProcess() {
#ifdef Q_OS_WIN
    DWORD foregroundProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
    return foregroundProcess != 0 && foregroundProcess != GetCurrentProcessId();
#else
    return false;
#endif
}
static bool dragAttempt(QQuickWindow* window, QQuickItem* handle, int deltaX, editor::app::ProjectViewModel* fixedPlayhead) {
    require(handle && handle->isVisible(), "Trim handle is unavailable");
    activate(window);
    const QString handleName = handle->objectName();
    QPointer<QQuickItem> heldHandle(handle);
    auto* area = item(handle, handleName == "trimLeftHandle" ? "trimLeftMouseArea" : "trimRightMouseArea");
    std::unique_ptr<QSignalSpy> canceled;
    if (area) canceled = std::make_unique<QSignalSpy>(area, SIGNAL(canceled()));
    const QPoint from = handle->mapToScene(QPointF(handle->width()/2, handle->height()/2)).toPoint();
    QTest::mouseMove(window, from);
    settle(20);
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
    settle(10);
    std::cout << "[Pointer] drag " << handleName.toStdString() << " from " << from.x() << "," << from.y()
              << " delta=" << deltaX << " grab="
              << (window->mouseGrabberItem() ? window->mouseGrabberItem()->objectName().toStdString() : "<none>") << std::endl;
    const double heldPosition = fixedPlayhead ? fixedPlayhead->currentPositionSeconds() : 0;
    for (int step = 1; step <= 10; ++step) {
        QTest::mouseMove(window, from + QPoint(deltaX * step / 10, 0), 12);
        if (!window->isActive() && focusTakenByOtherProcess()) {
#ifdef EDITOR_TEST_QPA_ACTIVATION
            QWindowSystemInterface::handleFocusWindowChanged(window, Qt::ActiveWindowFocusReason);
            QWindowSystemInterface::flushWindowSystemEvents();
#endif
            std::cout << "[Pointer] focus taken by another process during drag; retrying" << std::endl;
            QTest::mouseMove(window, from, 5);
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from);
            settle(150);
            return false;
        }
        require(window->isActive(), "Native window focus was lost during the synthetic drag");
        if (fixedPlayhead) require(std::abs(fixedPlayhead->currentPositionSeconds()-heldPosition)<1e-9,"Trim moved the playhead during dragging");
    }
    if (fixedPlayhead) {
        settle(160);
        require(window->isActive(), "Native window focus was lost while the synthetic button was held");
        require(std::abs(fixedPlayhead->currentPositionSeconds()-heldPosition)<1e-9,
                QString("Trim moved the playhead while held: %1 -> %2, playing=%3, active=%4, canceled=%5, handle=%6, buttons=%7, grab=%8")
                    .arg(heldPosition).arg(fixedPlayhead->currentPositionSeconds()).arg(fixedPlayhead->isPlaying())
                    .arg(item(window->contentItem(), "timelinePanel")->property("trimActive").toBool())
                    .arg(canceled ? canceled->count() : -1).arg(!heldHandle.isNull())
                    .arg(static_cast<int>(QGuiApplication::mouseButtons()))
                    .arg(window->mouseGrabberItem() ? window->mouseGrabberItem()->objectName() : "<none>"));
    }
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, from + QPoint(deltaX, 0));
    settle(70);
    std::cout << "[Pointer] drag finished active=" << window->isActive()
              << " canceled=" << (canceled ? canceled->count() : -1) << std::endl;
    return true;
}
static void drag(QQuickWindow* window, QQuickItem* handle, int deltaX, editor::app::ProjectViewModel* fixedPlayhead = nullptr) {
    require(handle != nullptr, "Trim handle is unavailable");
    const QString handleName = handle->objectName();
    const bool wasPlaying = fixedPlayhead && fixedPlayhead->isPlaying();
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (attempt > 0) {
            handle = readyItem(window, handleName);
            if (wasPlaying && !fixedPlayhead->isPlaying()) { fixedPlayhead->play(); settle(80); }
        }
        if (dragAttempt(window, handle, deltaX, fixedPlayhead)) return;
    }
    require(false, "Native window focus kept being taken by another process during the synthetic drag");
}

int main(int argc, char** argv) {
    QTemporaryDir settings;
    qputenv("EDITOR_TEST_SETTINGS_DIR", settings.path().toUtf8());
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    QFontDatabase::addApplicationFont(QFileInfo(QString::fromUtf8(EDITOR_MAIN_QML_PATH)).dir().filePath("fonts/Inter.ttf"));
    QFont font("Inter"); font.setPixelSize(11); app.setFont(font);
    try {
        QElapsedTimer startup; startup.start();
        auto abandoned = std::make_unique<editor::app::DiagnosticViewModel>();
        editor::app::DiagnosticViewModel diagnostics;
        std::cout << "[Pointer] async constructors " << startup.elapsed() << " ms\n";
        require(startup.elapsed()<250,"Encoder discovery blocked GUI construction");
        abandoned.reset();
        int heartbeats=0;
        QTimer heartbeat;
        QObject::connect(&heartbeat,&QTimer::timeout,&app,[&] { ++heartbeats; });
        heartbeat.start(5);
        QElapsedTimer discovery; discovery.start();
        while(diagnostics.isRefreshing() && discovery.elapsed()<20000) settle(10);
        require(!diagnostics.isRefreshing() && !diagnostics.encoderCapabilities().isEmpty(),"Async encoder discovery failed");
        settle(20);
        require(heartbeats>0,"GUI heartbeat stalled during discovery");
        heartbeat.stop();
        editor::app::ProjectViewModel vm;
        vm.applyProjectSettings(640, 360, 30, 2, false);
        qmlRegisterType<editor::app::DiagnosticViewModel>("Editor.Diagnostic",1,0,"DiagnosticViewModel");
        qmlRegisterType<editor::app::VideoPreviewItem>("Editor.Preview",1,0,"VideoPreviewItem");
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("projectVm", &vm);
        engine.rootContext()->setContextProperty("smokeMode", true);
        QStringList warnings;
        QObject::connect(&engine,&QQmlEngine::warnings,&app,[&](const QList<QQmlError>& errors) {
            for (const auto& error : errors) warnings << error.toString();
        });
        QQmlComponent component(&engine,QUrl::fromLocalFile(QString::fromUtf8(EDITOR_MAIN_QML_PATH)));
        std::unique_ptr<QObject> root(component.create());
        auto* window=qobject_cast<QQuickWindow*>(root.get());
        require(window, component.errorString());
        window->resize(1280,720); window->show(); window->raise(); window->requestActivate();
        require(QTest::qWaitForWindowExposed(window),"Window was not exposed");
        settle(80);
        const QString customMedia=qEnvironmentVariable("EDITOR_TEST_POINTER_MEDIA");
        const auto media = customMedia.isEmpty() ? test_support::ensureVideoFixture() : std::filesystem::path(customMedia.toStdWString());
        require(!media.empty(), "Missing media fixture");
        vm.importMedia(QString::fromStdWString(media.wstring()));
        click(window, "mediaBinInsertAssetButton");
        require(clipCount(vm)==1,"Insert button failed by pointer");
        settle(200);
        auto* timeline=item(window->contentItem(),"timelinePanel");
        QTest::keyClick(window,Qt::Key_C);
        require(timeline->property("activeTool").toString()=="razor","Razor shortcut failed by pointer");
        QTest::keyClick(window,Qt::Key_V);
        require(timeline->property("activeTool").toString()=="select","Selection shortcut failed by pointer");
        const double zoom=timeline->property("pixelsPerSecond").toDouble();
        click(window,"timelineZoomInButton");
        require(timeline->property("pixelsPerSecond").toDouble()>zoom,"Zoom in failed by pointer");
        click(window,"timelineZoomOutButton");
        require(timeline->property("pixelsPerSecond").toDouble()<zoom*1.15,"Zoom out failed by pointer");
        click(window,"timelineFitButton");
        timeline->setProperty("pixelsPerSecond",40.0); settle();
        vm.seek(5);
        click(window,"previewNextButton");
        require(vm.currentPositionSeconds()>5,"Next frame failed by pointer");
        click(window,"previewPreviousButton");
        require(std::abs(vm.currentPositionSeconds()-5)<0.04,"Previous frame failed by pointer");
        click(window,"previewPlayButton");
        require(vm.isPlaying(),"Play failed by pointer"); settle(120);
        click(window,"previewPlayButton");
        require(!vm.isPlaying(),"Pause failed by pointer");
        for (const QString quality : {QString("half"),QString("quarter"),QString("full")}) {
            click(window,"previewQuality_"+quality);
            require(vm.previewQuality()==quality,"Quality button failed by pointer");
        }
        std::cout << "[Pointer] before trim start=" << firstClip(vm).value("startSeconds").toDouble() << " duration=" << firstClip(vm).value("durationSeconds").toDouble() << std::endl;
        vm.seek(5); settle();
        QString id=firstClip(vm).value("id").toString();
        auto* clip=readyItem(window,"timelineClip_"+id);
        require(clip,"Clip delegate is missing");
        auto* right=item(clip,"trimRightHandle");
        const double originalDuration=firstClip(vm).value("durationSeconds").toDouble();
        int timelineUpdates=0;
        const auto updates=QObject::connect(&vm,&editor::app::ProjectViewModel::timelineChanged,&app,[&] { ++timelineUpdates; });
        drag(window,right,-40,&vm);
        require(timelineUpdates==1,QString("Trim must update the timeline once, got %1").arg(timelineUpdates));
        QObject::disconnect(updates);
        double duration=firstClip(vm).value("durationSeconds").toDouble();
        require(std::abs(duration-(originalDuration-1))<0.03,
                QString("Right trim did not follow pointer delta: expected %1 actual %2").arg(originalDuration-1).arg(duration));
        clip=readyItem(window,"timelineClip_"+id);
        drag(window,item(clip,"trimLeftHandle"),40,&vm);
        require(std::abs(firstClip(vm).value("startSeconds").toDouble()-1)<0.03,
                QString("Left trim did not follow pointer delta: expected 1 actual %1, zoom=%2, active=%3")
                    .arg(firstClip(vm).value("startSeconds").toDouble())
                    .arg(timeline->property("pixelsPerSecond").toDouble()).arg(window->isActive()));
        vm.undo(); vm.undo(); settle();
        require(std::abs(firstClip(vm).value("durationSeconds").toDouble()-originalDuration)<0.03,"Trim undo failed");
        if(!customMedia.isEmpty()) {
            vm.clearRamCache();
            const double heldPosition=vm.currentPositionSeconds();
            clip=readyItem(window,"timelineClip_"+id);
            auto* edge=item(clip,"trimRightHandle");
            require(edge, "Long-GOP trim delegate was not ready after undo/cache clear");
            const QPoint from=edge->mapToScene(QPointF(edge->width()/2,edge->height()/2)).toPoint();
            QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,from);
            QElapsedTimer held; held.start();
            int moves=0;
            while(held.elapsed()<500) {
                QTest::mouseMove(window,from+QPoint(-20-(moves++%12),0)); settle(20);
                require(std::abs(vm.currentPositionSeconds()-heldPosition)<1e-9,"Long-GOP trim moved the playhead");
            }
            QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,from+QPoint(-24,0)); settle(60);
            require(!timeline->property("trimActive").toBool(),"Continuous trim left gesture state active");
            require(std::abs(vm.currentPositionSeconds()-heldPosition)<1e-9,"Long-GOP trim moved the playhead on release");
            std::cout << "[Pointer] long-GOP trim kept playhead at " << heldPosition << " seconds throughout the gesture\n";
            vm.undo(); settle();
        }
        auto* scroll = item(window->contentItem(),"timelineScroll");
        auto* flick = scroll->property("contentItem").value<QQuickItem*>();
        require(flick,"Timeline flickable missing");
        vm.clearSelection();
        flick->setProperty("contentX",80.0); settle();
        const double viewX=flick->property("contentX").toDouble();
        const double selectionTime=vm.currentPositionSeconds();
        clip=readyItem(window,"timelineClip_"+id);
        const QPoint body=clip->mapToScene(QPointF(clip->width()/2,clip->height()/2)).toPoint();
        for(int clickIndex=0;clickIndex<3;++clickIndex) {
            QTest::mouseMove(window,body); settle(30);
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,body); settle(80);
            require(vm.selectedClipId()==id,"Clip body click did not select the clip");
            require(std::abs(flick->property("contentX").toDouble()-viewX)<.5,"Clicking a clip panned the timeline");
            require(std::abs(vm.currentPositionSeconds()-selectionTime)<1e-9,"Clicking a clip moved the playhead");
        }
        flick->setProperty("contentX",0.0); settle();
        timeline->setProperty("pixelsPerSecond",40.0); vm.seek(5); settle();
        clip=readyItem(window,"timelineClip_"+id);
        auto* fade = item(clip,"fadeInHandle");
        const QPoint fadePoint = fade->mapToScene(QPointF(7,7)).toPoint();
        QTest::mouseMove(window,fadePoint); settle(20);
        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,fadePoint);
        QTest::mouseMove(window,fadePoint+QPoint(40,0),20); settle(80);
        require(std::abs(vm.selectedClipFadeIn()-1)<.04,
            QString("Fade backend did not follow held mouse: actual=%1 visual=%2 draft=%3 selected=%4 clip=%5 grab=%6")
                .arg(vm.selectedClipFadeIn()).arg(clip->property("visualFadeInSec").toDouble())
                .arg(timeline->property("fadeSeconds").toDouble()).arg(vm.selectedClipId(),id)
                .arg(window->mouseGrabberItem()?window->mouseGrabberItem()->metaObject()->className():"none"));
        require(item(window->contentItem(),"timelineClip_"+id)==clip,"Live fade recreated its delegate");
        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,fadePoint+QPoint(40,0)); settle(160);
        require(std::abs(firstClip(vm).value("fadeInSeconds").toDouble()-1)<.04,QString("Fade in drag expected 1 s, got %1").arg(firstClip(vm).value("fadeInSeconds").toDouble()));
        clip=readyItem(window,"timelineClip_"+id);
        drag(window,item(clip,"fadeOutHandle"),-40);
        require(std::abs(firstClip(vm).value("fadeOutSeconds").toDouble()-1)<.04,"Fade out drag failed");
        auto context=[&] {
            auto* c=readyItem(window,"timelineClip_"+id);
            const auto p=c->mapToScene(QPointF(c->width()/2,c->height()/2)).toPoint();
            QTest::mouseMove(window,p);
            QTest::mouseClick(window,Qt::RightButton,Qt::NoModifier,p); settle(120);
        };
        auto contextAction=[&](const QString& action, const std::function<bool()>& done, const QString& message) {
            for (int attempt=0; attempt<3 && !done(); ++attempt) {
                context(); click(window,action);
                if (!done()) { QTest::keyClick(window,Qt::Key_Escape); settle(150); }
            }
            require(done(),message);
        };
        contextAction("clipGoStartAction",[&]{ return vm.currentPositionSeconds()<.01; },"Clip context menu did not navigate");
        contextAction("clipRemoveFadesAction",[&]{
            return firstClip(vm).value("fadeInSeconds").toDouble()==0 && firstClip(vm).value("fadeOutSeconds").toDouble()==0;
        },"Remove fades context action failed");
        vm.seek(5); vm.play(); settle(50);
        clip=readyItem(window,"timelineClip_"+id);
        drag(window,item(clip,"trimRightHandle"),-20,&vm);
        require(vm.isPlaying() && !timeline->property("trimActive").toBool(),"Trim did not restore playback");
        vm.pause(); vm.undo(); settle();
        click(window,"trackMute_0");
        require(vm.tracks().first().toMap().value("muted").toBool(),"Track mute failed");
        click(window,"trackMute_0"); click(window,"trackLock_0");
        const double lockedDuration=firstClip(vm).value("durationSeconds").toDouble();
        clip=readyItem(window,"timelineClip_"+id);
        drag(window,item(clip,"trimRightHandle"),-20,&vm);
        require(firstClip(vm).value("durationSeconds").toDouble()==lockedDuration,"Locked track allowed trimming");
        click(window,"trackLock_0");
        vm.selectClip(id); settle();
        click(window,"previewMoreButton");
        settle(150);
        click(window,"previewFirstAction");
        require(vm.currentPositionSeconds()<0.01,"Go-to-start menu failed by pointer");
        menuAction(window,"previewLastAction",[&]{ return std::abs(vm.currentPositionSeconds()-vm.totalDurationSeconds())<0.05; },
                   "Go-to-end menu failed by pointer");
        for (const QSize size : {QSize(860,560),QSize(1920,1080)}) {
            vm.setThemeMode(size.width()<1000 ? "dark" : "light");
            vm.selectClip(id);
            window->resize(size); settle(140);
            vm.pause(); vm.seek(3);
            click(window,"previewNextButton");
            require(vm.currentPositionSeconds()>3,"Next frame failed after resize");
            click(window,"previewPreviousButton");
            require(std::abs(vm.currentPositionSeconds()-3)<.04,"Previous frame failed after resize");
            const bool muted=vm.isMuted();
            auto* mute=item(window->contentItem(),"previewMuteButton");
            if(mute && mute->isVisible()) click(window,"previewMuteButton");
            else menuAction(window,"previewMuteAction",[&]{ return vm.isMuted()!=muted; },"Mute control failed by pointer");
            require(vm.isMuted()!=muted,"Mute control failed by pointer");
            menuAction(window,"previewMuteAction",[&]{ return vm.isMuted()==muted; },"Menu unmute failed by pointer");
            menuAction(window,"previewVolumeAction",[&]{
                auto* candidate=item(window->contentItem(),"previewVolumeSlider");
                return candidate && candidate->isVisible();
            },"Volume popup did not open");
            auto* volume=item(window->contentItem(),"previewVolumeSlider");
            require(volume && volume->isVisible(),"Volume popup did not open");
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,
                volume->mapToScene(QPointF(volume->width()*.3,volume->height()/2)).toPoint());
            settle();
            require(vm.previewVolume()>.15 && vm.previewVolume()<.45,"Volume slider failed by pointer");
            QTest::keyClick(window,Qt::Key_Escape); settle(160);
            auto* scrub=item(window->contentItem(),size.width()<1000?"previewScrubCompact":"previewScrubWide");
            require(scrub && scrub->isVisible(),"Seek slider missing after resize");
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,
                scrub->mapToScene(QPointF(scrub->width()*.5,scrub->height()/2)).toPoint());
            settle();
            require(std::abs(vm.currentPositionSeconds()-vm.totalDurationSeconds()*.5)<.5,"Seek slider failed by pointer");
            if(size.width()<1000) {
                timeline->setProperty("pixelsPerSecond",40.0);
                click(window,"timelineActionsButton"); click(window,"timelineZoomInAction");
                require(timeline->property("pixelsPerSecond").toDouble()>40,"Compact zoom action failed");
                click(window,"timelineActionsButton"); click(window,"timelineZoomOutAction");
                click(window,"timelineActionsButton"); click(window,"timelineFitAction");
            } else {
                click(window,"previewFirstButton"); require(vm.currentPositionSeconds()<.01,"First button failed");
                click(window,"previewLastButton");
                require(std::abs(vm.currentPositionSeconds()-vm.totalDurationSeconds())<.05,"Last button failed");
            }
            const QString captures=qEnvironmentVariable("EDITOR_INTERACTION_CAPTURE_DIR");
            if(!captures.isEmpty()) {
                QDir().mkpath(captures); click(window,"previewMoreButton"); settle(100);
                require(window->grabWindow().save(captures+QString("/controls-%1.png").arg(size.width())),"Screenshot failed");
                QTest::keyClick(window,Qt::Key_Escape); settle(160);
            }
            const int count=clipCount(vm);
            click(window,"timelineActionsButton"); click(window,"timelineDuplicateAction");
            require(clipCount(vm)==count+1,"Duplicate menu failed by pointer"); vm.undo(); settle();
            const int tracks=vm.tracks().size();
            click(window,"timelineActionsButton"); click(window,"timelineAddVideoTrackAction");
            require(vm.tracks().size()==tracks+1,"Add video track failed by pointer"); vm.undo(); settle();
            click(window,"timelineActionsButton"); click(window,"timelineAddAudioTrackAction");
            require(vm.tracks().size()==tracks+1,"Add audio track failed by pointer"); vm.undo(); settle();
            click(window,"timelineActionsButton"); click(window,"timelineAddTitleAction");
            require(clipCount(vm)==count+1,"Add title failed by pointer"); vm.undo(); settle();
            vm.selectClip(id);
        }
        window->resize(1280,720); settle(100);
        vm.seek(5); QTest::keyClick(window,Qt::Key_S);
        require(clipCount(vm)==2,"Split shortcut failed by pointer");
        QTest::keyClick(window,Qt::Key_Delete);
        require(clipCount(vm)==1,"Delete shortcut failed by pointer");
        require(warnings.isEmpty(),"QML warnings: "+warnings.join("\n"));
        root->setProperty("allowCloseWithoutSaving",true); window->close(); root.reset(); vm.shutdown();
        std::cout << "[Pointer] PASS actual mouse transport, toolbar and trim gestures\n";
        return 0;
    } catch(const std::exception& error) {
        std::cerr << "[Pointer] FAIL " << error.what() << std::endl;
#ifdef Q_OS_WIN
        DWORD foregroundProcess = 0;
        const HWND foreground = GetForegroundWindow();
        GetWindowThreadProcessId(foreground, &foregroundProcess);
        std::cerr << "[Pointer] failure foreground pid=" << foregroundProcess << " test pid=" << GetCurrentProcessId()
                  << " foreground=" << foreground << " active=" << GetActiveWindow() << std::endl;
#endif
        return 1;
    }
}


