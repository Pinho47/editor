// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QCoreApplication>
#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QTimer>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#endif

#include "ProjectViewModel.h"
#include "VideoPreviewItem.h"
#include "TestMediaFixture.h"

namespace {

using Clock = std::chrono::steady_clock;

constexpr int projectWidth = 1280;
constexpr int projectHeight = 720;
constexpr int windowWidth = 640;
constexpr int windowHeight = 360;
constexpr int warmupMs = 250;
constexpr int measuredMsPerQuality = 1500;

constexpr std::array<const char*, 3> qualities = {"full", "half", "quarter"};
constexpr std::array<const char*, 3> qualityLabels = {"full", "1/2", "1/4"};
constexpr std::array<QSize, 3> expectedSizes = {
    QSize(projectWidth, projectHeight),
    QSize(projectWidth / 2, projectHeight / 2),
    QSize(projectWidth / 4, projectHeight / 4)
};

const char* graphicsApiName(QSGRendererInterface::GraphicsApi api) {
    switch (api) {
    case QSGRendererInterface::Software: return "Software";
    case QSGRendererInterface::OpenGL: return "OpenGL";
    case QSGRendererInterface::Direct3D11: return "Direct3D11";
    case QSGRendererInterface::Vulkan: return "Vulkan";
    case QSGRendererInterface::Metal: return "Metal";
    case QSGRendererInterface::Null: return "Null";
    default: return "Unknown";
    }
}

bool closeColor(const QColor& actual, const QColor& expected) {
    constexpr int tolerance = 8;
    return std::abs(actual.red() - expected.red()) <= tolerance
        && std::abs(actual.green() - expected.green()) <= tolerance
        && std::abs(actual.blue() - expected.blue()) <= tolerance;
}

struct PhaseStats {
    double fps{0.0};
    double p95Ms{0.0};
    double maxMs{0.0};
    size_t swaps{0};
};

struct FrameSwapState {
    Clock::time_point benchStart;
    std::atomic_int activePhase{-1};
    std::mutex samplesMutex;
    std::array<std::vector<qint64>, 3> phaseSwapTimes;
    std::atomic_bool finalFrameRequested{false};
    std::atomic_bool finalFrameSwapped{false};
    std::atomic<qint64> finalRequestNs{0};
};

PhaseStats measure(const std::vector<qint64>& times) {
    PhaseStats result;
    result.swaps = times.size();
    if (times.size() < 2) return result;

    std::vector<double> intervals;
    intervals.reserve(times.size() - 1);
    for (size_t index = 1; index < times.size(); ++index) {
        intervals.push_back(static_cast<double>(times[index] - times[index - 1]) / 1'000'000.0);
    }
    result.fps = static_cast<double>(times.size() - 1) * 1'000'000'000.0
               / static_cast<double>(times.back() - times.front());
    std::sort(intervals.begin(), intervals.end());
    result.p95Ms = intervals[static_cast<size_t>(std::floor((intervals.size() - 1) * 0.95))];
    result.maxMs = intervals.back();
    return result;
}

}

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("Preview playback presentation check");
    app.setQuitOnLastWindowClosed(false);

#ifdef Q_OS_WIN
    timeBeginPeriod(1);
