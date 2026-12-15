// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

 
 
 
 
 
 

#include <iostream>
#include <filesystem>
#include <vector>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <algorithm>
#include <atomic>
#include <memory>
#include <thread>

#include <QGuiApplication>
#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>

#include "ProjectViewModel.h"
#include "VideoFrameProvider.h"
#include "export/ExportPipeline.h"
#include "media/MediaProbe.h"
#include "media/DecodeSession.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#pragma comment(lib, "winmm.lib")
#endif

namespace fs = std::filesystem;
using namespace editor;

namespace {

constexpr int BENCH_W = 1280;
constexpr int BENCH_H = 720;
constexpr int BENCH_FPS = 60;
constexpr int BENCH_FRAMES = 180;  

void fillNoise(uint8_t* rgba, int w, int h, uint32_t seed) {
    uint32_t s = seed | 1u;
    const int n = w * h;
    for (int i = 0; i < n; ++i) {
        s = s * 1664525u + 1013904223u;
        rgba[i * 4 + 0] = static_cast<uint8_t>(s >> 16);
        rgba[i * 4 + 1] = static_cast<uint8_t>(s >> 8);
        rgba[i * 4 + 2] = static_cast<uint8_t>(s);
        rgba[i * 4 + 3] = 255;
    }
}

fs::path ensureBenchMedia() {
    fs::path out = fs::temp_directory_path() / "preview_bench_720p60.mp4";
    std::error_code ec;
    if (fs::exists(out, ec) && fs::file_size(out, ec) > 4096) {
        return out;
    }

    std::cout << "[Bench] Gerando midia sintetica 720p60 ("
              << BENCH_FRAMES << " frames)...\n";

    exporter::ExportSettings s;
    s.outputPath = out.string();
    s.width = BENCH_W;
    s.height = BENCH_H;
    s.fps = core::Rational(BENCH_FPS, 1);
    s.bitrateMbps = 20;
    s.videoCodec = "h264";
    s.encoderPreference = "auto";
    s.enableAudio = true;
    s.sampleRate = 48000;

    exporter::ExportPipeline pipeline;
    auto initRes = pipeline.initialize(s);
    if (!initRes.isOk()) {
        std::cerr << "[Bench] Falha ao inicializar encoder.\n";
        std::exit(2);
    }

    std::vector<uint8_t> rgba(static_cast<size_t>(BENCH_W) * BENCH_H * 4);
    const int samplesPerFrame = 48000 / BENCH_FPS;
    std::vector<int16_t> audio(static_cast<size_t>(samplesPerFrame) * 2);
    for (int f = 0; f < BENCH_FRAMES; ++f) {
        fillNoise(rgba.data(), BENCH_W, BENCH_H, static_cast<uint32_t>(f) * 2654435761u);
        pipeline.encodeVideoFrame(rgba.data(), BENCH_W, BENCH_H, f);
        for (int i = 0; i < samplesPerFrame; ++i) {
            int64_t n = static_cast<int64_t>(f) * samplesPerFrame + i;
            double t = static_cast<double>(n) / 48000.0;
            int16_t v = static_cast<int16_t>(std::sin(2.0 * 3.141592653589793 * 440.0 * t) * 12000.0);
            audio[i * 2] = v;
            audio[i * 2 + 1] = v;
        }
        pipeline.encodeAudioSamples(audio.data(), samplesPerFrame);
    }
    pipeline.finalize();
    std::cout << "[Bench] Midia gerada: " << out.string() << "\n";
    return out;
}

double decodeThroughputFps(const fs::path& file) {    media::DecodeSession dec;
    if (!dec.open(file).isOk()) return 0.0;
    std::vector<uint8_t> buf(static_cast<size_t>(BENCH_W) * BENCH_H * 4);
    core::RationalTime pts(core::RationalTime(0, core::Rational(1, BENCH_FPS)));
    int counted = 0;
    QElapsedTimer t;
    t.start();
    for (int i = 0; i < BENCH_FRAMES * 2 && counted < BENCH_FRAMES; ++i) {
        auto res = dec.readNextVideoFrameDirect(BENCH_W, BENCH_H, buf.data(),
                                                BENCH_W * 4, pts);
        if (!res.isOk() || !res.value()) break;
        ++counted;
    }
    double sec = static_cast<double>(t.elapsed()) / 1000.0;
    return (sec > 0.0 && counted > 0) ? (counted / sec) : 0.0;
}

#ifdef _WIN32
double rawTimerRate(int ms, int seconds) {
    HANDLE h = CreateWaitableTimerExW(nullptr, nullptr,
                                      CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                      TIMER_ALL_ACCESS);
    if (!h) h = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    if (!h) return 0.0;
    LARGE_INTEGER due;
    due.QuadPart = -10000LL * ms;
    SetWaitableTimer(h, &due, 0, nullptr, nullptr, FALSE);
    QElapsedTimer t;
    t.start();
    int n = 0;
    while (t.elapsed() < seconds * 1000) {
        if (WaitForSingleObject(h, 200) == WAIT_OBJECT_0) {
            ++n;
            due.QuadPart = -10000LL * ms;
            SetWaitableTimer(h, &due, 0, nullptr, nullptr, FALSE);
        }
    }
    CancelWaitableTimer(h);
    CloseHandle(h);
    return static_cast<double>(n) / seconds;
}
#endif

#ifdef _WIN32
 
 
 
double rawQueuedTickRate(QObject* ctx, int ms, int seconds) {
    struct TickProbeState {
        std::atomic<int> count{0};
        std::atomic<bool> scheduled{false};
    };
    const auto state = std::make_shared<TickProbeState>();
    std::atomic<bool> run{true};
    std::thread t([ctx, ms, &run, state]() {
        HANDLE h = CreateWaitableTimerExW(nullptr, nullptr,
                                          CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                          TIMER_ALL_ACCESS);
        if (!h) h = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        LARGE_INTEGER due;
        due.QuadPart = -10000LL * ms;
        SetWaitableTimer(h, &due, 0, nullptr, nullptr, FALSE);
        while (run.load()) {
            if (WaitForSingleObject(h, 100) != WAIT_OBJECT_0) continue;
            due.QuadPart = -10000LL * ms;
            SetWaitableTimer(h, &due, 0, nullptr, nullptr, FALSE);
            if (!state->scheduled.exchange(true)) {
                 
                 
                QMetaObject::invokeMethod(ctx, [state]() {
                    state->scheduled.store(false);
                    state->count.fetch_add(1);
                }, Qt::QueuedConnection);
            }
        }
        CancelWaitableTimer(h);
        CloseHandle(h);
    });

    QEventLoop loop;
    QTimer stopper;
    stopper.setSingleShot(true);
    QObject::connect(&stopper, &QTimer::timeout, &loop, &QEventLoop::quit);
    stopper.start(seconds * 1000);
    loop.exec();
    run.store(false);
    t.join();
    return static_cast<double>(state->count.load()) / seconds;
}
#endif

 
 
int stressPlayPauseSeek(editor::app::ProjectViewModel& vm, int cycles) {
    int ok = 0;
    for (int i = 0; i < cycles; ++i) {
        vm.seek((i % 5) * 0.3);
        QCoreApplication::processEvents();
        vm.play();
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 20) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
        }
        if (!vm.isPlaying()) break;
        vm.pause();
        QCoreApplication::processEvents();
        if (vm.isPlaying()) break;
        ++ok;
    }
    return ok;
}

