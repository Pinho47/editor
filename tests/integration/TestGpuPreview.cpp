// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QThread>
#include <QStandardPaths>
#include <QSettings>
#include <QFileInfo>
#include <iostream>
#include "GpuPreviewRenderer.h"
#include "TimelineCompositor.h"
#include "VideoPreviewItem.h"
#include "ProjectViewModel.h"
#include "media/DecodeSession.h"
#include "../TestMediaFixture.h"
#ifdef _WIN32
#include <d3d11.h>
#include <wrl/client.h>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}
#endif
using namespace editor;
namespace {
bool waitFor(const std::function<bool()>& ready,int ms=5000) {
    QElapsedTimer timer; timer.start();
    while(!ready() && timer.elapsed()<ms) { QCoreApplication::processEvents(QEventLoop::AllEvents,5); QThread::msleep(1); }
    return ready();
}
core::RationalTime at(double seconds) { return core::RationalTime::fromSeconds(seconds,core::Rational(1,120000)); }
int colorError(QColor a,QColor b) { return std::max({std::abs(a.red()-b.red()),std::abs(a.green()-b.green()),std::abs(a.blue()-b.blue())}); }
}
int main(int argc,char** argv) {
    QTemporaryDir settings; qputenv("EDITOR_TEST_SETTINGS_DIR",settings.path().toUtf8());
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.path());
    QStandardPaths::setTestModeEnabled(true); QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
    QGuiApplication application(argc,argv);
#ifndef _WIN32
    return 77;
