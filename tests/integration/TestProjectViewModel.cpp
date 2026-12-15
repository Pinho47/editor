// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef NDEBUG
#undef NDEBUG  
#endif
#include <QJsonArray>
#include <QJsonDocument>
#include <cassert>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <filesystem>
#include <chrono>
#include <condition_variable>
#include <limits>
#include <mutex>
#include <thread>
#include <QGuiApplication>
#include <QByteArray>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QEventLoop>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QProcess>
#include <QUrl>
#include <QUuid>

#include "ProjectViewModel.h"
#include "TimelineCompositor.h"
#include "VideoFrameProvider.h"
#include "media/MediaProbe.h"
#include "media/DecodeSession.h"
#include "media/AudioWaveform.h"
#include "AudioLoopbackProbe.h"
#include "../TestMediaFixture.h"

namespace fs = std::filesystem;

namespace {

void appendU16(QByteArray& bytes, uint16_t value) {
    bytes.append(static_cast<char>(value & 0xff));
    bytes.append(static_cast<char>((value >> 8) & 0xff));
}

void appendU32(QByteArray& bytes, uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        bytes.append(static_cast<char>((value >> shift) & 0xff));
    }
}

QString createWaveformFixture() {
    constexpr uint32_t sampleRate = 48000;
    constexpr uint16_t channels = 2;
    constexpr uint32_t sampleCount = sampleRate * 2;

    QByteArray bytes;
    bytes.reserve(static_cast<int>(44 + sampleCount * channels * sizeof(int16_t)));
    bytes.append("RIFF", 4);
    appendU32(bytes, 36 + sampleCount * channels * sizeof(int16_t));
    bytes.append("WAVEfmt ", 8);
    appendU32(bytes, 16);
    appendU16(bytes, 1);
    appendU16(bytes, channels);
    appendU32(bytes, sampleRate);
    appendU32(bytes, sampleRate * channels * sizeof(int16_t));
    appendU16(bytes, channels * sizeof(int16_t));
    appendU16(bytes, 16);
    bytes.append("data", 4);
    appendU32(bytes, sampleCount * channels * sizeof(int16_t));

    constexpr double pi = 3.14159265358979323846;
    for (uint32_t sample = 0; sample < sampleCount; ++sample) {
        const int16_t value = sample < sampleRate
            ? static_cast<int16_t>(std::sin(2.0 * pi * 440.0 * sample / sampleRate) * 16384.0)
            : 0;
        appendU16(bytes, static_cast<uint16_t>(value));
        appendU16(bytes, static_cast<uint16_t>(value));
    }

    static QTemporaryDir directory;
    if (!directory.isValid()) return {};
    const QString path = directory.filePath(QStringLiteral("tone-and-silence.wav"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) return {};
    return path;
}

bool waitForWaveform(editor::app::ProjectViewModel& vm, const QString& assetId) {
    QElapsedTimer timeout;
    timeout.start();
    while (!vm.audioWaveforms().contains(assetId) && timeout.elapsed() < 10000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
    return vm.audioWaveforms().contains(assetId);
}

int countTimelineClips(const QVariantList& tracks) {
    int count = 0;
    for (const QVariant& trackValue : tracks) {
        count += trackValue.toMap().value("clips").toList().size();
    }
    return count;
}

void verifyAutosaveRecoveryFlows() {
    QTemporaryDir projectDirectory;
    assert(projectDirectory.isValid());
    const QString unsavedAutosavePath = QDir(QString::fromLocal8Bit(qgetenv("EDITOR_TEST_SETTINGS_DIR")))
        .filePath(QStringLiteral("editor_unsaved.editorproj.autosave.editorproj"));
    QFile::remove(unsavedAutosavePath);

    auto forceAutosave = [](editor::app::ProjectViewModel& vm) {
        return QMetaObject::invokeMethod(&vm, "performAutosave", Qt::DirectConnection);
    };

    QProcess interruptedProcess;
    interruptedProcess.setProgram(QCoreApplication::applicationFilePath());
    interruptedProcess.setArguments({QStringLiteral("--crash-after-unsaved-autosave")});
    interruptedProcess.start();
    assert(interruptedProcess.waitForStarted(5000));
    assert(interruptedProcess.waitForFinished(15000));
    assert(interruptedProcess.exitStatus() == QProcess::NormalExit);
    assert(interruptedProcess.exitCode() == 0);
    assert(QFileInfo::exists(unsavedAutosavePath));

    const QString saveAsPath = projectDirectory.filePath(QStringLiteral("recovered-unsaved.editorproj"));
    {
        editor::app::ProjectViewModel restarted;
        assert(restarted.autosaveRecoveryAvailable());
        restarted.recoverAutosave();
        assert(!restarted.autosaveRecoveryAvailable());
        assert(restarted.hasUnsavedChanges());
        assert(!restarted.hasSavedProjectPath());
        assert(countTimelineClips(restarted.tracks()) == 1);
        restarted.saveProject(saveAsPath);
        assert(QFileInfo::exists(saveAsPath));
        assert(!restarted.hasUnsavedChanges());
    }
    {
        editor::app::ProjectViewModel afterSaveAs;
        assert(!afterSaveAs.autosaveRecoveryAvailable());
    }
    assert(!QFileInfo::exists(unsavedAutosavePath));

    {
        editor::app::ProjectViewModel original;
        original.newProject();
        original.addTextClip(QStringLiteral("discarded recovery draft"), 2.0);
        assert(forceAutosave(original));
        assert(QFileInfo::exists(unsavedAutosavePath));
    }
    {
        editor::app::ProjectViewModel restarted;
        assert(restarted.autosaveRecoveryAvailable());
        restarted.discardAutosaveRecovery();
        assert(!restarted.autosaveRecoveryAvailable());
        assert(!QFileInfo::exists(unsavedAutosavePath));
    }
    {
        editor::app::ProjectViewModel afterDiscard;
        assert(!afterDiscard.autosaveRecoveryAvailable());
    }

    const QString savedProjectPath = projectDirectory.filePath(QStringLiteral("saved-project.editorproj"));
    {
        editor::app::ProjectViewModel original;
        original.newProject();
        original.addTextClip(QStringLiteral("saved baseline"), 2.0);
        original.saveProject(savedProjectPath);
        assert(QFileInfo::exists(savedProjectPath));
        original.addTextClip(QStringLiteral("recovered saved edit"), 3.0);
        assert(forceAutosave(original));
        assert(QFileInfo::exists(savedProjectPath + QStringLiteral(".autosave.editorproj")));
    }
    {
        editor::app::ProjectViewModel restarted;
        assert(restarted.autosaveRecoveryAvailable());
        restarted.recoverAutosave();
        assert(!restarted.autosaveRecoveryAvailable());
        assert(restarted.hasUnsavedChanges());
        assert(restarted.hasSavedProjectPath());
        assert(countTimelineClips(restarted.tracks()) == 2);
        restarted.saveCurrentProject();
        assert(!restarted.hasUnsavedChanges());
        assert(!QFileInfo::exists(savedProjectPath + QStringLiteral(".autosave.editorproj")));
    }
    {
        editor::app::ProjectViewModel afterSavedRecovery;
        assert(!afterSavedRecovery.autosaveRecoveryAvailable());
    }
    std::cout << "[TestProjectViewModel] Autosave restart recovery, Save As cleanup, saved-project recovery and discard: OK\n";
}

bool verifyLatestLayerBatchWins(const QString& mediaPath) {
    auto* worker = new editor::app::FrameDecodeWorker();
    QThread decodeThread;
    worker->moveToThread(&decodeThread);
    std::atomic<bool> redirected{false};
    std::mutex resultMutex;
    std::condition_variable resultChanged;
    bool staleBatchPublished = false;
    bool latestBatchPublished = false;

    QObject::connect(&decodeThread, &QThread::started,
                     worker, &editor::app::FrameDecodeWorker::run);
    QObject::connect(&decodeThread, &QThread::finished,
                     worker, &QObject::deleteLater);
    QObject::connect(worker, &editor::app::FrameDecodeWorker::ramCacheUpdated,
                     worker, [&](int, int) {
        if (redirected.exchange(true)) return;
        const editor::app::FrameLayerRequest latest{
            QStringLiteral("latest-clip"), mediaPath,
            editor::core::RationalTime::fromSeconds(0.1, editor::core::Rational(1, 30)),
            30.0
        };
        worker->requestFrames({latest}, true, 1280, 720, 2, 0.1, 30.0);
    }, Qt::DirectConnection);
    QObject::connect(worker, &editor::app::FrameDecodeWorker::framesReady,
                     worker, [&](const QVariantMap&, quint64 generation, double) {
        {
            std::lock_guard<std::mutex> lock(resultMutex);
            if (generation == 1) staleBatchPublished = true;
            if (generation == 2) latestBatchPublished = true;
        }
        resultChanged.notify_one();
        if (generation == 2) {
            worker->stop();
            decodeThread.quit();
        }
    }, Qt::DirectConnection);

    std::vector<editor::app::FrameLayerRequest> staleLayers;
    for (int index = 0; index < 3; ++index) {
        staleLayers.push_back({
            QStringLiteral("stale-clip-%1").arg(index), mediaPath,
            editor::core::RationalTime(0, editor::core::Rational(1, 30)),
            30.0
        });
    }
    decodeThread.start();
    worker->requestFrames(staleLayers, true, 1280, 720, 1, 0.0, 30.0);
    {
        std::unique_lock<std::mutex> lock(resultMutex);
        resultChanged.wait_for(lock, std::chrono::seconds(15), [&] {
            return latestBatchPublished;
        });
    }
    worker->stop();
    decodeThread.quit();
    const bool stopped = decodeThread.wait(5000);

    std::lock_guard<std::mutex> lock(resultMutex);
    return stopped && redirected.load() && latestBatchPublished && !staleBatchPublished;
}

bool verifyPlaybackBatchSurvivesNewTick(const QString& mediaPath) {
    auto* worker = new editor::app::FrameDecodeWorker();
    QThread thread;
    worker->moveToThread(&thread);
    worker->setPlaying(true);
    std::atomic<bool> queued{false};
    std::mutex mutex;
    std::condition_variable changed;
    bool firstPublished = false;
    bool nextPublished = false;
    auto layersAt = [&](double seconds) {
        std::vector<editor::app::FrameLayerRequest> layers;
        for (const QString id : {QString("base"), QString("overlay")}) {
            layers.push_back({id, mediaPath, editor::core::RationalTime::fromSeconds(
                seconds, editor::core::Rational(1, 30)), 30.0});
        }
        return layers;
    };
    QObject::connect(&thread, &QThread::started, worker, &editor::app::FrameDecodeWorker::run);
    QObject::connect(&thread, &QThread::finished, worker, &QObject::deleteLater);
    QObject::connect(worker, &editor::app::FrameDecodeWorker::ramCacheUpdated, worker,
        [&](int, int) {
            if (!queued.exchange(true)) worker->requestFrames(layersAt(0.1), false, 320, 180, 1, 0.1, 30);
        }, Qt::DirectConnection);
    QObject::connect(worker, &editor::app::FrameDecodeWorker::framesReady, worker,
        [&](const QVariantMap& frames, quint64 generation, double time) {
            {
                std::lock_guard<std::mutex> lock(mutex);
                if (generation == 1 && frames.size() == 2) {
                    if (std::abs(time) < 0.001) firstPublished = true;
                    if (std::abs(time - 0.1) < 0.001) nextPublished = true;
                }
            }
            changed.notify_one();
            if (time > 0.05) { worker->stop(); thread.quit(); }
        }, Qt::DirectConnection);
    thread.start();
    worker->requestFrames(layersAt(0), false, 320, 180, 1, 0, 30);
    {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait_for(lock, std::chrono::seconds(10), [&] { return nextPublished; });
    }
    worker->stop(); thread.quit();
    const bool stopped = thread.wait(5000);
    std::lock_guard<std::mutex> lock(mutex);
    return stopped && queued.load() && firstPublished && nextPublished;
}

bool verifyPlaybackSingleSurvivesNewTick(const QString& mediaPath) {
    auto* worker = new editor::app::FrameDecodeWorker();
    QThread thread;
    worker->moveToThread(&thread);
    worker->setPlaying(true);
    std::atomic<bool> queued{false};
    std::mutex mutex;
    std::condition_variable changed;
    bool firstPublished=false, nextPublished=false;
    QObject::connect(&thread,&QThread::started,worker,&editor::app::FrameDecodeWorker::run);
    QObject::connect(&thread,&QThread::finished,worker,&QObject::deleteLater);
    QObject::connect(worker,&editor::app::FrameDecodeWorker::ramCacheUpdated,worker,[&](int,int) {
        if(!queued.exchange(true)) worker->requestFrame(mediaPath,
            editor::core::RationalTime::fromSeconds(8.0,editor::core::Rational(1,30)),false,320,180,1,8.0,30);
    },Qt::DirectConnection);
    QObject::connect(worker,&editor::app::FrameDecodeWorker::frameReady,worker,[&](const QImage& frame,quint64 gen,double time) {
        {
            std::lock_guard<std::mutex> lock(mutex);
            if(gen==1 && !frame.isNull()) {
                if(std::abs(time-7.9)<.001) firstPublished=true;
                if(std::abs(time-8.0)<.001) nextPublished=true;
            }
        }
        changed.notify_one();
        if(time>7.95) { worker->stop(); thread.quit(); }
    },Qt::DirectConnection);
    thread.start();
    worker->requestFrame(mediaPath,editor::core::RationalTime::fromSeconds(7.9,editor::core::Rational(1,30)),true,320,180,1,7.9,30);
    {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait_for(lock,std::chrono::seconds(10),[&]{return nextPublished;});
    }
    worker->stop(); thread.quit();
    const bool stopped=thread.wait(5000);
    std::lock_guard<std::mutex> lock(mutex);
    std::cout << "[SinglePlayback] first=" << firstPublished << " next=" << nextPublished << " queued=" << queued.load() << "\n";
    return stopped && queued.load() && firstPublished && nextPublished;
}

bool verifyLongGopSeekCanBeSuperseded(const QString& mediaPath, double& elapsedMs) {
    auto* worker = new editor::app::FrameDecodeWorker();
    QThread decodeThread;
    worker->moveToThread(&decodeThread);
    std::mutex resultMutex;
    std::condition_variable resultChanged;
    bool staleBatchPublished = false;
    bool latestBatchPublished = false;

    QObject::connect(&decodeThread, &QThread::started,
                     worker, &editor::app::FrameDecodeWorker::run);
    QObject::connect(&decodeThread, &QThread::finished,
                     worker, &QObject::deleteLater);
    QObject::connect(worker, &editor::app::FrameDecodeWorker::framesReady,
                     worker, [&](const QVariantMap&, quint64 generation, double) {
        {
            std::lock_guard<std::mutex> lock(resultMutex);
            if (generation == 1) staleBatchPublished = true;
            if (generation == 2) latestBatchPublished = true;
        }
        resultChanged.notify_one();
        if (generation == 2) {
            worker->stop();
            decodeThread.quit();
        }
    }, Qt::DirectConnection);

    const editor::app::FrameLayerRequest stale{
        QStringLiteral("long-gop-stale"), mediaPath,
        editor::core::RationalTime::fromSeconds(7.9, editor::core::Rational(1, 30)),
        30.0
    };
    const editor::app::FrameLayerRequest latest{
        QStringLiteral("long-gop-latest"), mediaPath,
        editor::core::RationalTime::fromSeconds(0.1, editor::core::Rational(1, 30)),
        30.0
    };

    decodeThread.start();
    const auto start = std::chrono::steady_clock::now();
    worker->requestFrames({stale}, true, 1280, 720, 1, 7.9, 30.0);
    std::thread supersedeRequest([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        worker->requestFrames({latest}, true, 1280, 720, 2, 0.1, 30.0);
    });

    {
        std::unique_lock<std::mutex> lock(resultMutex);
        resultChanged.wait_for(lock, std::chrono::seconds(15), [&] {
            return latestBatchPublished;
        });
    }
    supersedeRequest.join();
    elapsedMs = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    worker->stop();
    decodeThread.quit();
    const bool stopped = decodeThread.wait(5000);

    std::lock_guard<std::mutex> lock(resultMutex);
     
     
    return stopped && latestBatchPublished && !staleBatchPublished && elapsedMs < 1000.0;
}

bool verifyLongGopSeekBuildsScrubCache(const QString& mediaPath) {
    auto* worker = new editor::app::FrameDecodeWorker();
    QThread decodeThread;
    worker->moveToThread(&decodeThread);
    std::mutex resultMutex;
    std::condition_variable resultChanged;
    bool delivered = false;

    QObject::connect(&decodeThread, &QThread::started,
                     worker, &editor::app::FrameDecodeWorker::run);
    QObject::connect(&decodeThread, &QThread::finished,
                     worker, &QObject::deleteLater);
    QObject::connect(worker, &editor::app::FrameDecodeWorker::framesReady,
                     worker, [&](const QVariantMap& frames, quint64 generation, double) {
        if (generation != 1) return;
        const QImage frame = frames.value(QStringLiteral("scrub-cache")).value<QImage>();
        {
            std::lock_guard<std::mutex> lock(resultMutex);
            delivered = !frame.isNull();
        }
        resultChanged.notify_one();
    }, Qt::DirectConnection);

    const editor::app::FrameLayerRequest request{
        QStringLiteral("scrub-cache"), mediaPath,
        editor::core::RationalTime::fromSeconds(7.9, editor::core::Rational(1, 30)),
        30.0
    };
    decodeThread.start();
    worker->requestFrames({request}, true, 320, 180, 1, 7.9, 30.0);
    {
        std::unique_lock<std::mutex> lock(resultMutex);
        resultChanged.wait_for(lock, std::chrono::seconds(20), [&] { return delivered; });
    }

    QImage nearbyFrame;
    bool nearbyIsExact = true;
    const bool foundNearby = worker->tryGetNearestCachedFrame(
        mediaPath, editor::core::RationalTime::fromSeconds(7.8, editor::core::Rational(1, 30)),
        320, 180, 0.14, nearbyFrame, nearbyIsExact);
    QImage targetFrame;
    bool targetIsExact = false;
    const bool foundTarget = worker->tryGetNearestCachedFrame(
        mediaPath, editor::core::RationalTime::fromSeconds(7.9, editor::core::Rational(1, 30)),
        320, 180, 0.0, targetFrame, targetIsExact);

    worker->stop();
    decodeThread.quit();
    const bool stopped = decodeThread.wait(5000);
    return stopped && delivered && foundNearby && !nearbyFrame.isNull() && !nearbyIsExact
        && foundTarget && targetIsExact && !targetFrame.isNull();
}

bool verifyLongGopScrubPreviewUpdatesImmediately(const QString& mediaPath, double& immediateMs) {
    editor::app::VideoFrameProvider frameProvider;
    std::vector<QImage> frames;
    editor::app::ProjectViewModel vm(&frameProvider);
    QObject::connect(&vm, &editor::app::ProjectViewModel::frameUpdated, &vm,
                     [&](const QImage& frame) { frames.push_back(frame); });

    vm.importMedia(mediaPath);
    if (vm.assets().isEmpty()) return false;
    const QString assetId = vm.assets().first().toMap().value(QStringLiteral("id")).toString();
    vm.addClip(assetId, 0, 0.0);

    auto waitForFrameCount = [&](size_t desiredCount) {
        if (frames.size() >= desiredCount) return true;
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&vm, &editor::app::ProjectViewModel::frameUpdated, &loop,
                         [&] { if (frames.size() >= desiredCount) loop.quit(); });
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        timeout.start(15000);
        loop.exec();
        return frames.size() >= desiredCount;
    };

    const size_t firstSeekBaseline = frames.size();
    vm.seek(7.9);
    if (!waitForFrameCount(firstSeekBaseline + 1) || frames[firstSeekBaseline].isNull()) return false;

    const size_t frameCountBeforeScrub = frames.size();
    const auto scrubStart = std::chrono::steady_clock::now();
    vm.seek(7.8);
    immediateMs = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - scrubStart).count();
    const bool showedCachedFrameSynchronously = frames.size() > frameCountBeforeScrub
        && !frames[frameCountBeforeScrub].isNull();
    const bool exactFrameArrived = waitForFrameCount(frameCountBeforeScrub + 2);
    return showedCachedFrameSynchronously && exactFrameArrived && immediateMs < 200.0;
}