struct PhaseResult {
    double ticksPerSec{0.0};
    double framesPerSec{0.0};
    double posRepeatPct{0.0};
    double posMeanDeltaMs{0.0};
    double posP95DeltaMs{0.0};
    double posMaxDeltaMs{0.0};
    double frameMaxGapMs{0.0};
    QSize firstFrameSize;
};

bool expectImmediateQualityFrame(editor::app::ProjectViewModel& vm,
                                 const QString& quality,
                                 const QSize& expectedSize,
                                 const char* label) {
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    bool receivedExpectedFrame = false;
    const auto connection = QObject::connect(
        &vm, &editor::app::ProjectViewModel::frameUpdated, &loop,
        [&](const QImage& frame) {
            if (!frame.isNull() && frame.size() == expectedSize) {
                receivedExpectedFrame = true;
                loop.quit();
            }
        });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);

    vm.setPreviewQuality(quality);
    if (!receivedExpectedFrame) {
        timeout.start(10000);
        loop.exec();
    }
    timeout.stop();
    QObject::disconnect(connection);

    if (!receivedExpectedFrame) {
        std::cerr << "[Bench] FALHA: trocar para " << label
                  << " nao atualizou o quadro parado para "
                  << expectedSize.width() << "x" << expectedSize.height() << ".\n";
    }
    return receivedExpectedFrame;
}