#else
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context;
    if(FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_VIDEO_SUPPORT|D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context))) return 77;
    app::GpuPreviewRenderer renderer(device.Get());
    timeline::Project project; auto& sequence=project.activeSequence(); sequence.width=320; sequence.height=180;
    timeline::MediaAsset asset; asset.id="source"; asset.hasVideo=true; asset.width=320; asset.height=180; project.addAsset(asset);
    timeline::ClipInstance clip; clip.id="base"; clip.assetId="source"; clip.duration=at(5);
    sequence.tracks[0].clips.push_back(clip);
    QImage image(320,180,QImage::Format_RGBA8888); image.fill(QColor(120,70,190));
    auto render=[&](double seconds) {
        app::PreviewScene scene; scene.size=QSize(320,180); scene.referenceSize=scene.size; scene.time=at(seconds);
        for(const auto& layer:app::TimelineCompositor::collectVideoLayers(project,scene.time)) {
            app::PreviewLayer entry; entry.clip=*layer.clip; entry.mediaSize=scene.size;
            if(!entry.clip.isText) entry.image=image;
            scene.layers.push_back(entry);
        }
        const auto result=renderer.render(scene); assert(result);
        return renderer.readback();
    };
    auto reference=[&](double seconds) {
        std::vector<std::pair<std::string,QImage>> frames;
        for(const auto& entry:sequence.tracks[0].clips) if(!entry.isText) frames.emplace_back(entry.id,image);
        return app::TimelineCompositor::compositeVideoLayers(project,at(seconds),320,180,frames);
    };
    auto& current=sequence.tracks[0].clips[0];
    for(int effect=0;effect<4;++effect) {
        current.effectPreset=effect; current.colorExposure=.3; current.colorContrast=.1;
        current.colorSaturation=-.25; current.colorTemperature=.2; current.vignette=.3;
        const auto gpu=render(1),cpu=reference(1); assert(!gpu.isNull());
        for(const QPoint sample:{QPoint(160,90),QPoint(30,30),QPoint(285,150)})
            assert(colorError(gpu.pixelColor(sample),cpu.pixelColor(sample))<=3);
    }
    current=clip; current.positionX=30; current.positionY=10; current.scale=.7; current.rotationDegrees=15;
    current.flipHorizontal=true; current.cropLeft=.1; current.cropTop=.1; current.opacity=.6;
    auto gpu=render(1),cpu=reference(1);
    std::cerr<<"transformed gpu="<<gpu.pixelColor(190,100).name().toStdString()<<" cpu="<<cpu.pixelColor(190,100).name().toStdString()<<'\n';
    QDir().mkpath("_audit/gpu-preview"); gpu.save("_audit/gpu-preview/transformed-gpu.png"); cpu.save("_audit/gpu-preview/transformed-cpu.png");
    assert(colorError(gpu.pixelColor(190,100),cpu.pixelColor(190,100))<=3);
    assert(colorError(gpu.pixelColor(0,0),cpu.pixelColor(0,0))<=1);
    current=clip;
    timeline::ClipInstance text; text.id="text"; text.isText=true; text.textContent="GPU TEXT";
    text.textFontSize=48; text.duration=at(5); text.positionX=15; text.positionY=20; text.scale=1.3;
    sequence.tracks[0].clips.push_back(text);
    gpu=render(1); cpu=reference(1);
    int textPixels=0; double meanError=0;
    for(int y=0;y<180;++y) for(int x=0;x<320;++x) {
        const auto expected=cpu.pixelColor(x,y); if(expected.red()>210&&expected.green()>210) ++textPixels;
        meanError+=colorError(gpu.pixelColor(x,y),expected);
    }
    meanError/=320*180;
    assert(textPixels>20 && meanError<3);
    const QString artifact=settings.filePath("gpu-text.png"); assert(gpu.save(artifact));
    QQuickWindow window; window.resize(640,360);
    auto* item=new app::VideoPreviewItem(window.contentItem()); item->setSize(QSizeF(640,360));
    app::ProjectViewModel vm; vm.applyProjectSettings(1280,720,60,8,false);
    vm.setPrioritizePreviewFluency(false);
    int nativeScenes=0,presented=0,softwareScenes=0; bool error=false;
    QObject::connect(&vm,&app::ProjectViewModel::frameUpdated,item,[&](const QImage& frame) {
        item->setFrameAt(frame,vm.previewFramePosition(),vm.previewFrameSerial());
    });
    QObject::connect(item,&app::VideoPreviewItem::framePresented,&vm,[&](double seconds,quint64 serial) {
        vm.acknowledgePreviewFrame(seconds,serial);
    });
    QObject::connect(item,&app::VideoPreviewItem::presentationActiveChanged,&vm,[&] {
        vm.setPreviewPresentationActive(item->presentationActive());
    });
    vm.setPreviewPresentationFeedback(true);
    QObject::connect(&vm,&app::ProjectViewModel::sceneUpdated,item,[&](const app::PreviewScene& scene) {
        for(const auto& layer:scene.layers) {
            if(layer.native.frame) ++nativeScenes;
            else if(!layer.clip.isText && !layer.image.isNull()) ++softwareScenes;
        }
        item->setScene(scene);
    });
    QObject::connect(&vm,&app::ProjectViewModel::statusMessageChanged,&vm,[&] {
        std::cerr << "[Preview status] " << vm.statusMessage().toStdString() << '\n';
    });
    QObject::connect(item,&app::VideoPreviewItem::scenePresented,&vm,[&](double) { ++presented; });
    QObject::connect(item,&app::VideoPreviewItem::renderingError,&vm,[&](const QString& message) { std::cerr<<message.toStdString()<<'\n'; error=true; });
    window.show();
    const QString external=qEnvironmentVariable("EDITOR_GPU_TEST_MEDIA");
    const auto media=external.isEmpty() ? test_support::ensureVideoFixture() : std::filesystem::path(external.toStdU16String());
    assert(!media.empty());
    assert(app::initializePreviewDevice(device.Get()));
    AVBufferRef* decodeDevice=app::sharedPreviewDevice();
    media::DecodeSession retainedDecoder;
    assert(retainedDecoder.open(media,decodeDevice));
    av_buffer_unref(&decodeDevice);
    std::vector<app::NativePreviewFrame> retained;
    for(int i=0;i<96;++i) {
        AVFrame* frame=av_frame_alloc(); core::RationalTime pts;
        const auto decoded=retainedDecoder.readNextNativeFrame(frame,pts);
        if(!decoded) std::cerr << decoded.error() << '\n';
        assert(decoded && decoded.value() && frame->hw_frames_ctx);
        retained.push_back(app::retainNativePreviewFrame(frame)); av_frame_free(&frame);
        if(retained.size()>48) retained.erase(retained.begin());
    }
    retained.clear(); retainedDecoder.close();
    vm.setPreviewVolume(0);
    vm.importMedia(QString::fromStdU16String(media.u16string())); assert(!vm.assets().isEmpty());
    vm.addClip(vm.assets().first().toMap()["id"].toString(),0,0);
    assert(waitFor([&] { return item->nativeReady(); }));
    vm.setGpuPreviewEnabled(true); vm.seek(.5);
    assert(waitFor([&] { return presented>0 || error; })); assert(!error && nativeScenes>0);
    assert(window.grabWindow().save("_audit/gpu-preview/native-window.png"));
    vm.play(); assert(waitFor([&] { return !vm.playbackBuffering() || error; }));
    softwareScenes=0;
    QElapsedTimer playing; playing.start(); waitFor([&] { return playing.elapsed()>2500 || error; }); vm.pause();
    assert(softwareScenes==0);
    assert(!error && presented>10 && vm.previewStatistics()["dropped"].toULongLong()==0);
    assert(vm.previewStatistics()["actuallyPresented"].toULongLong()>10);
    for(double position : {0.,5.,1.,9.}) {
        const int before=presented;
        vm.seek(position);
        assert(waitFor([&] { return presented>before || error; }));
        vm.play();
        assert(waitFor([&] { return presented>before+15 || error; }));
        vm.pause();
        assert(!error && softwareScenes==0);
    }
    vm.setGpuPreviewEnabled(false); vm.seek(1);
    vm.shutdown(); window.close();
    std::cout<<"[TestGpuPreview] native frames, Qt texture presentation, transforms/effects/text; mean pixel error="<<meanError<<", native scenes="<<nativeScenes<<'\n';
    return 0;
#endif
}
