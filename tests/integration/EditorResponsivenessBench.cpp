// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QGuiApplication>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QThread>
#include <QTemporaryDir>
#include <QSettings>
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include "ProjectViewModel.h"
#include "VideoPreviewItem.h"
#include "../TestMediaFixture.h"
namespace {
bool waitFor(const std::function<bool()>& ready,int ms=15000) {
    QElapsedTimer timer; timer.start();
    while(!ready() && timer.elapsed()<ms) { QCoreApplication::processEvents(QEventLoop::AllEvents,3); QThread::msleep(1); }
    return ready();
}
double percentile(std::vector<double> values,double q) {
    if(values.empty()) return 0; std::sort(values.begin(),values.end());
    return values[std::min(values.size()-1,static_cast<size_t>(std::ceil(q*values.size())-1))];
}
QJsonObject statistics(const std::vector<double>& values) {
    QJsonArray samples; for(double value:values) samples.append(value);
    return {{"p50Ms",percentile(values,.5)},{"p95Ms",percentile(values,.95)},{"samplesMs",samples}};
}
}
int main(int argc,char** argv) {
    QTemporaryDir settings;
    qputenv("EDITOR_TEST_SETTINGS_DIR",settings.path().toUtf8());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.path());
    QStandardPaths::setTestModeEnabled(true);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
    QGuiApplication app(argc,argv);
    const QString output=argc>1 ? QString::fromLocal8Bit(argv[1]) : "responsiveness.json";
    const auto media=argc>2 && QString::fromLocal8Bit(argv[2])!="--gpu"
        ? std::filesystem::path(QString::fromLocal8Bit(argv[2]).toStdU16String()) : test_support::ensureVideoFixture();
    if(media.empty()) return 1;
    editor::app::ProjectViewModel vm;
    vm.applyProjectSettings(1920,1080,60,8,false);
    QQuickWindow window; window.resize(640,360);
    auto* item=new editor::app::VideoPreviewItem(window.contentItem()); item->setSize(QSizeF(640,360));
    int frames=0,presented=0;
    QObject::connect(&vm,&editor::app::ProjectViewModel::frameUpdated,item,[&](const QImage& image) {
        ++frames;
#ifdef EDITOR_BENCH_GPU
        item->setFrameAt(image,vm.previewFramePosition(),vm.previewFrameSerial());
#else
        item->setFrame(image);
#endif
    });
#ifdef EDITOR_BENCH_GPU
    QObject::connect(item,&editor::app::VideoPreviewItem::framePresented,&vm,[&](double,quint64 serial) {
        ++presented; vm.acknowledgePreviewFrame(vm.previewFramePosition(),serial);
    });
    vm.setPreviewPresentationFeedback(true);
#else
    QObject::connect(item,&editor::app::VideoPreviewItem::framePresented,&vm,[&](double,quint64) { ++presented; });
#endif
    window.show();
    vm.importMedia(QString::fromStdU16String(media.u16string()));
    if(vm.assets().isEmpty()) return 1;
    vm.addClip(vm.assets().first().toMap()["id"].toString(),0,0);
    if(!waitFor([&] { return frames>0; })) return 1;
    bool gpu=false;
#ifdef EDITOR_BENCH_GPU
    if(app.arguments().contains("--gpu")) {
        if(!waitFor([&] { return item->nativeReady(); },3000)) return 77;
        QObject::connect(&vm,&editor::app::ProjectViewModel::sceneUpdated,item,[&](const editor::app::PreviewScene& scene) { ++frames; item->setScene(scene); });
        QObject::connect(item,&editor::app::VideoPreviewItem::renderingError,&vm,[&](const QString& error) { std::cerr<<error.toStdString()<<'\n'; });
        vm.setGpuPreviewEnabled(true); gpu=true;
    }
#endif
    std::vector<double> startup,resume,seek;
    for(int i=0;i<8;++i) {
        vm.seek(.25); vm.clearRamCache();
        const int beforeStart=presented;
        QElapsedTimer timer; timer.start(); vm.play();
        if(!waitFor([&] { return !vm.playbackBuffering() && presented>beforeStart; })) return 2;
        startup.push_back(timer.nsecsElapsed()/1e6);
        QElapsedTimer playback; playback.start();
        if(!waitFor([&] { return playback.elapsed()>=120; })) return 2;
        vm.pause(); const int beforeResume=presented; timer.restart(); vm.play();
        if(!waitFor([&] { return !vm.playbackBuffering() && presented>beforeResume; })) return 2;
        resume.push_back(timer.nsecsElapsed()/1e6); vm.pause();
    }
    for(int i=0;i<12;++i) {
        const int previous=presented; QElapsedTimer timer; timer.start(); vm.seek(.5+i*.2);
        if(!waitFor([&] { return presented>previous; })) return 3;
        seek.push_back(timer.nsecsElapsed()/1e6);
    }
    QJsonObject report{{"gpu",gpu},{"project","1920x1080/60"},{"source",QString::fromStdU16String(media.u16string())},
        {"coldPlay",statistics(startup)},{"resume",statistics(resume)},{"seekFirstUpdate",statistics(seek)},
        {"framesReceived",frames},{"framesPresented",presented}};
#ifdef EDITOR_BENCH_GPU
    report["pipeline"]=QJsonObject::fromVariantMap(vm.previewStatistics());
#endif
    vm.shutdown(); window.close();
    QSaveFile file(output); if(!file.open(QIODevice::WriteOnly)) return 4;
    file.write(QJsonDocument(report).toJson()); if(!file.commit()) return 4;
    std::cout<<QJsonDocument(report).toJson(QJsonDocument::Compact).toStdString()<<'\n';
    return 0;
}
