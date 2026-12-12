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
#include <iostream>
#include <memory>
#include <mutex>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#endif

#include "VideoPreviewItem.h"

namespace {

using Clock = std::chrono::steady_clock;

struct PresentationState {
    Clock::time_point benchStart;
    std::mutex swapsMutex;
    std::vector<qint64> swapTimesNs;
    std::atomic_bool finalFrameRequested{false};
    std::atomic_bool finalFrameSwapped{false};
    std::atomic<qint64> finalRequestNs{0};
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
    constexpr int tolerance = 4;
    return std::abs(actual.red() - expected.red()) <= tolerance
        && std::abs(actual.green() - expected.green()) <= tolerance
        && std::abs(actual.blue() - expected.blue()) <= tolerance;
}

}  

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("Preview Presentation Bench");
    app.setQuitOnLastWindowClosed(false);

#ifdef Q_OS_WIN
    timeBeginPeriod(1);
#endif

    constexpr int inputWidth = 1280;
    constexpr int inputHeight = 720;
    constexpr int windowWidth = 640;
    constexpr int windowHeight = 360;
    constexpr int durationMs = 3000;
    const std::array<QColor, 4> colors = {
        QColor(235, 42, 38), QColor(35, 196, 108),
        QColor(44, 116, 232), QColor(236, 190, 42)
    };
    std::array<QImage, 4> frames;
    for (size_t index = 0; index < frames.size(); ++index) {
        frames[index] = QImage(inputWidth, inputHeight, QImage::Format_RGBA8888);
        frames[index].fill(colors[index]);
    }

    QQuickWindow window;
    window.setTitle(QStringLiteral("Preview presentation check"));
    window.setFlags(Qt::Tool | Qt::WindowDoesNotAcceptFocus);
    window.setWidth(windowWidth);
    window.setHeight(windowHeight);
    window.setColor(QColor(12, 12, 12));

    auto* preview = new editor::app::VideoPreviewItem();
    preview->setParentItem(window.contentItem());
    preview->setWidth(windowWidth);
    preview->setHeight(windowHeight);
    preview->setFrame(frames[0]);

     
     
    const auto presentationState = std::make_shared<PresentationState>();
    presentationState->benchStart = Clock::now();
    QObject::connect(&window, &QQuickWindow::frameSwapped, &window, [presentationState] {
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
            Clock::now() - presentationState->benchStart).count();
        {
            std::lock_guard<std::mutex> lock(presentationState->swapsMutex);
            presentationState->swapTimesNs.push_back(elapsed);
        }
        if (presentationState->finalFrameRequested.load(std::memory_order_acquire)
            && elapsed >= presentationState->finalRequestNs.load(std::memory_order_acquire)) {
            presentationState->finalFrameSwapped.store(true, std::memory_order_release);
        }
    }, Qt::DirectConnection);

    window.show();

    const QColor expectedFinal = QColor(24, 178, 220);
    QImage finalFrame(inputWidth, inputHeight, QImage::Format_RGBA8888);
    finalFrame.fill(expectedFinal);
    const QString outputPath = argc >= 2
        ? QString::fromLocal8Bit(argv[1])
        : QStringLiteral("preview-scenegraph.png");
    QImage captured;
    bool screenshotSaved = false;
    bool captureFinished = false;

    int publishedFrames = 1;
    QTimer publishTimer;
    publishTimer.setInterval(16);
    QObject::connect(&publishTimer, &QTimer::timeout, &app, [&] {
        const size_t frameIndex = static_cast<size_t>(publishedFrames % static_cast<int>(frames.size()));
        preview->setFrame(frames[frameIndex]);
        ++publishedFrames;
    });
    publishTimer.start();

    QEventLoop runLoop;
    QTimer::singleShot(durationMs, &app, [&] {
        publishTimer.stop();
        presentationState->finalRequestNs.store(std::chrono::duration_cast<std::chrono::nanoseconds>(
            Clock::now() - presentationState->benchStart).count(), std::memory_order_release);
        presentationState->finalFrameRequested.store(true, std::memory_order_release);
        preview->setFrame(finalFrame);
        window.update();
        QTimer::singleShot(250, &app, [&] {
            captured = window.grabWindow();
            screenshotSaved = !captured.isNull() && captured.save(outputPath);
            captureFinished = true;
            runLoop.quit();
        });
    });
    QTimer::singleShot(durationMs + 2500, &app, [&] {
        if (!captureFinished) {
            runLoop.quit();
        }
    });
    runLoop.exec();

    std::vector<qint64> times;
    {
        std::lock_guard<std::mutex> lock(presentationState->swapsMutex);
        times = presentationState->swapTimesNs;
    }
    std::vector<double> intervalsMs;
    intervalsMs.reserve(times.size() > 0 ? times.size() - 1 : 0);
    for (size_t index = 1; index < times.size(); ++index) {
        intervalsMs.push_back(static_cast<double>(times[index] - times[index - 1]) / 1'000'000.0);
    }
    std::sort(intervalsMs.begin(), intervalsMs.end());
    const double fps = times.size() > 1
        ? (static_cast<double>(times.size() - 1) * 1'000'000'000.0
           / static_cast<double>(times.back() - times.front()))
        : 0.0;
    const double p95Ms = intervalsMs.empty()
        ? 0.0
        : intervalsMs[static_cast<size_t>(std::floor((intervalsMs.size() - 1) * 0.95))];
    const double maxMs = intervalsMs.empty() ? 0.0 : intervalsMs.back();
    const QSGRendererInterface* renderer = window.rendererInterface();
    const auto api = renderer ? renderer->graphicsApi() : QSGRendererInterface::Unknown;
    window.close();
    std::cout << "[PreviewPresentation] API=" << graphicsApiName(api)
              << " swaps=" << times.size()
              << " fps=" << fps
              << " p95=" << p95Ms << "ms"
              << " max=" << maxMs << "ms\n" << std::flush;
    QColor sampled;
    if (!captured.isNull()) {
        sampled = captured.pixelColor(captured.width() / 2, captured.height() / 2);
    }

    std::cout << "[PreviewPresentation] source=" << inputWidth << "x" << inputHeight
              << " captured=" << captured.width() << "x" << captured.height()
              << " center=" << sampled.red() << ',' << sampled.green() << ',' << sampled.blue()
              << " expected=" << expectedFinal.red() << ',' << expectedFinal.green() << ','
              << expectedFinal.blue()
              << " finalSwap=" << presentationState->finalFrameSwapped.load(std::memory_order_acquire)
              << " image=" << (screenshotSaved ? outputPath.toStdString() : "save failed")
              << '\n';

#ifdef Q_OS_WIN
    timeEndPeriod(1);
#endif

    const bool imageMatches = !captured.isNull() && closeColor(sampled, expectedFinal);
    if (!presentationState->finalFrameSwapped.load(std::memory_order_acquire) || times.size() < 2
        || fps < 45.0 || !imageMatches || !screenshotSaved
        || api != QSGRendererInterface::Direct3D11) {
        std::cerr << "[PreviewPresentation] FAIL: texture presentation did not meet the runtime gate\n";
        return 1;
    }

    std::cout << "[PreviewPresentation] PASS: frame swaps and captured pixels verified\n";
    return 0;
}
