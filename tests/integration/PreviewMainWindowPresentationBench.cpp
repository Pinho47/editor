// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QCoreApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QThread>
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

#include "DiagnosticViewModel.h"
#include "ProjectViewModel.h"
#include "TestMediaFixture.h"
#include "VideoPreviewItem.h"

#ifndef EDITOR_MAIN_QML_PATH
#define EDITOR_MAIN_QML_PATH ""
#endif

namespace {

using Clock = std::chrono::steady_clock;

constexpr int projectWidth = 1280;
constexpr int projectHeight = 720;
constexpr int defaultWindowWidth = 1280;
constexpr int defaultWindowHeight = 720;
constexpr int warmupMs = 300;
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
    constexpr int tolerance = 12;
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

struct MainWindowFrameState {
    Clock::time_point benchStart;
    std::atomic_int activePhase{-1};
    std::mutex samplesMutex;
    std::array<std::vector<qint64>, 3> phaseSwapTimes;
    std::array<std::atomic_int, 3> phaseRenderCounts{};
    std::atomic_bool finalFrameRequested{false};
    std::atomic_bool finalFrameSwapped{false};
    std::atomic_bool finalFrameRendered{false};
    std::atomic_bool windowExposed{false};
    std::atomic_bool windowExposureLost{false};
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

bool waitForPreviewGeometry(QQuickItem* item, int timeoutMs = 2000) {
    const auto start = Clock::now();
    while (Clock::now() - start < std::chrono::milliseconds(timeoutMs)) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
        if (item && item->width() > 100.0 && item->height() > 100.0) return true;
        QThread::msleep(5);
    }
    return item && item->width() > 100.0 && item->height() > 100.0;
}

QQuickItem* findVisualItem(QQuickItem* parent, const QString& objectName) {
    if (!parent) return nullptr;
    if (parent->objectName() == objectName) return parent;
    for (QQuickItem* child : parent->childItems()) {
        if (QQuickItem* match = findVisualItem(child, objectName)) return match;
    }
    return nullptr;
}

}

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("Preview full editor presentation check");
    app.setQuitOnLastWindowClosed(false);
    QQuickStyle::setStyle("Basic");

    bool widthOk = false;
    bool heightOk = false;
    const int requestedWidth = qEnvironmentVariableIntValue(
        "EDITOR_PREVIEW_BENCH_WINDOW_WIDTH", &widthOk);
    const int requestedHeight = qEnvironmentVariableIntValue(
        "EDITOR_PREVIEW_BENCH_WINDOW_HEIGHT", &heightOk);
    const int windowWidth = widthOk && requestedWidth > 0
        ? std::clamp(requestedWidth, 860, 1920) : defaultWindowWidth;
    const int windowHeight = heightOk && requestedHeight > 0
        ? std::clamp(requestedHeight, 560, 1080) : defaultWindowHeight;

    const QString qmlPath = QString::fromUtf8(EDITOR_MAIN_QML_PATH);
    if (qmlPath.isEmpty()) {
        std::cerr << "[PreviewMain] Main.qml path was not configured\n";
        return 2;
    }

    QString mediaPath = qEnvironmentVariable("EDITOR_PREVIEW_BENCH_MEDIA");
    if (mediaPath.isEmpty()) {
        const auto fixturePath = test_support::ensureVideoFixture();
        if (fixturePath.empty()) {
            std::cerr << "[PreviewMain] Could not create the H.264 media fixture\n";
            return 2;
        }
        mediaPath = QString::fromStdString(fixturePath.string());
    }
    if (!QFileInfo::exists(mediaPath)) {
        std::cerr << "[PreviewMain] Input media does not exist: "
                  << mediaPath.toStdString() << '\n';
        return 2;
    }

    editor::app::VideoFrameProvider frameProvider;
    editor::app::ProjectViewModel projectVm(&frameProvider);
    projectVm.applyProjectSettings(projectWidth, projectHeight, 60, 20, false);
    projectVm.setPreviewQuality(QStringLiteral("full"));
    projectVm.importMedia(mediaPath);
    if (projectVm.assets().isEmpty()) {
        std::cerr << "[PreviewMain] Failed to import the H.264 media fixture\n";
        projectVm.shutdown();
        return 2;
    }
    const QString assetId = projectVm.assets().first().toMap().value("id").toString();
    const QVariantMap sourceAsset = projectVm.assets().first().toMap();
    projectVm.addClip(assetId, 0, 0.0);
    projectVm.addVideoTrack();
    projectVm.addClip(assetId, 0, 0.0);

    qmlRegisterType<editor::app::DiagnosticViewModel>("Editor.Diagnostic", 1, 0, "DiagnosticViewModel");
    qmlRegisterType<editor::app::VideoPreviewItem>("Editor.Preview", 1, 0, "VideoPreviewItem");
    QQmlEngine engine;
    engine.rootContext()->setContextProperty("projectVm", &projectVm);
    engine.rootContext()->setContextProperty("smokeMode", false);

    QQmlComponent component(&engine, QUrl::fromLocalFile(qmlPath));
    if (!component.isReady()) {
        std::cerr << component.errorString().toStdString() << '\n';
        projectVm.shutdown();
        return 2;
    }
    std::unique_ptr<QObject> root(component.create());
    auto* window = qobject_cast<QQuickWindow*>(root.get());
    if (!root || !window) {
        std::cerr << component.errorString().toStdString() << '\n';
        std::cerr << "[PreviewMain] Main.qml failed to create a Quick window\n";
        projectVm.shutdown();
        return 2;
    }

    window->resize(windowWidth, windowHeight);
    window->setFlag(Qt::WindowDoesNotAcceptFocus, true);
    auto* previewItem = qobject_cast<QQuickItem*>(
        root->findChild<QObject*>(QStringLiteral("gpuPreview"), Qt::FindChildrenRecursively));
    auto* mediaBinItem = qobject_cast<QQuickItem*>(
        root->findChild<QObject*>(QStringLiteral("mediaBinPanel"), Qt::FindChildrenRecursively));
    if (!previewItem || !mediaBinItem) {
        std::cerr << "[PreviewMain] Main.qml preview or media bin was not found\n";
        root.reset();
        projectVm.shutdown();
        return 2;
    }

    std::atomic_bool acceptFrames{true};
    int decodedFrames = 0;
    QImage latestFrame;
    QObject::connect(&projectVm, &editor::app::ProjectViewModel::frameUpdated,
                     window, [&](const QImage& frame) {
        if (!acceptFrames.load(std::memory_order_acquire)) return;
        latestFrame = frame;
        ++decodedFrames;
    });

    window->show();
    if (!waitForPreviewGeometry(previewItem)) {
        std::cerr << "[PreviewMain] Main.qml preview panel did not obtain its layout size\n";
        window->setProperty("allowCloseWithoutSaving", true);
        window->close();
        root.reset();
        projectVm.shutdown();
        return 2;
    }
    QQuickItem* insertAssetButton = nullptr;
    const auto delegateDeadline = Clock::now() + std::chrono::seconds(2);
    while (!insertAssetButton && Clock::now() < delegateDeadline) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
        insertAssetButton = findVisualItem(
            mediaBinItem, QStringLiteral("mediaBinInsertAssetButton"));
        QThread::msleep(5);
    }
    if (!insertAssetButton) {
        std::cerr << "[PreviewMain] Media insert button delegate was not created\n";
        window->setProperty("allowCloseWithoutSaving", true);
        window->close();
        root.reset();
        projectVm.shutdown();
        return 2;
    }
    const QRectF insertButtonRect = insertAssetButton->mapRectToItem(
        mediaBinItem, insertAssetButton->boundingRect());
    const bool insertButtonFits = insertButtonRect.left() >= -1.0
        && insertButtonRect.right() <= mediaBinItem->width() + 1.0;
    QQuickItem* inspectorClipProperties = findVisualItem(
        window->contentItem(), QStringLiteral("inspectorClipProperties"));
    QQuickItem* inspectorEmptyState = findVisualItem(
        window->contentItem(), QStringLiteral("inspectorEmptyState"));
    const bool inspectorShowsSelectedClip = inspectorClipProperties && inspectorEmptyState
        && inspectorClipProperties->isVisible() && !inspectorEmptyState->isVisible()
        && !projectVm.selectedClipId().isEmpty()
        && projectVm.selectedClipProps().value("hasVideo").toBool();

    const auto frameState = std::make_shared<MainWindowFrameState>();
    frameState->benchStart = Clock::now();
    frameState->windowExposed.store(window->isExposed(), std::memory_order_release);
    QObject::connect(window, &QQuickWindow::frameSwapped, window, [frameState] {
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
            Clock::now() - frameState->benchStart).count();
        const int phase = frameState->activePhase.load(std::memory_order_acquire);
        if (phase >= 0 && phase < static_cast<int>(frameState->phaseSwapTimes.size())) {
            std::lock_guard<std::mutex> lock(frameState->samplesMutex);
            frameState->phaseSwapTimes[static_cast<size_t>(phase)].push_back(elapsed);
        }
        if (frameState->finalFrameRequested.load(std::memory_order_acquire)
            && elapsed >= frameState->finalRequestNs.load(std::memory_order_acquire)) {
            frameState->finalFrameSwapped.store(true, std::memory_order_release);
        }
    }, Qt::DirectConnection);
    QObject::connect(window, &QQuickWindow::afterRendering, window, [frameState] {
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
            Clock::now() - frameState->benchStart).count();
        const int phase = frameState->activePhase.load(std::memory_order_acquire);
        if (phase >= 0 && phase < static_cast<int>(frameState->phaseRenderCounts.size())) {
            frameState->phaseRenderCounts[static_cast<size_t>(phase)].fetch_add(
                1, std::memory_order_relaxed);
        }
        if (frameState->finalFrameRequested.load(std::memory_order_acquire)
            && elapsed >= frameState->finalRequestNs.load(std::memory_order_acquire)) {
            frameState->finalFrameRendered.store(true, std::memory_order_release);
        }
    }, Qt::DirectConnection);
    QTimer exposurePollTimer;
    exposurePollTimer.setInterval(25);
    QObject::connect(&exposurePollTimer, &QTimer::timeout, &app, [frameState, window] {
        const bool exposed = window->isExposed();
        frameState->windowExposed.store(exposed, std::memory_order_release);
        if (!exposed) frameState->windowExposureLost.store(true, std::memory_order_release);
    });
    exposurePollTimer.start();

    std::array<int, 3> phaseFrameCounts{};
    std::array<QSize, 3> phaseFrameSizes{};
    QImage captured;
    bool screenshotSaved = false;
    bool captureFinished = false;
    const QString outputPath = argc >= 2
        ? QString::fromLocal8Bit(argv[1])
        : QStringLiteral("preview-main-window.png");
    QEventLoop runLoop;

    std::function<void(int)> runQualityPhase;
    runQualityPhase = [&](int phase) {
        if (phase >= static_cast<int>(qualities.size())) {
            frameState->activePhase.store(-1, std::memory_order_release);
            acceptFrames.store(false, std::memory_order_release);
            projectVm.pause();
            frameState->finalRequestNs.store(std::chrono::duration_cast<std::chrono::nanoseconds>(
                Clock::now() - frameState->benchStart).count(), std::memory_order_release);
            frameState->finalFrameRequested.store(true, std::memory_order_release);
            window->update();
            QTimer::singleShot(250, &app, [&] {
                captured = window->grabWindow();
                screenshotSaved = !captured.isNull() && captured.save(outputPath);
                captureFinished = true;
                runLoop.quit();
            });
            return;
        }

        frameState->activePhase.store(-1, std::memory_order_release);
        projectVm.setPreviewQuality(QString::fromLatin1(qualities[static_cast<size_t>(phase)]));
        QTimer::singleShot(warmupMs, &app, [&, phase] {
            const int framesBefore = decodedFrames;
            frameState->activePhase.store(phase, std::memory_order_release);
            QTimer::singleShot(measuredMsPerQuality, &app, [&, phase, framesBefore] {
                frameState->activePhase.store(-1, std::memory_order_release);
                phaseFrameCounts[static_cast<size_t>(phase)] = decodedFrames - framesBefore;
                phaseFrameSizes[static_cast<size_t>(phase)] = latestFrame.size();
                runQualityPhase(phase + 1);
            });
        });
    };

    projectVm.play();
    auto* preparationOverlay=root->findChild<QObject*>(QStringLiteral("previewBufferingOverlay"));
    if(!projectVm.playbackBuffering() || !preparationOverlay || !preparationOverlay->property("visible").toBool()
        || !window->grabWindow().save(outputPath+QStringLiteral(".buffering.png"))) {
        std::cerr << "[PreviewMain] FAIL: preparation indicator was not visible before playback\n";
        projectVm.pause(); window->setProperty("allowCloseWithoutSaving",true); window->close();
        root.reset(); projectVm.shutdown(); return 1;
    }
    runQualityPhase(0);
    QTimer::singleShot(8500, &app, [&] {
        if (!captureFinished) {
            frameState->activePhase.store(-1, std::memory_order_release);
            acceptFrames.store(false, std::memory_order_release);
            projectVm.pause();
            runLoop.quit();
        }
    });
    runLoop.exec();
    exposurePollTimer.stop();

    const QSGRendererInterface* renderer = window->rendererInterface();
    const auto api = renderer ? renderer->graphicsApi() : QSGRendererInterface::Unknown;
    const QPointF previewCenter = previewItem->mapToScene(
        QPointF(previewItem->width() / 2.0, previewItem->height() / 2.0));
    const bool validCapture = !captured.isNull() && captured.width() > 0 && captured.height() > 0;
    QColor expectedPixel;
    QColor actualPixel;
    bool imageMatches = false;
    if (validCapture && !latestFrame.isNull()) {
        const qreal scaleX = static_cast<qreal>(captured.width()) / window->width();
        const qreal scaleY = static_cast<qreal>(captured.height()) / window->height();
        const int pixelX = std::clamp(qRound(previewCenter.x() * scaleX), 0, captured.width() - 1);
        const int pixelY = std::clamp(qRound(previewCenter.y() * scaleY), 0, captured.height() - 1);
        actualPixel = captured.pixelColor(pixelX, pixelY);
        expectedPixel = latestFrame.pixelColor(latestFrame.width() / 2, latestFrame.height() / 2);
        imageMatches = closeColor(actualPixel, expectedPixel);
    }

    std::cout << "[PreviewMain] window=" << window->width() << 'x' << window->height()
              << " preview=" << previewItem->width() << 'x' << previewItem->height()
              << " mediaBin=" << mediaBinItem->width()
              << " insertButton=" << insertButtonRect.x() << ',' << insertButtonRect.width()
              << " insertFits=" << insertButtonFits
              << " inspectorShowsClip=" << inspectorShowsSelectedClip
              << " layers=2 source=" << sourceAsset.value("codec").toString().toStdString()
              << ' ' << sourceAsset.value("resolution").toString().toStdString()
              << " project=1280x720\n";
    std::array<std::vector<qint64>, 3> times;
    {
        std::lock_guard<std::mutex> lock(frameState->samplesMutex);
        times = frameState->phaseSwapTimes;
    }
    std::array<PhaseStats, 3> stats{};
    bool phasesPassed = true;
    for (size_t phase = 0; phase < stats.size(); ++phase) {
        stats[phase] = measure(times[phase]);
        std::cout << "[PreviewMain] quality=" << qualityLabels[phase]
                  << " swaps=" << stats[phase].swaps
                  << " fps=" << stats[phase].fps
                  << " p95=" << stats[phase].p95Ms << "ms"
                  << " max=" << stats[phase].maxMs << "ms"
                  << " renders=" << frameState->phaseRenderCounts[phase].load(
                         std::memory_order_acquire)
                  << " frames=" << phaseFrameCounts[phase]
                  << " frameSize=" << phaseFrameSizes[phase].width() << 'x'
                  << phaseFrameSizes[phase].height() << '\n';
        phasesPassed = phasesPassed
            && stats[phase].fps >= 24.0
            && stats[phase].p95Ms <= 70.0
            && stats[phase].maxMs <= 250.0
            && phaseFrameCounts[phase] >= 20
            && phaseFrameSizes[phase] == expectedSizes[phase];
    }

    std::cout << "[PreviewMain] API=" << graphicsApiName(api)
              << " finalSwap=" << frameState->finalFrameSwapped.load(std::memory_order_acquire)
              << " finalRender=" << frameState->finalFrameRendered.load(std::memory_order_acquire)
              << " exposed=" << frameState->windowExposed.load(std::memory_order_acquire)
              << " exposureLost=" << frameState->windowExposureLost.load(std::memory_order_acquire)
              << " captured=" << captured.width() << 'x' << captured.height()
              << " pixel=" << actualPixel.red() << ',' << actualPixel.green() << ','
              << actualPixel.blue()
              << " expected=" << expectedPixel.red() << ',' << expectedPixel.green() << ','
              << expectedPixel.blue()
              << " image=" << (screenshotSaved ? outputPath.toStdString() : "save failed")
              << '\n';

    window->setProperty("allowCloseWithoutSaving", true);
    window->close();
    root.reset();
    projectVm.shutdown();

    const bool runtimePassed = captureFinished
        && frameState->finalFrameSwapped.load(std::memory_order_acquire)
        && phasesPassed
        && imageMatches
        && insertButtonFits
        && inspectorShowsSelectedClip
        && screenshotSaved
        && api == QSGRendererInterface::Direct3D11;
    if (!runtimePassed) {
        std::cerr << "[PreviewMain] FAIL: full editor preview did not meet the presentation gate\n";
        return 1;
    }

    std::cout << "[PreviewMain] PASS: decoded frames reached the Main.qml preview in all qualities\n";
    return 0;
}
