// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QSettings>
#include <QStandardPaths>
#include <QElapsedTimer>
#include <QThread>
#include <iostream>
#include "ProjectViewModel.h"
#include "PreparedPreview.h"
#include "DerivedMediaCache.h"
namespace {
bool waitFor(const std::function<bool()>& ready,int milliseconds=20000) {
    QElapsedTimer timer; timer.start();
    while(!ready() && timer.elapsed()<milliseconds) { QCoreApplication::processEvents(QEventLoop::AllEvents,5); QThread::msleep(1); }
    return ready();
}
}
int main(int argc,char** argv) {
    QTemporaryDir settings; qputenv("EDITOR_TEST_SETTINGS_DIR",settings.path().toUtf8());
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.path());
    QStandardPaths::setTestModeEnabled(true); QGuiApplication app(argc,argv);
    editor::app::ProjectViewModel vm; vm.applyProjectSettings(320,180,30,8,false);
    vm.addTextClip("PREPARED TEXT",3); const auto id=vm.selectedClipId();
    int frames=0; QImage last;
    QObject::connect(&vm,&editor::app::ProjectViewModel::frameUpdated,&vm,[&](const QImage& image) { ++frames; last=image; });
    vm.preparePreviewRange(0,1,false);
    assert(waitFor([&] { return !vm.previewPreparationRunning(); }));
    assert(vm.preparedPreviewRanges().size()==1);
    assert(!vm.preparedPreviewRanges().first().toMap()["disk"].toBool());
    const int before=frames; vm.seek(.5); assert(frames>before && !last.isNull());
    vm.play(); assert(waitFor([&] { return !vm.playbackBuffering(); }));
    QElapsedTimer running; running.start(); waitFor([&] { return running.elapsed()>100; }); vm.pause();
    assert(vm.previewStatistics()["preparedHits"].toULongLong()>0);
    vm.updateClipText(id,"CHANGED TEXT"); assert(vm.preparedPreviewRanges().isEmpty());
    if(editor::app::DerivedMediaCache::canGenerate()) {
        vm.prepareSelectedPreview(true);
        assert(waitFor([&] { return !vm.previewPreparationRunning(); }));
        assert(vm.preparedPreviewRanges().size()==1 && vm.preparedPreviewRanges().first().toMap()["disk"].toBool());
        vm.seek(1); vm.play(); assert(waitFor([&] { return !vm.playbackBuffering(); })); vm.pause();
        vm.updateClipTextFontSize(id,72); assert(vm.preparedPreviewRanges().isEmpty());
        vm.preparePreviewRange(0,3,true); vm.cancelPreviewPreparation();
        assert(waitFor([&] { return !vm.previewPreparationRunning(); }));
    }
    assert(!vm.performanceStatistics().isEmpty());
    vm.cancelPreviewPreparation(); vm.clearDerivedCache(); vm.shutdown();
    std::cout<<"[TestPreparedPreview] RAM/disk composition, cached playback, invalidation and cancellation OK\n";
    return 0;
}