#endif

    const auto mediaPath = test_support::ensureVideoFixture();
    if (mediaPath.empty()) {
        std::cerr << "[PreviewPlayback] Could not create the H.264 media fixture\n";
        return 2;
    }

    editor::app::VideoFrameProvider frameProvider;
    editor::app::ProjectViewModel projectVm(&frameProvider);
    projectVm.applyProjectSettings(projectWidth, projectHeight, 60, 20, false);
    projectVm.setPreviewQuality(QStringLiteral("full"));

    QQuickWindow window;
    window.setTitle(QStringLiteral("Decoded preview presentation check"));
    window.setFlags(Qt::Tool | Qt::WindowDoesNotAcceptFocus);
    window.setWidth(windowWidth);
    window.setHeight(windowHeight);
    window.setColor(QColor(12, 12, 12));

    auto* preview = new editor::app::VideoPreviewItem();
    preview->setParentItem(window.contentItem());
    preview->setWidth(windowWidth);
    preview->setHeight(windowHeight);

    std::atomic_bool acceptFrames{true};
    int decodedFrames = 0;
    QImage latestFrame;
    QObject::connect(&projectVm, &editor::app::ProjectViewModel::frameUpdated,
                     &window, [&](const QImage& frame) {
        if (!acceptFrames.load(std::memory_order_acquire)) return;
        latestFrame = frame;
        ++decodedFrames;
        preview->setFrame(frame);
    });

    projectVm.importMedia(QString::fromStdString(mediaPath.string()));
    if (projectVm.assets().isEmpty()) {
        std::cerr << "[PreviewPlayback] Failed to import the H.264 media fixture\n";
        projectVm.shutdown();
#ifdef Q_OS_WIN
        timeEndPeriod(1);
#endif
        return 2;
    }
    const QString assetId = projectVm.assets().first().toMap().value("id").toString();
    projectVm.addClip(assetId, 0, 0.0);
    projectVm.addVideoTrack();
    const int overlayTrackIndex = 0;
    projectVm.addClip(assetId, overlayTrackIndex, 0.0);

    const auto swapState = std::make_shared<FrameSwapState>();
    swapState->benchStart = Clock::now();
    QObject::connect(&window, &QQuickWindow::frameSwapped, &window, [swapState] {
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
            Clock::now() - swapState->benchStart).count();
        const int phase = swapState->activePhase.load(std::memory_order_acquire);
        if (phase >= 0 && phase < static_cast<int>(swapState->phaseSwapTimes.size())) {
            std::lock_guard<std::mutex> lock(swapState->samplesMutex);
            swapState->phaseSwapTimes[static_cast<size_t>(phase)].push_back(elapsed);
        }
        if (swapState->finalFrameRequested.load(std::memory_order_acquire)
            && elapsed >= swapState->finalRequestNs.load(std::memory_order_acquire)) {
            swapState->finalFrameSwapped.store(true, std::memory_order_release);
        }
    }, Qt::DirectConnection);

    std::array<int, 3> phaseFrameCounts{};
    std::array<QSize, 3> phaseFrameSizes{};
    QImage captured;
    bool screenshotSaved = false;
    bool captureFinished = false;
    const QString outputPath = argc >= 2
        ? QString::fromLocal8Bit(argv[1])
        : QStringLiteral("preview-playback-scenegraph.png");
    QEventLoop runLoop;

    std::function<void(int)> runQualityPhase;
    runQualityPhase = [&](int phase) {
        if (phase >= static_cast<int>(qualities.size())) {
            swapState->activePhase.store(-1, std::memory_order_release);
            acceptFrames.store(false, std::memory_order_release);
            projectVm.pause();
            if (!latestFrame.isNull()) preview->setFrame(latestFrame);
            swapState->finalRequestNs.store(std::chrono::duration_cast<std::chrono::nanoseconds>(
                Clock::now() - swapState->benchStart).count(), std::memory_order_release);
            swapState->finalFrameRequested.store(true, std::memory_order_release);
            window.update();
            QTimer::singleShot(250, &app, [&] {
                captured = window.grabWindow();
                screenshotSaved = !captured.isNull() && captured.save(outputPath);
                captureFinished = true;
                runLoop.quit();
            });
            return;
        }

        swapState->activePhase.store(-1, std::memory_order_release);
        projectVm.setPreviewQuality(QString::fromLatin1(qualities[static_cast<size_t>(phase)]));
        QTimer::singleShot(warmupMs, &app, [&, phase] {
            const int framesBefore = decodedFrames;
            swapState->activePhase.store(phase, std::memory_order_release);
            QTimer::singleShot(measuredMsPerQuality, &app, [&, phase, framesBefore] {
                swapState->activePhase.store(-1, std::memory_order_release);
                phaseFrameCounts[static_cast<size_t>(phase)] = decodedFrames - framesBefore;
                phaseFrameSizes[static_cast<size_t>(phase)] = latestFrame.size();
                runQualityPhase(phase + 1);
            });
        });
    };

    window.show();
    projectVm.play();
    runQualityPhase(0);
    QTimer::singleShot(8500, &app, [&] {
        if (!captureFinished) {
            swapState->activePhase.store(-1, std::memory_order_release);
            acceptFrames.store(false, std::memory_order_release);
            projectVm.pause();
            runLoop.quit();
        }
    });
    runLoop.exec();
    const QSGRendererInterface* renderer = window.rendererInterface();
    const auto api = renderer ? renderer->graphicsApi() : QSGRendererInterface::Unknown;
    window.close();
    projectVm.shutdown();

    std::cout << "[PreviewPlayback] layers=2 source=H.264 320x180 project=1280x720\n";

    std::array<std::vector<qint64>, 3> times;
    {
        std::lock_guard<std::mutex> lock(swapState->samplesMutex);
        times = swapState->phaseSwapTimes;
    }
    std::array<PhaseStats, 3> stats{};
    bool phasesPassed = true;
    for (size_t phase = 0; phase < stats.size(); ++phase) {
        stats[phase] = measure(times[phase]);
        std::cout << "[PreviewPlayback] quality=" << qualityLabels[phase]
                  << " swaps=" << stats[phase].swaps
                  << " fps=" << stats[phase].fps
                  << " p95=" << stats[phase].p95Ms << "ms"
                  << " max=" << stats[phase].maxMs << "ms"
                  << " frames=" << phaseFrameCounts[phase]
                  << " frameSize=" << phaseFrameSizes[phase].width() << 'x'
                  << phaseFrameSizes[phase].height() << '\n';
        phasesPassed = phasesPassed
            && stats[phase].fps >= 24.0
            && stats[phase].p95Ms <= 70.0
            && stats[phase].maxMs <= 200.0
            && phaseFrameCounts[phase] >= 20
            && phaseFrameSizes[phase] == expectedSizes[phase];
    }

    QColor expectedPixel;
    QColor actualPixel;
    bool imageMatches = false;
    if (!latestFrame.isNull() && !captured.isNull()) {
        expectedPixel = latestFrame.pixelColor(latestFrame.width() / 2, latestFrame.height() / 2);
        actualPixel = captured.pixelColor(captured.width() / 2, captured.height() / 2);
        imageMatches = closeColor(actualPixel, expectedPixel);
    }

    std::cout << "[PreviewPlayback] API=" << graphicsApiName(api)
              << " finalSwap=" << swapState->finalFrameSwapped.load(std::memory_order_acquire)
              << " captured=" << captured.width() << 'x' << captured.height()
              << " pixel=" << actualPixel.red() << ',' << actualPixel.green() << ','
              << actualPixel.blue()
              << " expected=" << expectedPixel.red() << ',' << expectedPixel.green() << ','
              << expectedPixel.blue()
              << " image=" << (screenshotSaved ? outputPath.toStdString() : "save failed")
              << '\n';

#ifdef Q_OS_WIN
    timeEndPeriod(1);
#endif

    const bool runtimePassed = captureFinished
        && swapState->finalFrameSwapped.load(std::memory_order_acquire)
        && phasesPassed
        && imageMatches
        && screenshotSaved
        && api == QSGRendererInterface::Direct3D11;
    if (!runtimePassed) {
        std::cerr << "[PreviewPlayback] FAIL: decoded preview did not meet the presentation gate\n";
        return 1;
    }

    std::cout << "[PreviewPlayback] PASS: decoded frames reached the Direct3D 11 scene graph in all qualities\n";
    return 0;
}