bool expectPlaybackQualityFrame(editor::app::ProjectViewModel& vm,
                                const QString& quality,
                                const QSize& expectedSize,
                                const char* label) {
    vm.pause();

    bool seekFrameReady = false;
    QEventLoop seekLoop;
    QTimer seekTimeout;
    seekTimeout.setSingleShot(true);
    const auto seekConnection = QObject::connect(
        &vm, &editor::app::ProjectViewModel::frameUpdated, &seekLoop,
        [&](const QImage& frame) {
            if (!frame.isNull()) {
                seekFrameReady = true;
                seekLoop.quit();
            }
        });
    QObject::connect(&seekTimeout, &QTimer::timeout, &seekLoop, &QEventLoop::quit);
    vm.seek(0.5);
    if (!seekFrameReady) {
        seekTimeout.start(10000);
        seekLoop.exec();
    }
    seekTimeout.stop();
    QObject::disconnect(seekConnection);
    if (!seekFrameReady) {
        std::cerr << "[Bench] FALHA: seek de preparo para trocar qualidade durante playback falhou.\n";
        return false;
    }

    bool playbackFrameReady = false;
    QEventLoop playbackLoop;
    QTimer playbackTimeout;
    playbackTimeout.setSingleShot(true);
    const auto playbackConnection = QObject::connect(
        &vm, &editor::app::ProjectViewModel::frameUpdated, &playbackLoop,
        [&](const QImage& frame) {
            if (!frame.isNull()) {
                playbackFrameReady = true;
                playbackLoop.quit();
            }
        });
    QObject::connect(&playbackTimeout, &QTimer::timeout, &playbackLoop, &QEventLoop::quit);
    vm.play();
    if (!playbackFrameReady) {
        playbackTimeout.start(10000);
        playbackLoop.exec();
    }
    playbackTimeout.stop();
    QObject::disconnect(playbackConnection);
    if (!playbackFrameReady) {
        vm.pause();
        std::cerr << "[Bench] FALHA: playback nao apresentou quadro antes da troca de qualidade.\n";
        return false;
    }

    bool receivedExpectedFrame = false;
    bool frameArrivedDuringPlayback = false;
    QEventLoop qualityLoop;
    QTimer qualityTimeout;
    qualityTimeout.setSingleShot(true);
    const auto qualityConnection = QObject::connect(
        &vm, &editor::app::ProjectViewModel::frameUpdated, &qualityLoop,
        [&](const QImage& frame) {
            if (!frame.isNull() && frame.size() == expectedSize) {
                receivedExpectedFrame = true;
                frameArrivedDuringPlayback = vm.isPlaying();
                qualityLoop.quit();
            }
        });
    QObject::connect(&qualityTimeout, &QTimer::timeout, &qualityLoop, &QEventLoop::quit);
    vm.setPreviewQuality(quality);
    if (!receivedExpectedFrame) {
        qualityTimeout.start(10000);
        qualityLoop.exec();
    }
    qualityTimeout.stop();
    QObject::disconnect(qualityConnection);
    vm.pause();

    if (!receivedExpectedFrame || !frameArrivedDuringPlayback) {
        std::cerr << "[Bench] FALHA: trocar para " << label
                  << " durante playback nao apresentou "
                  << expectedSize.width() << "x" << expectedSize.height()
                  << " mantendo a reproducao ativa.\n";
    }
    return receivedExpectedFrame && frameArrivedDuringPlayback;
}

