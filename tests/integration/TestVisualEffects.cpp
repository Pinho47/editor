// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "TimelineCompositor.h"
#include <QColor>
#include <chrono>
#include <QDir>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace editor;
static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
static core::RationalTime at(double seconds) {
    return core::RationalTime::fromSeconds(seconds, core::Rational(1, 1000));
}
int main() {
    try {
        using app::TimelineCompositor;
        require(TimelineCompositor::previewSize(1280, 720) == QSize(1280, 720), "720p preview must not upscale");
        require(TimelineCompositor::previewSize(3840, 2160) == QSize(1920, 1080), "4K preview cap");
        require(TimelineCompositor::previewSize(3840, 2160, 1, QSize(3840, 2160)) == QSize(3840, 2160),
                "GPU full-quality preview keeps 4K");
        require(TimelineCompositor::previewSize(3840, 2160, 2, QSize(3840, 2160)) == QSize(1920, 1080),
                "GPU half preview of 4K");
        require(TimelineCompositor::previewSize(1080, 1920) == QSize(608, 1080), "Portrait preview aspect ratio");
        require(TimelineCompositor::previewSize(1280, 720, 2) == QSize(640, 360), "Half preview size");
        require(TimelineCompositor::previewSize(1280, 720, 4) == QSize(320, 180), "Quarter preview size");
        require(TimelineCompositor::previewSize(320, 240, 4) == QSize(80, 60), "Small preview must preserve aspect ratio");
        timeline::Project project;
        timeline::MediaAsset asset;
        asset.id = "source"; asset.hasVideo = true;
        project.addAsset(asset);
        timeline::ClipInstance base;
        base.id = "base"; base.assetId = asset.id;
        base.timelineStart = at(0); base.duration = at(10);
        auto& clips = project.activeSequence().tracks[0].clips;
        clips.push_back(base);
        auto incoming = base;
        incoming.id = "incoming"; incoming.timelineStart = at(2);
        incoming.transitionFromClipId = "base"; incoming.transitionInSeconds = 2;
        clips.push_back(incoming);
        QImage red(100, 100, QImage::Format_RGBA8888), blue(red.size(), red.format());
        red.fill(Qt::red); blue.fill(Qt::blue);
        const std::vector<std::pair<std::string, QImage>> frames = {{"base",red},{"incoming",blue}};
        auto render = [&](double t) { return app::TimelineCompositor::compositeVideoLayers(project, at(t), 100, 100, frames); };
        require(render(2).pixelColor(50,50) == QColor(Qt::red), "Transition must start at previous frame");
        auto midpoint = render(3);
        auto c = midpoint.pixelColor(50,50);
        require(c.red() >= 126 && c.red() <= 129 && c.blue() >= 126 && c.blue() <= 129, "Dissolve midpoint must mix both layers");
        require(render(4).pixelColor(50,50) == QColor(Qt::blue), "Transition must finish at incoming frame");
        require(render(3) == midpoint, "Seeking must reproduce the same transition frame");
        clips.resize(1);
        clips[0].zoomStart = 1; clips[0].zoomEnd = 2; clips[0].zoomEasing = 0;
        require(std::abs(clips[0].scaleAt(at(2.5)) - 1.25) < 1e-9, "Linear zoom progress");
        clips[0].zoomEasing = 1;
        require(std::abs(clips[0].scaleAt(at(2.5)) - 1.15625) < 1e-9, "Smooth zoom progress");
        require(clips[0].scaleAt(at(0)) == 1 && clips[0].scaleAt(at(10)) == 2, "Zoom endpoints");
        QImage pattern(100,100,QImage::Format_RGBA8888); pattern.fill(Qt::red);
        for (int y=40;y<60;++y) for(int x=40;x<60;++x) pattern.setPixelColor(x,y,Qt::blue);
        auto zoomFrame = [&](double t) { return app::TimelineCompositor::compositeVideoLayers(project, at(t),100,100,{{"base",pattern}}); };
        require(zoomFrame(0).pixelColor(35,50) == QColor(Qt::red), "Zoom initial pixel");
        require(zoomFrame(9.9).pixelColor(35,50) == QColor(Qt::blue), "Zoom must actually transform rendered pixels");
        clips[0].zoomEnd = 1;
        clips[0].effectPreset = 1;
        auto mono = render(5).pixelColor(50,50);
        require(mono.red() == mono.green() && mono.green() == mono.blue(), "Monochrome channels");
        clips[0].effectPreset = 2;
        auto sepia = render(5).pixelColor(50,50);
        require(sepia.red() > sepia.green() && sepia.green() > sepia.blue(), "Sepia tint");
        clips[0].effectPreset = 3;
        require(render(5).pixelColor(50,50) == QColor(Qt::cyan), "Negative colors");
        clips[0].effectPreset = 0; clips[0].vignette = 1;
        auto vignette = render(5);
        require(vignette.pixelColor(0,0).red() < 10 && vignette.pixelColor(50,50).red() == 255, "Vignette center and corners");
        clips[0].zoomStart = 1.2; clips[0].zoomEnd = 1.8;
        clips[0].effectPreset = 2; clips[0].vignette = .7;
        auto saved = timeline::Project::fromJson(project.toJson());
        require(saved.isOk(), "Effects project round trip");
        const auto& restored = saved.value().activeSequence().tracks[0].clips[0];
        require(restored.zoomStart == 1.2 && restored.zoomEnd == 1.8 && restored.zoomEasing == 1
            && restored.effectPreset == 2 && restored.vignette == .7, "All visual properties must persist");
        project.activeSequence().width = 100;
        project.activeSequence().height = 100;
        clips[0].zoomStart = clips[0].zoomEnd = 1;
        clips[0].effectPreset = 0; clips[0].vignette = 0;
        clips[0].positionX = 20;
        const QImage fullPosition = app::TimelineCompositor::compositeVideoLayers(project, at(5), 100, 100, {{"base",red}});
        const QImage halfPosition = app::TimelineCompositor::compositeVideoLayers(project, at(5), 50, 50, {{"base",red}});
        require(fullPosition.pixelColor(15,50) == QColor(Qt::black) && fullPosition.pixelColor(25,50) == QColor(Qt::red), "Full-size position offset");
        require(halfPosition.pixelColor(7,25) == QColor(Qt::black) && halfPosition.pixelColor(12,25) == QColor(Qt::red), "Position must scale with preview/export resolution");
        project.activeSequence().width = 1920; project.activeSequence().height = 1080;
        clips[0].positionX = 0; clips[0].effectPreset = 2; clips[0].vignette = .65;
        clips[0].colorExposure = .4; clips[0].colorContrast = .2;
        clips[0].colorSaturation = -.25; clips[0].colorTemperature = .1;
        QImage bench(1920,1080,QImage::Format_RGBA8888);
        for (int y=0;y<bench.height();++y) {
            auto* pixels=bench.scanLine(y);
            for (int x=0;x<bench.width();++x) {
                pixels[x*4]=static_cast<uchar>(x%256);
                pixels[x*4+1]=static_cast<uchar>(y%256);
                pixels[x*4+2]=static_cast<uchar>((x+y)%256); pixels[x*4+3]=255;
            }
        }
        const auto begin=std::chrono::steady_clock::now();
        QImage adjusted;
        for (int iteration=0;iteration<8;++iteration)
            adjusted=app::TimelineCompositor::compositeVideoLayers(project,at(5),1920,1080,{{"base",bench}});
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count()/8;
        std::cout << "[EffectBench] 1080p color/sepia/vignette: " << ms << " ms/frame\n";
        const QString artifact=qEnvironmentVariable("EDITOR_EFFECT_BENCH_IMAGE");
        if (!artifact.isEmpty()) require(adjusted.save(artifact),"Could not save effect benchmark artifact");
        std::cout << "[TestVisualEffects] PASS transitions, animated zoom, effects, seeking and persistence\n";
        return 0;
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