bool verifyLongGopPlaybackCatchUpIsSequential(const QString& mediaPath, double& catchUpMs) {
    auto* worker = new editor::app::FrameDecodeWorker();
    QThread decodeThread;
    worker->moveToThread(&decodeThread);
    std::mutex resultMutex;
    std::condition_variable resultChanged;
    bool startFrameReady = false;
    bool targetFrameReady = false;

    QObject::connect(&decodeThread, &QThread::started,
                     worker, &editor::app::FrameDecodeWorker::run);
    QObject::connect(&decodeThread, &QThread::finished,
                     worker, &QObject::deleteLater);
    QObject::connect(worker, &editor::app::FrameDecodeWorker::framesReady,
                     worker, [&](const QVariantMap& frames, quint64 generation, double) {
        const QImage frame = frames.value(QStringLiteral("playback-catch-up")).value<QImage>();
        {
            std::lock_guard<std::mutex> lock(resultMutex);
            if (generation == 1) startFrameReady = !frame.isNull();
            if (generation == 2) targetFrameReady = !frame.isNull();
        }
        resultChanged.notify_one();
    }, Qt::DirectConnection);

    const editor::app::FrameLayerRequest atStart{
        QStringLiteral("playback-catch-up"), mediaPath,
        editor::core::RationalTime::fromSeconds(6.0, editor::core::Rational(1, 30)),
        30.0
    };
    const editor::app::FrameLayerRequest catchUpTarget{
        QStringLiteral("playback-catch-up"), mediaPath,
        editor::core::RationalTime::fromSeconds(7.0, editor::core::Rational(1, 30)),
        30.0
    };

    decodeThread.start();
    worker->requestFrames({atStart}, true, 320, 180, 1, 6.0, 30.0);
    {
        std::unique_lock<std::mutex> lock(resultMutex);
        resultChanged.wait_for(lock, std::chrono::seconds(15), [&] { return startFrameReady; });
    }

    if (startFrameReady) {
        worker->setPlaying(true);
        const auto catchUpStart = std::chrono::steady_clock::now();
        worker->requestFrames({catchUpTarget}, false, 320, 180, 2, 7.0, 30.0);
        {
            std::unique_lock<std::mutex> lock(resultMutex);
            resultChanged.wait_for(lock, std::chrono::seconds(10), [&] { return targetFrameReady; });
        }
        catchUpMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - catchUpStart).count();
    }

    worker->stop();
    decodeThread.quit();
    const bool stopped = decodeThread.wait(5000);
    return stopped && startFrameReady && targetFrameReady && catchUpMs < 850.0;
}

}  