PhaseResult runPhase(editor::app::ProjectViewModel& vm, const char* name, int seconds) {
    vm.pause();
    QImage warmupFrame;
    QEventLoop warmupLoop;
    const auto warmupConnection = QObject::connect(
        &vm, &editor::app::ProjectViewModel::frameUpdated, &warmupLoop,
        [&](const QImage& frame) {
            if (!frame.isNull()) {
                warmupFrame = frame;
                warmupLoop.quit();
            }
        });
    QTimer warmupTimeout;
    warmupTimeout.setSingleShot(true);
    QObject::connect(&warmupTimeout, &QTimer::timeout, &warmupLoop, &QEventLoop::quit);
    QElapsedTimer warmupWall;
    warmupWall.start();
    warmupTimeout.start(10000);
    vm.seek(0.0);
    if (warmupFrame.isNull()) warmupLoop.exec();
    warmupTimeout.stop();
    QObject::disconnect(warmupConnection);

    if (warmupFrame.isNull()) {
        std::cerr << "[Bench] FALHA: primeiro frame de preparo nao chegou para " << name << ".\n";
        return {};
    }
    QSize expectedWarmupSize(BENCH_W, BENCH_H);
    if (vm.previewQuality() == "half") expectedWarmupSize = QSize(BENCH_W / 2, BENCH_H / 2);
    if (vm.previewQuality() == "quarter") expectedWarmupSize = QSize(BENCH_W / 4, BENCH_H / 4);
    if (warmupFrame.size() != expectedWarmupSize) {
        std::cerr << "[Bench] FALHA: tamanho de preparo inesperado para " << name << ": "
                  << warmupFrame.width() << "x" << warmupFrame.height() << "\n";
        return {};
    }
    std::printf("[Bench] Primeiro frame pronto para %-22s em %.1f ms\n",
                name, static_cast<double>(warmupWall.elapsed()));

    quint64 ticks = 0;
    quint64 frames = 0;
    std::vector<double> deltas;
    std::vector<double> frameWallGaps;
    double lastPos = -1.0;
    double lastFrameWallMs = -1.0;
    PhaseResult r;
    QElapsedTimer wall;

    auto cTick = QObject::connect(&vm, &editor::app::ProjectViewModel::positionChanged,
                                  [&ticks]() { ++ticks; });
    auto cFrame = QObject::connect(&vm, &editor::app::ProjectViewModel::frameUpdated,
                                   [&](const QImage& frame) {
        const double frameWallMs = static_cast<double>(wall.elapsed());
        if (lastFrameWallMs >= 0.0) {
            frameWallGaps.push_back(frameWallMs - lastFrameWallMs);
        }
        lastFrameWallMs = frameWallMs;
        if (frames == 0) r.firstFrameSize = frame.size();
        ++frames;
        double pos = vm.currentPositionSeconds();
        if (lastPos >= 0.0) deltas.push_back(pos - lastPos);
        lastPos = pos;
    });

    wall.start();
    QElapsedTimer playCall;
    playCall.start();
    vm.play();
    std::printf("[Bench] play() call %s: %lld ms\n", name,
                static_cast<long long>(playCall.elapsed()));

    QElapsedTimer preparation; preparation.start();
    while(vm.playbackBuffering() && preparation.elapsed()<15000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents,5); QThread::msleep(2);
    }
    std::printf("[Bench] Initial prebuffer %s: %lld ms\n",name,static_cast<long long>(preparation.elapsed()));
    if(vm.playbackBuffering() || !vm.isPlaying()) { vm.pause(); return {}; }
    ticks=frames=0; deltas.clear(); frameWallGaps.clear(); lastPos=-1; lastFrameWallMs=-1;
    wall.restart();


    QEventLoop loop;
    QTimer stopper;
    stopper.setSingleShot(true);
    QObject::connect(&stopper, &QTimer::timeout, &loop, &QEventLoop::quit);
    stopper.start(seconds * 1000);
    loop.exec();

    double elapsed = static_cast<double>(wall.elapsed()) / 1000.0;
    std::cout << "[Bench] pipeline " << name << ": " << QJsonDocument(QJsonObject::fromVariantMap(vm.previewStatistics())).toJson(QJsonDocument::Compact).toStdString() << '\n';
    vm.pause();
    QObject::disconnect(cTick);
    QObject::disconnect(cFrame);
    QCoreApplication::processEvents();

    r.ticksPerSec = ticks / elapsed;
    r.framesPerSec = frames / elapsed;
    if (!frameWallGaps.empty()) {
        r.frameMaxGapMs = *std::max_element(frameWallGaps.begin(), frameWallGaps.end());
    }

    if (!deltas.empty()) {
        quint64 repeats = 0;
        double sum = 0.0, mx = 0.0;
        for (double d : deltas) {
            if (d <= 1e-6) ++repeats;
            sum += d;
            mx = std::max(mx, d);
        }
        r.posRepeatPct = 100.0 * static_cast<double>(repeats) / static_cast<double>(deltas.size());
        r.posMeanDeltaMs = 1000.0 * sum / static_cast<double>(deltas.size());
        std::sort(deltas.begin(), deltas.end());
        const size_t p95Index = std::min(deltas.size() - 1,
            static_cast<size_t>(std::ceil(0.95 * static_cast<double>(deltas.size()))) - 1);
        r.posP95DeltaMs = 1000.0 * deltas[p95Index];
        r.posMaxDeltaMs = 1000.0 * mx;
    }

    std::printf("[Bench] %-22s ticks=%6.1f/s  frames=%6.1f/s  %dx%d  "
                "posRepet=%5.1f%%  dMed=%5.1fms  dP95=%5.1fms  dMax=%6.1fms  fGapMax=%6.1fms\n",
                name, r.ticksPerSec, r.framesPerSec,
                r.firstFrameSize.width(), r.firstFrameSize.height(), r.posRepeatPct,
                r.posMeanDeltaMs, r.posP95DeltaMs, r.posMaxDeltaMs, r.frameMaxGapMs);
    return r;
}

}

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    std::cout << "[Bench] Benchmark de preview (720p60, 3 s por fase)\n";

    fs::path media = ensureBenchMedia();

    media::MediaProbe probe;
    auto pr = probe.probe(media);
    if (!pr.isOk() || !pr.value().hasVideo()) {
        std::cerr << "[Bench] Midia invalida.\n";
        return 2;
    }

    double decFps = decodeThroughputFps(media);
    std::printf("[Bench] Teto de decodificacao (720p): %.1f fps\n", decFps);

#ifdef _WIN32
    std::printf("[Bench] Waitable timer 16 ms: %.1f/s  (12 ms: %.1f/s)\n",
                rawTimerRate(16, 1), rawTimerRate(12, 1));
    std::printf("[Bench] Tick enfileirado (handler vazio) 16 ms: %.1f/s\n",
                rawQueuedTickRate(&app, 16, 1));
#endif
    auto frameProvider = std::make_unique<editor::app::VideoFrameProvider>();
    editor::app::ProjectViewModel vm(frameProvider.get());
    vm.setIsMuted(true);  
    vm.applyProjectSettings(BENCH_W, BENCH_H, BENCH_FPS, 20, false);
    vm.setPreviewQuality("full");

    vm.importMedia(QString::fromStdString(media.string()));
    if (vm.assets().isEmpty()) {
        std::cerr << "[Bench] Falha ao importar midia.\n";
        return 2;
    }
    QString assetId = vm.assets().first().toMap()["id"].toString();
    vm.addClip(assetId, 0, 0.0);
    vm.clearRamCache();

    PhaseResult playback = runPhase(vm, "playback waitable timer", 3);
    vm.clearRamCache();
    std::printf("[Bench] RESUMO: playback=%.1f frames/s (projeto %d fps)\n",
                playback.framesPerSec, BENCH_FPS);

    bool playbackQualityChangesWork = expectPlaybackQualityFrame(
        vm, QStringLiteral("half"), QSize(BENCH_W / 2, BENCH_H / 2), "1/2");
    bool qualityChangesUpdatePausedFrame =
        expectImmediateQualityFrame(vm, QStringLiteral("quarter"),
                                    QSize(BENCH_W / 4, BENCH_H / 4), "1/4");
    qualityChangesUpdatePausedFrame =
        expectImmediateQualityFrame(vm, QStringLiteral("full"),
                                    QSize(BENCH_W, BENCH_H), "cheia")
        && qualityChangesUpdatePausedFrame;

    vm.addVideoTrack();
    const int overlayTrackIndex = 0;
    vm.addClip(assetId, overlayTrackIndex, 0.0);
    vm.clearRamCache();
    PhaseResult multiFull = runPhase(vm, "2 camadas 720p", 3);
    const bool multiFullSmooth = multiFull.framesPerSec >= 45.0
                              && multiFull.posP95DeltaMs <= 50.0
                              && multiFull.posMaxDeltaMs <= 180.0
                              && multiFull.frameMaxGapMs <= 180.0;

    playbackQualityChangesWork =
        expectPlaybackQualityFrame(vm, QStringLiteral("half"),
                                   QSize(BENCH_W / 2, BENCH_H / 2), "2 camadas 1/2")
        && playbackQualityChangesWork;
    qualityChangesUpdatePausedFrame =
        expectImmediateQualityFrame(vm, QStringLiteral("full"),
                                    QSize(BENCH_W, BENCH_H), "cheia")
        && qualityChangesUpdatePausedFrame;

    bool qualityModesOk = playback.firstFrameSize == QSize(BENCH_W, BENCH_H)
                       && multiFull.firstFrameSize == QSize(BENCH_W, BENCH_H)
                       && multiFullSmooth;
    struct QualityCase {
        const char* value;
        const char* label;
        const char* multiLayerLabel;
        int width;
        int height;
    };
    const QualityCase qualityCases[] = {
        {"half", "preview 1/2", "2 camadas 1/2", BENCH_W / 2, BENCH_H / 2},
        {"quarter", "preview 1/4", "2 camadas 1/4", BENCH_W / 4, BENCH_H / 4}
    };
    for (const auto& quality : qualityCases) {
        const QString qualityValue = QString::fromLatin1(quality.value);
        const bool pausedFrameUpdated = expectImmediateQualityFrame(
            vm, qualityValue, QSize(quality.width, quality.height), quality.label);
        qualityChangesUpdatePausedFrame = qualityChangesUpdatePausedFrame && pausedFrameUpdated;
        vm.clearRamCache();
        PhaseResult result = runPhase(vm, quality.label, 3);
        const bool correctSize = result.firstFrameSize == QSize(quality.width, quality.height);
        const bool smoothEnough = result.framesPerSec >= 45.0
                               && result.posP95DeltaMs <= 50.0
                               && result.posMaxDeltaMs <= 180.0
                               && result.frameMaxGapMs <= 180.0;
        qualityModesOk = qualityModesOk && correctSize && smoothEnough;
        if (!correctSize) {
            std::cerr << "[Bench] FALHA: tamanho inesperado para " << quality.label << ": "
                      << result.firstFrameSize.width() << "x" << result.firstFrameSize.height() << "\n";
        }
        if (!smoothEnough) {
            std::cerr << "[Bench] FALHA: desempenho irregular no modo " << quality.label << ".\n";
        }

        vm.clearRamCache();
        PhaseResult multiResult = runPhase(vm, quality.multiLayerLabel, 3);
        const bool multiCorrectSize = multiResult.firstFrameSize == QSize(quality.width, quality.height);
        const bool multiSmoothEnough = multiResult.framesPerSec >= 45.0
                                    && multiResult.posP95DeltaMs <= 50.0
                                    && multiResult.posMaxDeltaMs <= 180.0
                                    && multiResult.frameMaxGapMs <= 180.0;
        qualityModesOk = qualityModesOk && multiCorrectSize && multiSmoothEnough;
        if (!multiCorrectSize) {
            std::cerr << "[Bench] FALHA: tamanho inesperado para " << quality.multiLayerLabel << ": "
                      << multiResult.firstFrameSize.width() << "x"
                      << multiResult.firstFrameSize.height() << "\n";
        }
        if (!multiSmoothEnough) {
            std::cerr << "[Bench] FALHA: desempenho irregular no modo "
                      << quality.multiLayerLabel << ".\n";
        }
    }
    if (!multiFullSmooth) {
        std::cerr << "[Bench] FALHA: duas camadas abaixo da cadencia minima, p95 > 50 ms ou salto > 180 ms.\n";
    }
    qualityChangesUpdatePausedFrame =
        expectImmediateQualityFrame(vm, QStringLiteral("full"), QSize(BENCH_W, BENCH_H), "cheia")
        && qualityChangesUpdatePausedFrame;

    const int stressOk = stressPlayPauseSeek(vm, 60);
    std::printf("[Bench] Stress play/pause/seek: %d/60 ciclos OK\n", stressOk);
    if (stressOk < 60) {
        std::cerr << "[Bench] FALHA: ticker nao sobreviveu a ciclos de play/pause/seek.\n";
        return 1;
    }

    if (playback.framesPerSec < 45.0) {
        std::cerr << "[Bench] FALHA: pipeline abaixo de 45 fps num projeto 60 fps.\n";
        return 1;
    }
    if (playback.posP95DeltaMs > 50.0 || playback.posMaxDeltaMs > 180.0
        || playback.frameMaxGapMs > 180.0) {
        std::cerr << "[Bench] FALHA: cadencia instavel, p95 > 50 ms ou salto de playhead/frame > 180 ms.\n";
        return 1;
    }
    if (!qualityModesOk) {
        return 1;
    }
    if (!qualityChangesUpdatePausedFrame) {
        return 1;
    }
    if (!playbackQualityChangesWork) {
        return 1;
    }

    vm.pause();
    vm.shutdown();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    std::cout << "[Bench] OK: preview atinge a cadencia esperada.\n";
    return 0;
}