template <typename StartExport>
bool waitForExport(editor::app::ProjectViewModel& vm, StartExport startExport, QString& message) {
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    bool finished = false;
    bool succeeded = false;
    QObject::connect(&vm, &editor::app::ProjectViewModel::exportFinished, &loop,
                     [&](bool success, const QString& resultMessage) {
        finished = true;
        succeeded = success;
        message = resultMessage;
        loop.quit();
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start(30000);
    startExport();
    if (!finished) loop.exec();
    timeout.stop();
    return finished && succeeded;
}

template <typename StartExport>
bool waitForCanceledExport(editor::app::ProjectViewModel& vm,
                           StartExport startExport,
                           QString& message) {
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    bool finished = false;
    bool succeeded = true;
    bool canceledAfterProgress = false;
    QObject::connect(&vm, &editor::app::ProjectViewModel::exportProgressChanged, &loop, [&] {
        if (!canceledAfterProgress && vm.isExporting() && vm.exportProgress() > 0.0) {
            canceledAfterProgress = true;
            vm.cancelExport();
        }
    });
    QObject::connect(&vm, &editor::app::ProjectViewModel::exportFinished, &loop,
                     [&](bool success, const QString& resultMessage) {
        finished = true;
        succeeded = success;
        message = resultMessage;
        loop.quit();
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start(30000);
    startExport();
    if (!finished) loop.exec();
    timeout.stop();
    return finished && !succeeded && canceledAfterProgress && !vm.isExporting()
        && message.contains(QStringLiteral("cancel"), Qt::CaseInsensitive);
}

int main(int argc, char* argv[]) {
    const bool crashAfterAutosave = argc > 1
        && QString::fromLocal8Bit(argv[1]) == QStringLiteral("--crash-after-unsaved-autosave");
    std::unique_ptr<QTemporaryDir> settingsDirectory;
    if (!crashAfterAutosave) {
        settingsDirectory = std::make_unique<QTemporaryDir>();
        if (!settingsDirectory->isValid()) return 1;
    }
    QString settingsRoot = QString::fromLocal8Bit(qgetenv("EDITOR_TEST_SETTINGS_DIR"));
    if (settingsRoot.isEmpty()) {
        if (crashAfterAutosave) return 1;
        settingsRoot = settingsDirectory->path();
        qputenv("EDITOR_TEST_SETTINGS_DIR", settingsRoot.toLocal8Bit());
    }
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsRoot);
    QStandardPaths::setTestModeEnabled(true);
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Editor"));
    app.setOrganizationName(QStringLiteral("Editor"));

    if (crashAfterAutosave) {
        editor::app::ProjectViewModel interruptedSession;
        interruptedSession.addTextClip(QStringLiteral("unsaved recovery draft"), 3.0);
        if (!QMetaObject::invokeMethod(&interruptedSession, "performAutosave", Qt::DirectConnection)) {
            std::_Exit(2);
        }
        const QString autosavePath = QDir(settingsRoot)
            .filePath(QStringLiteral("editor_unsaved.editorproj.autosave.editorproj"));
        std::_Exit(QFileInfo::exists(autosavePath) ? 0 : 3);
    }
    std::cout << "[TestProjectViewModel] Iniciando validacao de integracao do ViewModel...\n";

    auto* frameProvider = new editor::app::VideoFrameProvider();
    editor::app::ProjectViewModel vm(frameProvider);

    assert(vm.projectName() == "Novo Projeto");
    assert(vm.assets().isEmpty());
    assert(!vm.tracks().isEmpty());
    assert(vm.canUndo() == false);
    assert(vm.canRedo() == false);
    assert(vm.isPlaying() == false);
    assert(vm.hasSavedProjectPath() == false);
    assert(vm.hasUnsavedChanges() == false);
    std::cout << "[TestProjectViewModel] Estado inicial: OK\n";

    verifyAutosaveRecoveryFlows();

    const fs::path emptyExportOut = fs::temp_directory_path() /
        ("vm_empty_export_test_" + QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString() + ".mp4");
    const fs::path emptyExportPart = emptyExportOut.string() + ".part.mp4";
    QString emptyExportMessage;
    const bool emptyExportSucceeded = waitForExport(vm, [&] {
        vm.startExportWithOptions(QString::fromStdString(emptyExportOut.string()), 640, 360, 30, 2,
                                  "h264", "software");
    }, emptyExportMessage);
    if (emptyExportSucceeded
        || !emptyExportMessage.contains(QStringLiteral("sem conteúdo"), Qt::CaseInsensitive)) {
        std::cerr << "[TestProjectViewModel] Empty export result: succeeded="
                  << emptyExportSucceeded << ", isExporting=" << vm.isExporting()
                  << ", status=" << emptyExportMessage.toStdString() << '\n';
    }
    assert(!emptyExportSucceeded);
    assert(emptyExportMessage.contains(QStringLiteral("sem conteúdo"), Qt::CaseInsensitive));
    assert(!vm.isExporting());
    assert(!fs::exists(emptyExportOut));
    assert(!fs::exists(emptyExportPart));
    std::cout << "[TestProjectViewModel] Projeto vazio encerra o encoder e remove o temporário antes do sinal: OK\n";

    const fs::path testVideo = test_support::ensureVideoFixture();
    if (testVideo.empty()) {
        std::cerr << "[TestProjectViewModel] Não foi possível criar a mídia de teste.\n";
        return 1;
    }
    assert(verifyLatestLayerBatchWins(QString::fromStdString(testVideo.string())));
    std::cout << "[TestProjectViewModel] Preview cancels stale multi-layer decode batches: OK\n";
    assert(verifyPlaybackBatchSurvivesNewTick(QString::fromStdString(testVideo.string())));
    std::cout << "[TestProjectViewModel] Playback publishes a complete layer batch despite newer ticks: OK\n";
    assert(verifyPlaybackSingleSurvivesNewTick(QString::fromStdString(testVideo.string())));
    const QByteArray longGopPath = qgetenv("EDITOR_TEST_LONG_GOP_MEDIA");
    if (!longGopPath.isEmpty()) {
        double supersededSeekMs = 0.0;
        assert(verifyLongGopSeekCanBeSuperseded(QString::fromLocal8Bit(longGopPath), supersededSeekMs));
        std::cout << "[TestProjectViewModel] Superseded 4K long-GOP seek delivered the latest frame in "
                  << supersededSeekMs << " ms: OK\n";
        assert(verifyLongGopSeekBuildsScrubCache(QString::fromLocal8Bit(longGopPath)));
        std::cout << "[TestProjectViewModel] 4K long-GOP seek populated exact and nearby scrub-cache frames: OK\n";
        double immediateScrubMs = 0.0;
        assert(verifyLongGopScrubPreviewUpdatesImmediately(QString::fromLocal8Bit(longGopPath), immediateScrubMs));
        std::cout << "[TestProjectViewModel] ProjectViewModel showed a nearby cached scrub frame in "
                  << immediateScrubMs << " ms, then delivered the exact frame: OK\n";
        double catchUpMs = 0.0;
        assert(verifyLongGopPlaybackCatchUpIsSequential(QString::fromLocal8Bit(longGopPath), catchUpMs));
        std::cout << "[TestProjectViewModel] Playback advanced from 6.0 s to 7.0 s without a long-GOP re-seek in "
                  << catchUpMs << " ms: OK\n";
    }
    {
        editor::app::ProjectViewModel previewVm;
        previewVm.applyProjectSettings(640, 480, 30, 2, false);
        previewVm.importMedia(QString::fromStdString(testVideo.string()));
        assert(!previewVm.assets().isEmpty());
        const QString previewAsset = previewVm.assets().first().toMap().value("id").toString();
        QImage previewFrame;
        QObject::connect(&previewVm, &editor::app::ProjectViewModel::frameUpdated, &previewVm,
                         [&](const QImage& frame) { previewFrame = frame; });
        previewVm.addClip(previewAsset, 0, 0.0);
        for (int layers = 1; layers <= 2; ++layers) {
            if (layers == 2) {
                previewVm.addVideoTrack();
                previewVm.addClip(previewAsset, 0, 0.0);
            }
            for (const QString quality : {QString("full"), QString("half"), QString("quarter")}) {
                const int divisor = quality == "full" ? 1 : (quality == "half" ? 2 : 4);
                previewFrame = QImage();
                previewVm.setPreviewQuality(quality);
                previewVm.seek(0.5);
                QElapsedTimer timer;
                timer.start();
                while (previewFrame.isNull() && timer.elapsed() < 5000) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
                    QThread::msleep(2);
                }
                assert(previewFrame.size() == QSize(640 / divisor, 480 / divisor));
            }
        }
    }
    std::cout << "[TestProjectViewModel] Single and multi-layer preview canvases and quality: OK\n";
    vm.importMedia(QString::fromStdString(testVideo.string()));
    assert(!vm.assets().isEmpty());
    assert(vm.hasUnsavedChanges());
    std::cout << "[TestProjectViewModel] Importacao de midia: OK (Assets: " << vm.assets().size() << ")\n";

    const QString waveformFixture = createWaveformFixture();
    assert(!waveformFixture.isEmpty());
    {
        QTemporaryDir releaseDirectory;
        assert(releaseDirectory.isValid());
        const QString imagePath = releaseDirectory.filePath("red.png");
        const QString projectPath = releaseDirectory.filePath("effects.editorproj");
        const QString outputPath = releaseDirectory.filePath("effects-audio.mp4");
        QImage source(320, 240, QImage::Format_RGBA8888);
        source.fill(Qt::red);
        assert(source.save(imagePath));
        editor::app::ProjectViewModel releaseVm;
        releaseVm.applyProjectSettings(320, 240, 30, 2, false);
        releaseVm.importMedia(imagePath);
        releaseVm.addClip(releaseVm.assets().last().toMap().value("id").toString(), 0, 0.0);
        const QString videoId = releaseVm.selectedClipId();
        releaseVm.trimClipEnd(videoId, 1.8);
        releaseVm.updateClipProperty(videoId, "effectPreset", 3);
        releaseVm.updateClipProperty(videoId, "vignette", 0.5);
        releaseVm.updateClipProperty(videoId, "zoomEnd", 1.2);
        releaseVm.importMedia(waveformFixture);
        releaseVm.addClip(releaseVm.assets().last().toMap().value("id").toString(), 1, 0.0);
        releaseVm.trimClipEnd(releaseVm.selectedClipId(), 1.8);
        releaseVm.saveProject(projectPath);
        releaseVm.newProject();
        releaseVm.loadProject(projectPath);
        QString message;
        assert(waitForExport(releaseVm, [&] {
            releaseVm.startExportWithOptions(outputPath, 320, 240, 30, 2, "h264", "software");
        }, message));
        const fs::path output(outputPath.toStdU16String());
        editor::media::MediaProbe probe;
        const auto info = probe.probe(output);
        assert(info.isOk() && info.value().hasVideo() && info.value().hasAudio());
        assert(std::abs(info.value().durationSeconds - 1.8) < 0.15);
        editor::media::DecodeSession decoder;
        assert(decoder.open(output).isOk());
        std::vector<uint8_t> pixels;
        editor::core::RationalTime pts;
        const auto decoded = decoder.seekToExactFrame(
            editor::core::RationalTime::fromSeconds(0.5, editor::core::Rational(1, 30)),
            320, 240, pixels, pts);
        assert(decoded.isOk() && decoded.value());
        const size_t center = (120 * 320 + 160) * 4;
        assert(pixels[center] < 20 && pixels[center + 1] > 230 && pixels[center + 2] > 230);
        assert(pixels[1] < pixels[center + 1] - 20);
        {
            editor::app::ProjectViewModel paired;
            paired.importMedia(outputPath);
            paired.addClip(paired.assets().first().toMap().value("id").toString(),0,0);
            const QString primary=paired.selectedClipId();
            QStringList ids;
            for (const auto& tr : paired.tracks()) for(const auto& cv : tr.toMap().value("clips").toList())
                ids << cv.toMap().value("id").toString();
            assert(ids.size()==2);
            paired.beginFadeEdit(primary,true);
            paired.previewFadeEdit(.75);
            for(const auto& id : ids) {
                paired.selectClip(id);
                assert(std::abs(paired.selectedClipFadeIn()-.75)<.001);
            }
            paired.finishFadeEdit(true);
            for(const auto& id : ids) {
                paired.selectClip(id);
                assert(paired.selectedClipFadeIn()==0);
            }
        }
        {
            editor::app::ProjectViewModel cut;
            cut.importMedia(outputPath);
            cut.addClip(cut.assets().first().toMap().value("id").toString(),0,0);
            auto videoClips=[&] { return cut.tracks().first().toMap().value("clips").toList(); };
            cut.splitClipAtTime(videoClips().first().toMap().value("id").toString(),.2);
            cut.splitClipAtTime(videoClips().last().toMap().value("id").toString(),.4);
            cut.selectClip(videoClips().at(1).toMap().value("id").toString());
            cut.rippleDeleteSelectedClip();
            assert(videoClips().size()==2);
            const QString saved=QFileInfo(outputPath).dir().filePath("cut-audio.editorproj");
            cut.saveProject(saved);
            auto loaded=editor::timeline::Project::loadFromFile(fs::path(saved.toStdWString()));
            assert(loaded.isOk());
            const auto sources=editor::app::TimelineCompositor::collectAudioSources(loaded.value(),
                editor::core::RationalTime::fromSeconds(.25,editor::core::Rational(1,30)));
            assert(sources.size()==1 && std::abs(sources[0].sourceStartSec-.4)<.04);
            if(qEnvironmentVariableIsSet("EDITOR_TEST_ALLOW_AUDIO_OUTPUT")) {
                test_support::AudioLoopbackMeasurement afterCut; std::string error;
                cut.updateClipProperty(videoClips().first().toMap().value("id").toString(),"volume",0);
                cut.seek(0); cut.setPreviewVolume(.1);
                const auto status=test_support::captureAudioLoopback(std::chrono::milliseconds(1600),440.0,
                    [&] {cut.play();},afterCut,error);
                assert(status==test_support::AudioLoopbackStatus::Captured);
                assert(afterCut.toneAmplitude>.002f);
                cut.pause();
            }
            cut.seek(.25); cut.play();
            assert(cut.playbackBuffering()); cut.pause();
            QCoreApplication::processEvents();
            assert(!cut.isPlaying() && !cut.playbackBuffering());
        }
        const auto exportedAudio = editor::media::analyzeAudioWaveform(output, 18, 1.8);
        assert(exportedAudio.isOk());
        assert(exportedAudio.value()[2] > 0.1f);
        assert(exportedAudio.value()[15] < 0.02f);
        std::cout << "[TestProjectViewModel] Saved project export: decoded negative/vignette pixels, audio tone/silence and A/V duration: OK\n";
    }
    vm.importMedia(waveformFixture);
    const QVariantMap audioAssetMap = vm.assets().last().toMap();
    const QString audioAssetId = audioAssetMap.value("id").toString();
    assert(audioAssetMap.value("hasAudio").toBool());
    assert(waitForWaveform(vm, audioAssetId));
    const QVariantList audioPeaks = vm.audioWaveforms().value(audioAssetId).toList();
    assert(audioPeaks.size() == 8192);
    float audiblePeak = 0.0f;
    for (qsizetype i = 0; i < audioPeaks.size() / 2; ++i) {
        audiblePeak = std::max(audiblePeak, audioPeaks.at(i).toFloat());
    }
    assert(audiblePeak > 0.45f);
    for (qsizetype i = audioPeaks.size() * 3 / 4; i < audioPeaks.size(); ++i) {
        assert(audioPeaks.at(i).toFloat() < 0.01f);
    }
    vm.addClip(audioAssetId, 1, 0.0);
    const QVariantMap waveformClip = vm.tracks().at(1).toMap().value("clips").toList().first().toMap();
    assert(std::abs(waveformClip.value("assetDurationSeconds").toDouble() - 2.0) < 0.01);
    const QString audioClipId = waveformClip.value("id").toString();
    assert(vm.selectedClipId() == audioClipId);
    assert(!vm.selectedClipProps().value("hasVideo").toBool());
    assert(vm.selectedClipProps().value("hasAudio").toBool());
    vm.selectClip(audioClipId);
    assert(!vm.selectedClipProps().value("hasVideo").toBool());
    assert(vm.selectedClipProps().value("hasAudio").toBool());
    vm.updateClipProperty(audioClipId, "opacity", 0.25);
    vm.updateClipProperty(audioClipId, "speed", 2.0);
    assert(std::abs(vm.selectedClipProps().value("opacity").toDouble() - 1.0) < 0.01);
    assert(std::abs(vm.selectedClipProps().value("speed").toDouble() - 1.0) < 0.01);
    vm.updateClipProperty(audioClipId, "volume", 1.5);
    assert(std::abs(vm.selectedClipProps().value("volume").toDouble() - 1.5) < 0.01);
    std::cout << "[TestProjectViewModel] Waveform assincrona e dados do clipe de audio: OK\n";

    auto assetMap = vm.assets().first().toMap();
    QString assetId = assetMap["id"].toString();
    vm.addClip(assetId, 0, 0.0);
    assert(!vm.tracks().isEmpty());
    const QVariantMap insertedVideoClip = vm.tracks().first().toMap().value("clips").toList().first().toMap();
    assert(vm.selectedClipId() == insertedVideoClip.value("id").toString());
    assert(vm.selectedClipProps().value("hasVideo").toBool());
    std::cout << "[TestProjectViewModel] Insercao de clipe: OK\n";

    vm.seek(0.5);
    vm.splitAtPlayhead();
    std::cout << "[TestProjectViewModel] Split at playhead: OK\n";

    assert(vm.canUndo());
    vm.undo();
    std::cout << "[TestProjectViewModel] Undo acao: OK\n";
    assert(vm.canRedo());
    vm.redo();
    std::cout << "[TestProjectViewModel] Redo acao: OK\n";

    const fs::path outVideo = fs::temp_directory_path() /
        ("vm_export_test_" + QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString() + ".mp4");
    QString exportMessage;
    double lastLiveElapsed = 0.0;
    bool liveTimingConsistent = true;
    const auto liveTiming = QObject::connect(&vm, &editor::app::ProjectViewModel::exportProgressChanged, &vm, [&] {
        if (!vm.isExporting()) return;
        // Tempo decorrido ao vivo nunca regride; a estimativa é negativa (calculando) ou finita.
        liveTimingConsistent = liveTimingConsistent && vm.exportElapsedSeconds() + 1e-9 >= lastLiveElapsed
            && std::isfinite(vm.exportRemainingSeconds()) && vm.exportFramesPerSecond() >= 0.0;
        lastLiveElapsed = vm.exportElapsedSeconds();
    });
    const bool exportSucceeded = waitForExport(vm, [&] {
        vm.startExport(QString::fromStdString(outVideo.string()), 640, 360, 30, 2, false);
    }, exportMessage);
    QObject::disconnect(liveTiming);
    assert(exportSucceeded);
    assert(liveTimingConsistent);
    assert(vm.exportElapsedSeconds()>0.0);
    assert(vm.exportRemainingSeconds()==0.0);
    assert(QFileInfo(vm.exportedFilePath()).canonicalFilePath()
        == QFileInfo(QString::fromStdString(outVideo.string())).canonicalFilePath());
    assert(fs::exists(outVideo));
    assert(fs::file_size(outVideo) > 0);
    std::cout << "[TestProjectViewModel] Exportacao via ViewModel gerou " << fs::file_size(outVideo)
              << " bytes: OK (" << exportMessage.toStdString() << ")\n";
    std::error_code exportRemoveError;
    fs::remove(outVideo, exportRemoveError);

    const fs::path hevcOut = fs::temp_directory_path() /
        ("vm_hevc_export_test_" + QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString() + ".mp4");
    QString hevcExportMessage;
    const bool hevcExportSucceeded = waitForExport(vm, [&] {
        vm.startExportWithOptions(QString::fromStdString(hevcOut.string()), 640, 360, 30, 2,
                                  "hevc", "nvidia");
    }, hevcExportMessage);
    assert(hevcExportSucceeded);
    assert(fs::exists(hevcOut) && fs::file_size(hevcOut) > 0);
    editor::media::MediaProbe hevcProbe;
    const auto hevcInfo = hevcProbe.probe(hevcOut);
    assert(hevcInfo.isOk() && hevcInfo.value().hasVideo());
    assert(hevcInfo.value().primaryVideo()->codecName == "hevc");
    assert(hevcInfo.value().primaryVideo()->width == 640);
    assert(hevcInfo.value().primaryVideo()->height == 360);
    std::cout << "[TestProjectViewModel] Exportacao com opcoes HEVC/NVIDIA: OK ("
              << hevcExportMessage.toStdString() << ")\n";
    std::error_code hevcRemoveError;
    fs::remove(hevcOut, hevcRemoveError);

    const fs::path canceledOut = fs::temp_directory_path() /
        ("vm_export_cancel_test_" + QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString() + ".mp4");
    const fs::path canceledPart = canceledOut.string() + ".part.mp4";
    QString cancelMessage;
    const bool exportCanceled = waitForCanceledExport(vm, [&] {
        vm.startExportWithOptions(QString::fromStdString(canceledOut.string()), 640, 360, 30, 2,
                                  "h264", "software");
    }, cancelMessage);
    assert(exportCanceled);
    assert(vm.exportElapsedSeconds()>0.0);
    assert(vm.exportedFilePath().isEmpty());
    assert(!fs::exists(canceledOut));
    assert(!fs::exists(canceledPart));
    std::cout << "[TestProjectViewModel] Cancelamento apos progresso removeu os arquivos parciais: OK\n";

    QSettings defaultProjectSettings(QSettings::IniFormat, QSettings::UserScope,
                                    QStringLiteral("Editor"), QStringLiteral("Editor"));
    const std::array<QString, 4> defaultKeys = {
        "defaultWidth", "defaultHeight", "defaultFps", "defaultBitrate"
    };
    std::array<bool, 4> hadDefaultValue{};
    std::array<QVariant, 4> previousDefaultValue{};
    for (size_t i = 0; i < defaultKeys.size(); ++i) {
        hadDefaultValue[i] = defaultProjectSettings.contains(defaultKeys[i]);
        previousDefaultValue[i] = defaultProjectSettings.value(defaultKeys[i]);
    }
    vm.applyProjectSettings(3840, 2160, 59.94, 45, true);
    const bool defaultsSavedAsRequested =
        defaultProjectSettings.value("defaultWidth").toInt() == 3840
        && defaultProjectSettings.value("defaultHeight").toInt() == 2160
        && std::abs(defaultProjectSettings.value("defaultFps").toDouble() - 59.94) < 0.01
        && defaultProjectSettings.value("defaultBitrate").toInt() == 45;
    for (size_t i = 0; i < defaultKeys.size(); ++i) {
        if (hadDefaultValue[i]) defaultProjectSettings.setValue(defaultKeys[i], previousDefaultValue[i]);
        else defaultProjectSettings.remove(defaultKeys[i]);
    }
    defaultProjectSettings.sync();
    assert(defaultsSavedAsRequested);
    assert(vm.projectWidth() == 3840);
    assert(vm.projectHeight() == 2160);
    assert(vm.projectFps() > 59.9);
    assert(vm.projectBitrateMbps() == 45);
    std::cout << "[TestProjectViewModel] Configuracoes de projeto personalizadas: OK\n";

    vm.setPreviewQuality("half");
    assert(vm.previewQuality() == "half");
    vm.setPreviewQuality("quarter");
    assert(vm.previewQuality() == "quarter");
    vm.setPreviewQuality("invalid-quality");
    assert(vm.previewQuality() == "full");
    QSettings userSettings(QSettings::IniFormat, QSettings::UserScope,
                           QStringLiteral("Editor"), QStringLiteral("Editor"));
    const bool hadSavedRamCacheLimit = userSettings.contains("defaultRamCacheMb");
    const QVariant savedRamCacheLimit = userSettings.value("defaultRamCacheMb");
    vm.setRamCacheLimitMb(1024);
    assert(vm.ramCacheLimitMb() == 1024);
    vm.clearRamCache();
    assert(vm.ramCacheUsedMb() == 0);
    if (hadSavedRamCacheLimit) userSettings.setValue("defaultRamCacheMb", savedRamCacheLimit);
    else userSettings.remove("defaultRamCacheMb");
    userSettings.sync();
    std::cout << "[TestProjectViewModel] Qualidade de Preview e Dynamic RAM Cache: OK\n";

    vm.seek(4.0);
    vm.addTextClip("TESTE DE TITULO", 4.0);
    assert(vm.isSelectedClipText());
    assert(vm.selectedClipTextContent() == "TESTE DE TITULO");
    vm.setSelectedClipTextContent("NOVO TEXTO EDITADO");
    assert(vm.selectedClipTextContent() == "NOVO TEXTO EDITADO");
    vm.setSelectedClipTextFontSize(72);
    assert(vm.selectedClipTextFontSize() == 72);
    std::cout << "[TestProjectViewModel] Gerador de Texto: OK\n";

    {
        editor::app::ProjectViewModel textVm;
        textVm.addTextClip("DIRECT TEXT\nSECOND LINE", 4.0);
        textVm.seek(1.0);
        const QString id = textVm.selectedClipId();
        const auto initial = textVm.previewTextItems(1000, 800).last().toMap();
        assert(initial.value("width").toDouble() > 0);
        assert(initial.value("y").toDouble() > 100);
        int updates = 0;
        auto connection = QObject::connect(&textVm, &editor::app::ProjectViewModel::timelineChanged,
            [&] { ++updates; });
        assert(textVm.beginTextTransform(id));
        for (int i = 1; i <= 20; ++i) textVm.previewTextTransform(i * 5, i * 2, 1 + i * 0.025);
        assert(updates == 0);
        textVm.finishTextTransform();
        assert(updates == 1);
        const auto moved = textVm.previewTextItems(1000, 800).last().toMap();
        assert(std::abs(moved.value("width").toDouble() / initial.value("width").toDouble() - 1.5) < 0.001);
        const double centreDelta = moved.value("x").toDouble() + moved.value("width").toDouble() / 2
            - initial.value("x").toDouble() - initial.value("width").toDouble() / 2;
        assert(std::abs(centreDelta - 100 * moved.value("pixelsPerX").toDouble()) < 0.001);
        textVm.undo();
        assert(textVm.selectedClipProps().value("positionX").toDouble() == 0);
        assert(textVm.selectedClipProps().value("scale").toDouble() == 1);
        textVm.redo();
        assert(textVm.selectedClipProps().value("positionX").toDouble() == 100);
        assert(textVm.beginTextTransform(id));
        textVm.previewTextTransform(-250, 200, 2);
        textVm.finishTextTransform(true);
        assert(textVm.selectedClipProps().value("positionX").toDouble() == 100);
        textVm.previewTextTransform(0, 0, 1);
        assert(textVm.selectedClipProps().value("positionX").toDouble() == 100);
        QTemporaryDir textDir;
        const QString textPath = textDir.filePath("direct-text.editorproj");
        textVm.saveProject(textPath);
        textVm.loadProject(textPath);
        textVm.selectClip(id);
        assert(textVm.selectedClipProps().value("positionX").toDouble() == 100);
        assert(textVm.selectedClipProps().value("scale").toDouble() == 1.5);
        textVm.setPreviewQuality("quarter");
        textVm.seek(1);
        assert(!textVm.previewTextItems(1000, 800).isEmpty());
        textVm.seek(5);
        assert(textVm.previewTextItems(1000, 800).isEmpty());
        assert(!textVm.beginTextTransform(id));
        QObject::disconnect(connection);
    }

    vm.addTextClipAtTime("TITULO EM TEMPO", 3.0, 9.5);
    assert(vm.isSelectedClipText());
    const QString timedClipId = vm.selectedClipId();
    assert(!timedClipId.isEmpty());
    const auto clipStartOf = [](const editor::app::ProjectViewModel& viewModel,
                                const QString& clipIdText) -> double {
        const QVariantList trackList = viewModel.tracks();
        for (const auto& trackItem : trackList) {
            const QVariantList clips = trackItem.toMap().value("clips").toList();
            for (const auto& clipItem : clips) {
                if (clipItem.toMap().value("id").toString() == clipIdText) {
                    return clipItem.toMap().value("startSeconds").toDouble();
                }
            }
        }
        return -1.0;
    };
    assert(std::abs(clipStartOf(vm, timedClipId) - 9.5) <= 0.5 / vm.projectFps() + 1e-6);

    const QStringList fontFamilies = vm.availableFontFamilies();
    assert(!fontFamilies.isEmpty());
    const QString chosenFont = fontFamilies.at(fontFamilies.size() > 1 ? 1 : 0);
    vm.updateClipTextFontFamily(timedClipId, chosenFont);
    assert(vm.selectedClipTextFontFamily() == chosenFont);
    vm.updateClipTextFontFamily(timedClipId, "Fonte Inexistente QA");
    assert(vm.selectedClipTextFontFamily() == chosenFont);
    vm.setSelectedClipTextFontFamily(chosenFont);
    assert(vm.selectedClipTextFontFamily() == chosenFont);

    vm.updateClipTextColor(timedClipId, "FF5500");
    assert(vm.selectedClipProps().value("textColor").toString() == "#FF5500");
    vm.updateClipTextColor(timedClipId, "#GG1234");
    assert(vm.selectedClipProps().value("textColor").toString() == "#FF5500");

    vm.updateClipTextInAnimation(timedClipId, 2);
    assert(vm.selectedClipTextInAnimation() == 2);
    vm.updateClipTextInAnimation(timedClipId, -5);
    assert(vm.selectedClipTextInAnimation() == 0);
    vm.updateClipTextInAnimation(timedClipId, 2);
    assert(vm.selectedClipTextInAnimation() == 2);
    vm.setSelectedClipTextInAnimation(4);
    assert(vm.selectedClipTextInAnimation() == 4);
    vm.setSelectedClipTextInAnimation(2);
    vm.updateClipTextOutAnimation(timedClipId, 6);
    assert(vm.selectedClipTextOutAnimation() == 6);
    vm.setSelectedClipTextOutAnimation(6);
    assert(vm.selectedClipTextOutAnimation() == 6);
    vm.undo();
    assert(vm.selectedClipTextOutAnimation() == 0);
    vm.redo();
    assert(vm.selectedClipTextOutAnimation() == 6);
    std::cout << "[TestProjectViewModel] Texto: fonte, cor e animações via inspetor: OK\n";

    vm.setSelectedClipFadeIn(1.25);
    assert(std::abs(vm.selectedClipFadeIn() - 1.25) < 0.001);
    vm.setSelectedClipFadeOut(0.85);
    assert(std::abs(vm.selectedClipFadeOut() - 0.85) < 0.001);
    std::cout << "[TestProjectViewModel] Fade In / Fade Out Vegas: OK\n";
    int fadeModelUpdates = 0;
    auto fadeConnection = QObject::connect(&vm, &editor::app::ProjectViewModel::timelineChanged,
        [&] { ++fadeModelUpdates; });
    vm.beginFadeEdit(vm.selectedClipId(), true);
    for (double value : {0.2, 0.4, 0.8}) vm.previewFadeEdit(value);
    assert(std::abs(vm.selectedClipFadeIn() - 0.8) < 0.001);
    assert(fadeModelUpdates == 0);
    vm.finishFadeEdit(false);
    assert(fadeModelUpdates == 1);
    vm.undo();
    assert(std::abs(vm.selectedClipFadeIn() - 1.25) < 0.001);
    vm.redo();
    assert(std::abs(vm.selectedClipFadeIn() - 0.8) < 0.001);
    vm.beginFadeEdit(vm.selectedClipId(), false);
    vm.previewFadeEdit(2.0);
    vm.finishFadeEdit(true);
    assert(std::abs(vm.selectedClipFadeOut() - 0.85) < 0.001);
    QObject::disconnect(fadeConnection);


    auto snapNearEnd = vm.snapClipMove(4.2, 3.0, "candidateClip", 40.0);
    assert(snapNearEnd.value("snapped").toBool());
    assert(std::abs(snapNearEnd.value("snappedTime").toDouble() - 4.0) < 0.001);
    assert(std::abs(snapNearEnd.value("snapLine").toDouble() - 4.0) < 0.001);

    auto snapNearZero = vm.snapClipMove(0.2, 3.0, "candidateClip", 40.0);
    assert(snapNearZero.value("snapped").toBool());
    assert(std::abs(snapNearZero.value("snappedTime").toDouble() - 0.0) < 0.001);
    assert(std::abs(snapNearZero.value("snapLine").toDouble() - 0.0) < 0.001);

    auto snapFarAway = vm.snapClipMove(25.0, 3.0, "candidateClip", 40.0);
    assert(!snapFarAway.value("snapped").toBool());
    assert(std::abs(snapFarAway.value("snappedTime").toDouble() - 25.0) < 0.001);
    assert(snapFarAway.value("snapLine").toDouble() < 0.0);

    auto snapTrimL = vm.snapTrimLeft(0.2, 4.0, "otherClip", 40.0);
    assert(snapTrimL.value("snapped").toBool());
    assert(std::abs(snapTrimL.value("snappedTime").toDouble() - 0.0) < 0.001);

    auto snapTrimR = vm.snapTrimRight(4.2, 0.0, "otherClip", 40.0);
    assert(snapTrimR.value("snapped").toBool());
    assert(std::abs(snapTrimR.value("snappedTime").toDouble() - 4.0) < 0.001);

    auto snapPlay = vm.snapPlayhead(3.9, 40.0);
    assert(snapPlay.value("snapped").toBool());
    assert(std::abs(snapPlay.value("snappedTime").toDouble() - 4.0) < 0.001);

    const double notANumber = std::numeric_limits<double>::quiet_NaN();
    auto assertRejectedSnap = [](const QVariantMap& result, double expectedTime) {
        assert(!result.value("snapped").toBool());
        assert(result.value("snapLine").toDouble() < 0.0);
        const double snappedTime = result.value("snappedTime").toDouble();
        assert(std::isfinite(snappedTime));
        assert(std::abs(snappedTime - expectedTime) < 0.001);
    };
    assertRejectedSnap(vm.snapClipMove(notANumber, 3.0, "candidateClip", 40.0), 0.0);
    assertRejectedSnap(vm.snapClipMove(2.0, notANumber, "candidateClip", 40.0), 2.0);
    assertRejectedSnap(vm.snapTrimLeft(2.0, std::numeric_limits<double>::infinity(), "otherClip", 40.0), 2.0);
    assertRejectedSnap(vm.snapTrimRight(std::numeric_limits<double>::infinity(), 0.0, "otherClip", 40.0), 0.0);
    assertRejectedSnap(vm.snapPlayhead(2.0, notANumber), 2.0);
    std::cout << "[TestProjectViewModel] Magnetismo e Snapping Automatico (26px tactile): OK\n";

    fs::path projectPath = fs::temp_directory_path() /
        ("test_viewmodel_" + QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString() + ".editorproj");
    vm.saveProject(QString::fromStdString(projectPath.string()));
    assert(fs::exists(projectPath));
    assert(vm.hasSavedProjectPath());
    assert(!vm.hasUnsavedChanges());
    vm.saveCurrentProject();
    assert(fs::exists(projectPath));
    std::cout << "[TestProjectViewModel] Salvamento de projeto (.editorproj): OK\n";

    vm.newProject();
    assert(vm.assets().isEmpty());
    assert(!vm.hasSavedProjectPath());
    assert(!vm.hasUnsavedChanges());

    vm.loadProject(QString::fromStdString(projectPath.string()));
    assert(vm.hasSavedProjectPath());
    assert(!vm.hasUnsavedChanges());
    std::cout << "[TestProjectViewModel] Carregamento de projeto (.editorproj): OK\n";

    vm.selectClip(timedClipId);
    assert(vm.isSelectedClipText());
    assert(vm.selectedClipTextContent() == "TITULO EM TEMPO");
    assert(std::abs(clipStartOf(vm, timedClipId) - 9.5) < 0.001);
    assert(vm.selectedClipTextFontFamily() == chosenFont);
    assert(vm.selectedClipProps().value("textColor").toString() == "#FF5500");
    assert(vm.selectedClipTextInAnimation() == 2);
    assert(vm.selectedClipTextOutAnimation() == 6);
    std::cout << "[TestProjectViewModel] Persistência de fonte/cor/animações de texto: OK\n";
    std::error_code projectRemoveError;
    fs::remove(projectPath, projectRemoveError);

    vm.seek(0.0);
    assert(vm.currentPositionSeconds() == 0.0);
    vm.setPreviewVolume(0.05);
    if (qEnvironmentVariableIsSet("EDITOR_TEST_ALLOW_AUDIO_OUTPUT")) {
        test_support::AudioLoopbackMeasurement loopbackMeasurement;
        std::string loopbackError;
        vm.play();
        const double heldWhilePreparing=vm.currentPositionSeconds();
        QElapsedTimer prepare; prepare.start();
        while(vm.playbackBuffering() && prepare.elapsed()<15000) {
            assert(vm.currentPositionSeconds()==heldWhilePreparing);
            QCoreApplication::processEvents(QEventLoop::AllEvents,5); QThread::msleep(2);
        }
        assert(!vm.playbackBuffering() && vm.isPlaying());
        const double captureStartPosition=vm.currentPositionSeconds();
        const auto loopbackStatus = test_support::captureAudioLoopback(
            std::chrono::milliseconds(700), 440.0,
            [] {}, loopbackMeasurement, loopbackError);
        if (loopbackStatus == test_support::AudioLoopbackStatus::Captured) {
            assert(vm.isPlaying());
            assert(loopbackMeasurement.sampleRate > 0);
            assert(loopbackMeasurement.capturedFrames > 0);
            assert(loopbackMeasurement.toneAmplitude > 0.002f);
            assert(loopbackMeasurement.firstToneTimeSec >= 0.0);
            assert(loopbackMeasurement.firstToneTimeSec < 0.35);
            const double capturedPlaybackSeconds =
                static_cast<double>(loopbackMeasurement.capturedFrames) / loopbackMeasurement.sampleRate
                - loopbackMeasurement.firstToneTimeSec;
            const double playheadSeconds = vm.currentPositionSeconds();
            assert(playheadSeconds > 0.35);
            std::cerr << "[AV] head=" << playheadSeconds << " start=" << captureStartPosition << " captured=" << capturedPlaybackSeconds << " buffering=" << vm.playbackBuffering() << " ram=" << vm.ramCacheLimitMb() << std::endl;
            assert(std::abs((playheadSeconds-captureStartPosition) - capturedPlaybackSeconds) < 0.25);
            std::cout << "[TestProjectViewModel] WASAPI A/V preview: 440 Hz amplitude "
                      << loopbackMeasurement.toneAmplitude << ", onset "
                      << loopbackMeasurement.firstToneTimeSec << " s, loopback playback "
                      << capturedPlaybackSeconds << " s, playhead " << playheadSeconds << " s: OK\n";
        } else if (loopbackStatus == test_support::AudioLoopbackStatus::Failed) {
            std::cerr << "[TestProjectViewModel] WASAPI loopback failed: " << loopbackError << '\n';
            assert(false && "WASAPI loopback probe failed");
        } else {
            vm.setIsMuted(true);
            vm.play();
            assert(vm.isPlaying());
            for (int i = 0; i < 6; ++i) {
                QThread::msleep(35);
                QCoreApplication::processEvents();
            }
        }
    } else {
        vm.setIsMuted(true);
        vm.play();
        assert(vm.isPlaying());
        for (int i = 0; i < 6; ++i) {
            QThread::msleep(35);
            QCoreApplication::processEvents();
        }
    }
    QElapsedTimer playbackStarted;
    playbackStarted.start();
    while (vm.currentPositionSeconds() <= 0.05 && playbackStarted.elapsed() < 5000) {
        QThread::msleep(10);
        QCoreApplication::processEvents();
    }
    assert(vm.currentPositionSeconds() > 0.05);
    vm.pause();
    assert(!vm.isPlaying());
    double pausedPos = vm.currentPositionSeconds();
    vm.setIsMuted(false);
    QThread::msleep(40);
    QCoreApplication::processEvents();
    assert(vm.currentPositionSeconds() == pausedPos);
    std::cout << "[TestProjectViewModel] Reproducao continua na timeline (Play/Pause/Timecode): OK (Posicao: " << pausedPos << " s)\n";

     
    vm.newProject();
    vm.setProjectWidth(1280);
    assert(vm.hasUnsavedChanges());
    vm.setProjectHeight(720);
    vm.setProjectFps(59.94);
    vm.setProjectBitrateMbps(12);
    assert(vm.projectWidth() == 1280);
    assert(vm.projectHeight() == 720);
    assert(vm.projectFps() > 59.9 && vm.projectFps() < 60.0);
    assert(vm.projectBitrateMbps() == 12);
    const double acceptedFps = vm.projectFps();
    vm.setProjectFps(std::numeric_limits<double>::infinity());
    vm.setProjectFps(std::numeric_limits<double>::quiet_NaN());
    vm.setProjectFps(0.5);
    vm.setProjectFps(120.01);
    assert(std::abs(vm.projectFps() - acceptedFps) < 0.001);
    vm.setProjectFps(120.0);
    assert(vm.projectFps() == 120.0);
    vm.setProjectFps(1.0);
    assert(vm.projectFps() == 1.0);
    vm.applyProjectSettings(1280, 720, std::numeric_limits<double>::infinity(), 12, false);
    assert(vm.projectFps() == 30.0);
    vm.setProjectFps(59.94);

    auto writeDefaultSettings = [&](const std::array<QVariant, 4>& values) {
        for (size_t i = 0; i < defaultKeys.size(); ++i) {
            defaultProjectSettings.setValue(defaultKeys[i], values[i]);
        }
        defaultProjectSettings.sync();
    };
    auto restoreDefaultSettings = [&] {
        for (size_t i = 0; i < defaultKeys.size(); ++i) {
            if (hadDefaultValue[i]) {
                defaultProjectSettings.setValue(defaultKeys[i], previousDefaultValue[i]);
            } else {
                defaultProjectSettings.remove(defaultKeys[i]);
            }
        }
        defaultProjectSettings.sync();
    };

    writeDefaultSettings({QVariant(1920), QVariant(1080), QVariant(23.976), QVariant(48)});
    vm.loadDefaultProjectSettings();
    const int loadedDefaultWidth = vm.projectWidth();
    const int loadedDefaultHeight = vm.projectHeight();
    const double loadedDefaultFps = vm.projectFps();
    const int loadedDefaultBitrate = vm.projectBitrateMbps();
    const bool savedDefaultsLoaded = loadedDefaultWidth == 1920
        && loadedDefaultHeight == 1080
        && std::abs(loadedDefaultFps - 23.976) < 0.001
        && loadedDefaultBitrate == 48;
    const bool loadPreservedSettings = defaultProjectSettings.value("defaultWidth").toInt() == 1920
        && defaultProjectSettings.value("defaultHeight").toInt() == 1080
        && std::abs(defaultProjectSettings.value("defaultFps").toDouble() - 23.976) < 0.001
        && defaultProjectSettings.value("defaultBitrate").toInt() == 48;

    for (const QString& key : defaultKeys) defaultProjectSettings.remove(key);
    defaultProjectSettings.sync();
    vm.loadDefaultProjectSettings();
    const bool missingDefaultsUseFallbacks = vm.projectWidth() == 1920
        && vm.projectHeight() == 1080
        && vm.projectFps() == 60.0
        && vm.projectBitrateMbps() == 50;

    writeDefaultSettings({QVariant(100), QVariant(100), QVariant(0.0), QVariant(0)});
    vm.loadDefaultProjectSettings();
    const bool invalidDefaultsAreClamped = vm.projectWidth() == 320
        && vm.projectHeight() == 240
        && vm.projectFps() == 30.0
        && vm.projectBitrateMbps() == 1;
    restoreDefaultSettings();
    if (!savedDefaultsLoaded) {
        std::cerr << "[TestProjectViewModel] Loaded defaults: " << loadedDefaultWidth << 'x'
                  << loadedDefaultHeight << " @ " << loadedDefaultFps << " fps, "
                  << loadedDefaultBitrate << " Mbps; settings file: "
                  << defaultProjectSettings.fileName().toStdString() << '\n';
    }
    assert(savedDefaultsLoaded);
    assert(loadPreservedSettings);
    assert(missingDefaultsUseFallbacks);
    assert(invalidDefaultsAreClamped);

    vm.setPreviewVolume(0.35);
    assert(std::abs(vm.previewVolume() - 0.35) < 0.001);
    vm.setIsMuted(true);
    assert(vm.isMuted());
    vm.setIsMuted(false);
    assert(!vm.isMuted());
    const QString testVideoPath = QString::fromStdString(testVideo.string());
    assert(fs::equivalent(
        fs::path(vm.toLocalPath(QUrl::fromLocalFile(testVideoPath)).toStdU16String()), testVideo));

    const int videoTrack = vm.firstAvailableTrackIndex(true);
    const int audioTrack = vm.firstAvailableTrackIndex(false);
    assert(videoTrack >= 0 && audioTrack >= 0);
    const bool originalMute = vm.tracks().value(videoTrack).toMap().value("muted").toBool();
    vm.toggleTrackMute(videoTrack);
    assert(vm.tracks().value(videoTrack).toMap().value("muted").toBool() != originalMute);
    vm.toggleTrackMute(videoTrack);
    assert(vm.tracks().value(videoTrack).toMap().value("muted").toBool() == originalMute);
    vm.toggleTrackLock(videoTrack);
    assert(vm.tracks().value(videoTrack).toMap().value("locked").toBool());
    assert(vm.firstAvailableTrackIndex(true) == -1);
    vm.toggleTrackLock(videoTrack);
    assert(vm.firstAvailableTrackIndex(true) == videoTrack);

    const int existingTrackCount = vm.tracks().size();
    vm.toggleTrackMute(-1);
    vm.toggleTrackMute(existingTrackCount);
    vm.toggleTrackLock(-1);
    vm.toggleTrackLock(existingTrackCount);
    assert(vm.tracks().size() == existingTrackCount);
    assert(vm.tracks().value(videoTrack).toMap().value("muted").toBool() == originalMute);
    assert(!vm.tracks().value(videoTrack).toMap().value("locked").toBool());

    {
        editor::app::ProjectViewModel trackRemovalVm;
        while (trackRemovalVm.tracks().size() > 1) {
            trackRemovalVm.removeTrack(trackRemovalVm.tracks().size() - 1);
        }
        const QVariantList finalTrack = trackRemovalVm.tracks();
        assert(finalTrack.size() == 1);
        assert(finalTrack.first().toMap().value("type").toString() == "video");
        trackRemovalVm.removeTrack(-1);
        trackRemovalVm.removeTrack(1);
        trackRemovalVm.removeTrack(0);
        assert(trackRemovalVm.tracks().size() == 1);
        assert(trackRemovalVm.firstAvailableTrackIndex(false) == -1);
    }

    const int originalTrackCount = vm.tracks().size();
    vm.addVideoTrack();
    const int addedVideoTrack = 0;
    vm.addAudioTrack();
    const int addedAudioTrack = vm.tracks().size() - 1;
    assert(vm.tracks().size() == originalTrackCount + 2);
    assert(vm.tracks().value(addedVideoTrack).toMap().value("type").toString() == "video");
    assert(vm.tracks().value(addedAudioTrack).toMap().value("type").toString() == "audio");
    vm.removeTrack(addedAudioTrack);
    vm.removeTrack(addedVideoTrack);
    assert(vm.tracks().size() == originalTrackCount);

    vm.importMedia(testVideoPath);
    assert(vm.assets().size() == 1);
    const QString actionAssetId = vm.assets().first().toMap().value("id").toString();
    vm.addClip(actionAssetId, videoTrack, 0.0);
    auto clipsOnTrack = [&vm](int trackIndex) {
        return vm.tracks().value(trackIndex).toMap().value("clips").toList();
    };
    auto clipAt = [&clipsOnTrack](int trackIndex, int clipIndex) {
        return clipsOnTrack(trackIndex).value(clipIndex).toMap();
    };
    QString firstClipId = clipAt(videoTrack, 0).value("id").toString();
    vm.splitClipAtTime(firstClipId, 3.0);
    assert(clipsOnTrack(videoTrack).size() == 2);
    firstClipId = clipAt(videoTrack, 0).value("id").toString();
    QString secondClipId = clipAt(videoTrack, 1).value("id").toString();
    assert(std::abs(clipAt(videoTrack, 1).value("sourceInSeconds").toDouble() - 3.0) < 0.01);

    vm.moveClip(secondClipId, 6.0);
    assert(std::abs(clipAt(videoTrack, 1).value("startSeconds").toDouble() - 6.0) < 0.01);
    vm.trimClipStart(secondClipId, 6.5);
    assert(std::abs(clipAt(videoTrack, 1).value("startSeconds").toDouble() - 6.5) < 0.01);
    assert(std::abs(clipAt(videoTrack, 1).value("sourceInSeconds").toDouble() - 3.5) < 0.01);
    vm.trimClipEnd(secondClipId, 4.0);
    assert(std::abs(clipAt(videoTrack, 1).value("durationSeconds").toDouble() - 4.0) < 0.01);

    vm.selectClip(secondClipId);
    assert(vm.selectedClipProps().value("hasVideo").toBool());
    assert(!vm.selectedClipProps().value("hasAudio").toBool());
    vm.setClipFadeIn(secondClipId, 5.0);
    vm.setClipFadeOut(secondClipId, 1.25);
    assert(std::abs(vm.selectedClipProps().value("fadeIn").toDouble() - 4.0) < 0.01);
    assert(std::abs(vm.selectedClipProps().value("fadeOut").toDouble() - 1.25) < 0.01);
    vm.updateClipProperty(secondClipId, "opacity", 1.5);
    assert(std::abs(vm.selectedClipProps().value("opacity").toDouble() - 1.0) < 0.01);
    vm.updateClipProperty(secondClipId, "speed", 2.0);
    assert(std::abs(vm.selectedClipProps().value("speed").toDouble() - 2.0) < 0.01);
    assert(std::abs(clipAt(videoTrack, 1).value("durationSeconds").toDouble() - 2.0) < 0.01);
    for (const double speed : {2.0,0.5}) {
        vm.updateClipProperty(secondClipId,"speed",speed);
        vm.trimClipEnd(secondClipId,10000.0);
        const double expected=(vm.assets().first().toMap().value("duration").toDouble()-3.5)/speed;
        assert(std::abs(clipAt(videoTrack,1).value("durationSeconds").toDouble()-expected)<.04);
        vm.undo();
    }
    vm.updateClipProperty(secondClipId,"speed",2.0);
    vm.updateClipProperty(secondClipId, "volume", 3.0);
    assert(std::abs(vm.selectedClipProps().value("volume").toDouble() - 1.0) < 0.01);
    for (const auto& setting : std::vector<std::pair<QString, double>>{
             {"zoomStart", 1.2}, {"zoomEnd", 1.8}, {"zoomEasing", 0},
             {"effectPreset", 2}, {"vignette", .6}}) {
        const double original = vm.selectedClipProps().value(setting.first).toDouble();
        vm.updateClipProperty(secondClipId, setting.first, setting.second);
        assert(std::abs(vm.selectedClipProps().value(setting.first).toDouble() - setting.second) < 1e-9);
        vm.undo();
        assert(std::abs(vm.selectedClipProps().value(setting.first).toDouble() - original) < 1e-9);
        vm.redo();
        assert(std::abs(vm.selectedClipProps().value(setting.first).toDouble() - setting.second) < 1e-9);
        vm.undo();
    }
    vm.updateClipProperty(secondClipId, "positionX", 120.0);
    vm.updateClipProperty(secondClipId, "positionY", -64.0);
    vm.updateClipProperty(secondClipId, "scale", 1.5);
    vm.updateClipProperty(secondClipId, "rotationDegrees", 45.0);
    vm.updateClipProperty(secondClipId, "cropLeft", 0.2);
    vm.updateClipProperty(secondClipId, "cropTop", 0.05);
    vm.updateClipProperty(secondClipId, "cropRight", 0.1);
    vm.updateClipProperty(secondClipId, "cropBottom", 0.15);
    vm.updateClipProperty(secondClipId, "flipHorizontal", 1.0);
    vm.updateClipProperty(secondClipId, "flipVertical", 0.0);
    vm.updateClipProperty(secondClipId, "colorExposure", 1.5);
    vm.updateClipProperty(secondClipId, "colorContrast", 0.25);
    vm.updateClipProperty(secondClipId, "colorSaturation", -0.4);
    vm.updateClipProperty(secondClipId, "colorTemperature", 0.15);
    assert(std::abs(vm.selectedClipProps().value("positionX").toDouble() - 120.0) < 0.01);
    assert(std::abs(vm.selectedClipProps().value("positionY").toDouble() + 64.0) < 0.01);
    assert(std::abs(vm.selectedClipProps().value("scale").toDouble() - 1.5) < 0.01);
    assert(std::abs(vm.selectedClipProps().value("rotationDegrees").toDouble() - 45.0) < 0.01);
    assert(std::abs(vm.selectedClipProps().value("cropLeft").toDouble() - 0.2) < 0.01);
    assert(std::abs(vm.selectedClipProps().value("cropTop").toDouble() - 0.05) < 0.01);
    assert(std::abs(vm.selectedClipProps().value("cropRight").toDouble() - 0.1) < 0.01);
    assert(std::abs(vm.selectedClipProps().value("cropBottom").toDouble() - 0.15) < 0.01);
    assert(vm.selectedClipProps().value("flipHorizontal").toBool());
    assert(!vm.selectedClipProps().value("flipVertical").toBool());
    assert(std::abs(vm.selectedClipProps().value("colorExposure").toDouble() - 1.5) < 0.01);
    assert(std::abs(vm.selectedClipProps().value("colorContrast").toDouble() - 0.25) < 0.01);
    assert(std::abs(vm.selectedClipProps().value("colorSaturation").toDouble() + 0.4) < 0.01);
    assert(std::abs(vm.selectedClipProps().value("colorTemperature").toDouble() - 0.15) < 0.01);
    vm.updateClipProperty(secondClipId, "colorExposure", 3.0);
    assert(std::abs(vm.selectedClipProps().value("colorExposure").toDouble() - 2.0) < 0.01);
    vm.updateClipProperty(secondClipId, "colorExposure", 1.5);
    vm.updateClipProperty(secondClipId, "colorContrast", -2.0);
    assert(std::abs(vm.selectedClipProps().value("colorContrast").toDouble() + 1.0) < 0.01);
    vm.updateClipProperty(secondClipId, "colorContrast", 0.25);
    vm.updateClipProperty(secondClipId, "colorSaturation", 2.0);
    assert(std::abs(vm.selectedClipProps().value("colorSaturation").toDouble() - 1.0) < 0.01);
    vm.updateClipProperty(secondClipId, "colorSaturation", -0.4);
    vm.updateClipProperty(secondClipId, "colorTemperature", -2.0);
    assert(std::abs(vm.selectedClipProps().value("colorTemperature").toDouble() + 1.0) < 0.01);
    vm.updateClipProperty(secondClipId, "colorTemperature", 0.15);

    const double secondStart = clipAt(videoTrack, 1).value("startSeconds").toDouble();
    const double secondDuration = clipAt(videoTrack, 1).value("durationSeconds").toDouble();
    vm.duplicateSelectedClip();
    assert(clipsOnTrack(videoTrack).size() == 3);
    const QVariantMap duplicatedClip = clipAt(videoTrack, 2);
    const QString duplicatedClipId = duplicatedClip.value("id").toString();
    assert(!duplicatedClipId.isEmpty());
    assert(duplicatedClipId != secondClipId);
    assert(duplicatedClip.value("assetId").toString() == clipAt(videoTrack, 1).value("assetId").toString());
    assert(std::abs(duplicatedClip.value("startSeconds").toDouble() - (secondStart + secondDuration)) < 0.01);
    assert(std::abs(duplicatedClip.value("sourceInSeconds").toDouble() - 3.5) < 0.01);
    assert(std::abs(duplicatedClip.value("durationSeconds").toDouble() - secondDuration) < 0.01);
    assert(std::abs(duplicatedClip.value("speed").toDouble() - 2.0) < 0.01);
    vm.copySelectedClip();
    constexpr double pastePlayheadSeconds = 15.0;
    vm.seek(pastePlayheadSeconds);
    vm.pasteClipAtPlayhead();
    assert(clipsOnTrack(videoTrack).size() == 4);
    const QVariantMap pastedClip = clipAt(videoTrack, 3);
    const QString pastedClipId = pastedClip.value("id").toString();
    assert(!pastedClipId.isEmpty());
    assert(pastedClipId != duplicatedClipId);
    assert(vm.selectedClipId() == pastedClipId);
    assert(std::abs(pastedClip.value("startSeconds").toDouble() - pastePlayheadSeconds) < 0.01);
    assert(pastedClip.value("assetId").toString() == duplicatedClip.value("assetId").toString());
    assert(std::abs(pastedClip.value("sourceInSeconds").toDouble() - duplicatedClip.value("sourceInSeconds").toDouble()) < 0.01);
    assert(std::abs(pastedClip.value("durationSeconds").toDouble() - duplicatedClip.value("durationSeconds").toDouble()) < 0.01);
    assert(std::abs(pastedClip.value("speed").toDouble() - duplicatedClip.value("speed").toDouble()) < 0.01);
    vm.selectClip(firstClipId);
    vm.rippleDeleteSelectedClip();
    assert(clipsOnTrack(videoTrack).size() == 3);
    assert(std::abs(clipAt(videoTrack, 0).value("startSeconds").toDouble() - 3.5) < 0.01);
    assert(std::abs(clipAt(videoTrack, 1).value("startSeconds").toDouble() - (3.5 + secondDuration)) < 0.01);
    std::cout << "[TestProjectViewModel] Split, move, trim, fade, propriedades, duplicar, copiar/colar e ripple: OK\n";

    vm.seek(9.0);
    vm.addTextClip("API TEST", 2.0);
    assert(vm.isSelectedClipText());
    const QString textClipId = vm.selectedClipId();
    vm.updateClipText(textClipId, "API TEST EDITADO");
    vm.updateClipTextFontSize(textClipId, 64);
    assert(vm.selectedClipTextContent() == "API TEST EDITADO");
    assert(vm.selectedClipTextFontSize() == 64);
    vm.clearSelection();
    assert(vm.selectedClipId().isEmpty());

    const int frameFps = static_cast<int>(std::round(vm.projectFps()));
    vm.seek(3.0);
    vm.stepFrame(1);
    assert(std::abs(vm.currentPositionSeconds() - (3.0 + 1.0 / frameFps)) < 0.002);
    vm.stepFrame(-1);
    assert(std::abs(vm.currentPositionSeconds() - 3.0) < 0.002);
    {
        const auto relinkProject = std::filesystem::temp_directory_path() / "editor_relink_test.editorproj";
        editor::app::ProjectViewModel relinkVm;
        relinkVm.importMedia(testVideoPath);
        assert(relinkVm.assets().size() == 1);
        const QString relinkAssetId = relinkVm.assets().first().toMap().value("id").toString();
        const QString originalPath = relinkVm.assets().first().toMap().value("filePath").toString();
        relinkVm.addClip(relinkAssetId, relinkVm.firstAvailableTrackIndex(true), 0.0);
        relinkVm.saveProject(QString::fromStdWString(relinkProject.wstring()));
        QFile projectFile(QString::fromStdWString(relinkProject.wstring()));
        assert(projectFile.open(QIODevice::ReadOnly));
        QByteArray json = projectFile.readAll();
        projectFile.close();
        const QByteArray escapedPath = QJsonDocument(QJsonArray{originalPath})
            .toJson(QJsonDocument::Compact).mid(2).chopped(2);
        assert(json.contains(escapedPath));
        json.replace(escapedPath, QByteArray("C:/caminho/que/nao/existe/video.mp4"));
        assert(projectFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        projectFile.write(json);
        projectFile.close();
        relinkVm.loadProject(QString::fromStdWString(relinkProject.wstring()));
        assert(relinkVm.assets().first().toMap().value("missing").toBool());
        assert(relinkVm.relinkAsset(relinkAssetId, testVideoPath));
        assert(!relinkVm.assets().first().toMap().value("missing").toBool());
        assert(relinkVm.assets().first().toMap().value("id").toString() == relinkAssetId);
        std::error_code relinkError;
        std::filesystem::remove(relinkProject, relinkError);
    }
    {
        editor::app::ProjectViewModel gestureVm;
        gestureVm.addTextClip("GESTO", 3.0);
        const QString gestureClip = gestureVm.selectedClipId();
        gestureVm.beginPropertyGesture();
        for (double value : {0.9, 0.7, 0.5}) gestureVm.updateClipProperty(gestureClip, "opacity", value);
        gestureVm.endPropertyGesture();
        assert(std::abs(gestureVm.selectedClipProps().value("opacity").toDouble() - 0.5) < 1e-9);
        gestureVm.undo();
        assert(std::abs(gestureVm.selectedClipProps().value("opacity").toDouble() - 1.0) < 1e-9);
        gestureVm.beginPropertyGesture();
        gestureVm.endPropertyGesture();
        assert(gestureVm.canUndo());
    }
    {
        editor::app::ProjectViewModel libraryVm;
        libraryVm.importMedia(testVideoPath);
        const QString assetId = libraryVm.assets().first().toMap().value("id").toString();
        libraryVm.addClip(assetId, libraryVm.firstAvailableTrackIndex(true), 0.0);
        const QString clipId = libraryVm.selectedClipId();
        assert(!libraryVm.removeAsset(assetId));
        libraryVm.deleteSelectedClip();
        assert(libraryVm.selectedClipId().isEmpty());
        libraryVm.undo();
        assert(libraryVm.selectedClipId() == clipId);
        libraryVm.deleteSelectedClip();
        assert(libraryVm.removeAsset(assetId));
        assert(libraryVm.assets().isEmpty());
        libraryVm.undo();
        assert(libraryVm.assets().size() == 1);
    }
    {
        editor::app::ProjectViewModel cleanVm;
        const QString cleanPath = QString::fromStdWString(
            (std::filesystem::temp_directory_path() / "editor_clean_state_test.editorproj").wstring());
        cleanVm.addTextClip("A", 2.0);
        cleanVm.saveProject(cleanPath);
        assert(!cleanVm.hasUnsavedChanges());
        cleanVm.addTextClip("B", 2.0);
        assert(cleanVm.hasUnsavedChanges());
        cleanVm.undo();
        assert(!cleanVm.hasUnsavedChanges());
        cleanVm.redo();
        assert(cleanVm.hasUnsavedChanges());
        cleanVm.undo();
        cleanVm.setProjectBitrateMbps(cleanVm.projectBitrateMbps() + 1);
        assert(cleanVm.hasUnsavedChanges());
        std::error_code cleanError;
        std::filesystem::remove(std::filesystem::path(cleanPath.toStdWString()), cleanError);
    }
    {
        const double before = vm.currentPositionSeconds();
        vm.resetPreviewDevice();
        assert(std::abs(vm.currentPositionSeconds() - before) < 1e-9);
    }
    vm.togglePlay();
    assert(vm.isPlaying());
    vm.togglePlay();
    assert(!vm.isPlaying());
    vm.cancelExport();
    assert(!vm.isExporting());

    std::cout << "[TestProjectViewModel] Todos os testes de integracao passaram com sucesso!\n";
    return 0;
}
