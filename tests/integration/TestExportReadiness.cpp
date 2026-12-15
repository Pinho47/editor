// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ProjectViewModel.h"
#include "export/ExportPipeline.h"
#include "media/DecodeSession.h"
#include "media/MediaProbe.h"
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QEventLoop>
#include <QTimer>
#include <QImage>
#include <QDir>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <array>
#ifdef _WIN32
#include <windows.h>
#endif

using namespace editor;
static void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }

struct ExportResult { bool finished{}, success{}; QString message, encoderStatus; };
static ExportResult exportVideo(app::ProjectViewModel& vm, const QString& output,
                                double fps = 60, const QString& backend = "software",
                                int audioBitrate = 192, int audioRate = 48000, int audioChannels = 2) {
    ExportResult result;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&vm, &app::ProjectViewModel::exportFinished, &loop,
        [&](bool success, const QString& message) {
            result.finished = true; result.success = success; result.message = message; loop.quit();
        });
    QObject::connect(&vm, &app::ProjectViewModel::exportProgressChanged, &loop, [&] {
        if (vm.exportStatus().startsWith("Codificando com:")) result.encoderStatus = vm.exportStatus();
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start(30000);
    vm.startExportWithOptions(output, 320, 180, fps, 8, "h264", backend, audioBitrate, audioRate, audioChannels);
    if (!result.finished) loop.exec();
    if (!result.finished) { vm.cancelExport(); vm.shutdown(); }
    return result;
}

static void makeSource(const QString& file, int fps, bool audio = false) {
    exporter::ExportSettings settings;
    settings.outputPath = file.toStdString(); settings.width = 320; settings.height = 180;
    settings.fps = core::Rational(fps, 1); settings.bitrateMbps = 8;
    settings.enableAudio = audio; settings.audioBitrateKbps = 320;
    settings.preferHardware = false; settings.encoderPreference = "software";
    exporter::ExportPipeline pipeline;
    require(pipeline.initialize(settings).isOk(), "Source encoder failed");
    QImage frame(320, 180, QImage::Format_RGBA8888);
    uint32_t random = 0x12345678;
    for (int i = 0; i < fps * 2; ++i) {
        frame.fill(QColor(25 + static_cast<int>(200.0 * i / (fps * 2 - 1)), 90, 110));
        require(pipeline.encodeVideoFrame(frame.constBits(), 320, 180, i).isOk(), "Source encoding failed");
        if (audio) {
            const int count = 48000 / fps;
            std::vector<int16_t> samples(static_cast<size_t>(count) * 2);
            for (int n = 0; n < count; ++n) {
                const double time = static_cast<double>(i * count + n) / 48000;
                for (int channel = 0; channel < 2; ++channel) {
                    random ^= random << 13; random ^= random >> 17; random ^= random << 5;
                    const int noise = (static_cast<int>(random & 0xffff) - 32768) / 8;
                    samples[n * 2 + channel] = static_cast<int16_t>(8000 * std::sin(6.283185307179586
                        * (channel == 0 ? 997 : 1499) * time) + noise);
                }
            }
            require(pipeline.encodeAudioSamples(samples.data(), count).isOk(), "Source audio encoding failed");
        }
    }
    require(pipeline.finalize().isOk(), "Source finalize failed");
}

static void populate(app::ProjectViewModel& vm, const QString& source) {
    vm.applyProjectSettings(320, 180, 60, 8, false);
    vm.importMedia(source);
    require(vm.assets().size() == 1, "Import failed");
    vm.addClip(vm.assets().first().toMap().value("id").toString(), vm.firstAvailableTrackIndex(true), 0);
}

static void verifyTiming(const QString& source, const QString& output, int sourceFps,
                         double outputFps, const QString& backend) {
    app::ProjectViewModel vm;
    populate(vm, source);
    vm.setPreviewQuality("quarter");
    const auto result = exportVideo(vm, output, outputFps, backend);
    require(result.finished && result.success, qPrintable(result.message));
    const auto info = media::MediaProbe().probe(std::filesystem::path(output.toStdWString()));
    require(info.isOk() && info.value().hasVideo(), "Export cannot be probed");
    require(info.value().primaryVideo()->width == 320 && info.value().primaryVideo()->height == 180,
            "Preview quality changed export resolution");
    require(std::abs(info.value().primaryVideo()->fps.toDouble() - outputFps) < .001,
            "Export changed fractional FPS");
    media::DecodeSession decoder;
    require(decoder.open(std::filesystem::path(output.toStdWString()), nullptr, false).isOk(), "Export cannot be decoded");
    QImage frame(320, 180, QImage::Format_RGBA8888);
    core::RationalTime pts;
    int count = 0;
    double error = 0, maximum = 0;
    while (true) {
        const auto read = decoder.readNextVideoFrameDirect(320, 180, frame.bits(), frame.bytesPerLine(), pts);
        require(read.isOk(), "Corrupt exported frame");
        if (!read.value()) break;
        const int sourceIndex = std::min(sourceFps * 2 - 1,
            static_cast<int>(std::floor(count * sourceFps / outputFps + .5)));
        const int expected = 25 + static_cast<int>(200.0 * sourceIndex / (sourceFps * 2 - 1));
        const double delta = std::abs(frame.pixelColor(160, 90).red() - expected);
        error += delta; maximum = std::max(maximum, delta); ++count;
    }
    std::cout << "[ExportReadiness] " << sourceFps << " -> " << outputFps << " / "
              << backend.toStdString() << " frames=" << count << " mean_error=" << error / std::max(1, count)
              << " max_error=" << maximum << std::endl;
    require(count == static_cast<int>(std::ceil(2 * outputFps)), "Export lost or added frames");
    require(error / count < 4 && maximum < 9, "Source/output FPS conversion changes motion timing or produces blank frames");
    vm.shutdown();
}

static QByteArray readBytes(const QString& path) {
    QFile file(path); require(file.open(QIODevice::ReadOnly), "Cannot read file"); return file.readAll();
}

int main(int argc, char** argv) {
    QTemporaryDir settings, temp;
    qputenv("EDITOR_TEST_SETTINGS_DIR", settings.path().toUtf8());
    QGuiApplication application(argc, argv);
    QDir::setCurrent(temp.path());
    int failures = 0;
    const auto check = [&](const char* name, auto body) {
        try { body(); std::cout << "[PASS] " << name << std::endl; }
        catch (const std::exception& error) { ++failures; std::cerr << "[FAIL] " << name << ": " << error.what() << std::endl; }
    };
    const auto source24 = temp.filePath("source24.mp4"), source60 = temp.filePath("source60.mp4");
    makeSource(source24, 24); makeSource(source60, 60);
    const auto audioSource = temp.filePath("source-audio.mp4");
    makeSource(audioSource, 24, true);
    const QString captures = qEnvironmentVariable("EDITOR_AUDIO_CAPTURE_DIR");
    if (!captures.isEmpty()) {
        require(QDir().mkpath(captures), "Cannot create audio capture directory");
        require(QFile::copy(audioSource, QDir(captures).filePath("source-audio.mp4")), "Cannot capture audio source");
    }
    const auto verifyAudio = [&](int bitrate, int rate, int channels) {
        app::ProjectViewModel vm; populate(vm, audioSource);
        const double duration = vm.totalDurationSeconds();
        const QString name = QString("audio-%1-%2-%3.mp4").arg(bitrate).arg(rate).arg(channels);
        const QString output = temp.filePath(name);
        const auto result = exportVideo(vm, output, 60, "software", bitrate, rate, channels);
        require(result.finished && result.success, qPrintable(result.message));
        const auto info = media::MediaProbe().probe(std::filesystem::path(output.toStdWString()));
        require(info && info.value().hasAudio(), "Export lost audio stream");
        const auto* stream = info.value().primaryAudio();
        require(stream->codecName == "aac" && stream->sampleRate == rate && stream->channels == channels,
                "Export ignored selected audio sample rate or channels");
        require(std::abs(stream->duration.toSeconds() - duration) < .05, "Audio selection changed duration/speed");
        require(result.encoderStatus.contains(QString::number(bitrate) + " kbps")
            && result.encoderStatus.contains(QString::number(rate) + " Hz"), "Encoder ignored selected audio bitrate/rate");
        if (rate == 48000 && channels == 2) {
            require(stream->bitRate > bitrate * 1000 * .65 && stream->bitRate < bitrate * 1000 * 1.4,
                "Measured AAC bitrate differs unexpectedly from selected target");
        }
        if (!captures.isEmpty()) require(QFile::copy(output, QDir(captures).filePath(name)), "Cannot capture exported audio");
        std::cout << "[AudioOptions] " << bitrate << " kbps / " << rate << " Hz / " << channels
                  << " channels, measured=" << stream->bitRate << " bps\n";
        vm.shutdown();
    };
    for (int bitrate : {64, 96, 128, 160, 192, 256, 320}) {
        check("AAC bitrate selection", [&] { verifyAudio(bitrate, 48000, 2); });
    }
    for (int rate : {44100, 48000, 96000}) {
        for (int channels : {1, 2}) {
            if (rate == 48000 && channels == 2) continue;
            check("AAC sample rate and channels", [&] { verifyAudio(192, rate, channels); });
        }
    }
    check("invalid audio parameters preserve existing destination", [&] {
        app::ProjectViewModel vm; populate(vm, audioSource);
        const auto output = temp.filePath("invalid-audio.mp4");
        { QFile file(output); require(file.open(QIODevice::WriteOnly), "Cannot create sentinel"); file.write("preserved"); }
        for (const auto& values : {std::array<int,3>{0,48000,2}, {192,12345,2}, {192,48000,3}, {320,48000,1}}) {
            const auto result = exportVideo(vm, output, 60, "software", values[0], values[1], values[2]);
            require(result.finished && !result.success && !vm.exportCanRetryOnCpu(), "Invalid audio settings were accepted or offered CPU retry");
            require(readBytes(output) == "preserved", "Invalid audio settings modified destination");
        }
        vm.shutdown();
    });
    check("24 to 60 software timing", [&] { verifyTiming(source24, temp.filePath("24-to-60.mp4"), 24, 60, "software"); });
    check("60 to 24 software timing", [&] { verifyTiming(source60, temp.filePath("60-to-24.mp4"), 60, 24, "software"); });
    check("fractional FPS", [&] { verifyTiming(source24, temp.filePath("ntsc.mp4"), 24, 30000.0 / 1001, "software"); });
    check("24 to 60 automatic timing", [&] { verifyTiming(source24, temp.filePath("automatic.mp4"), 24, 60, "auto"); });
    check("empty destination is rejected", [&] {
        app::ProjectViewModel vm; populate(vm, source24);
        const auto result = exportVideo(vm, "");
        require(result.finished && !result.success, "Empty output path accepted"); vm.shutdown();
    });
    check("input media cannot be overwritten", [&] {
        const auto copy = temp.filePath("protected-source.mp4"); require(QFile::copy(source24, copy), "Cannot copy fixture");
        const auto original = readBytes(copy);
        app::ProjectViewModel vm; populate(vm, copy);
        const auto result = exportVideo(vm, copy);
        require(result.finished && !result.success, "Export allowed overwriting source media");
        require(readBytes(copy) == original, "Source media was modified"); vm.shutdown();
    });
    check("missing media fails without replacing destination", [&] {
        const auto copy = temp.filePath("missing-source.mp4"); require(QFile::copy(source24, copy), "Cannot copy fixture");
        app::ProjectViewModel vm; populate(vm, copy); require(QFile::remove(copy), "Cannot remove fixture");
        const auto output = temp.filePath("preserved.mp4");
        { QFile file(output); require(file.open(QIODevice::WriteOnly), "Cannot create sentinel"); file.write("existing export"); }
        const auto result = exportVideo(vm, output);
        require(result.finished && !result.success, "Missing source produced successful blank export");
        require(readBytes(output) == "existing export", "Failed export replaced destination"); vm.shutdown();
    });
    check("Unicode destination", [&] {
        verifyTiming(source24, temp.filePath(QString::fromUtf8("exportação-ação-日本語.mp4")), 24, 60, "software");
    });
    check("successful replacement", [&] {
        const auto output = temp.filePath("replace-success.mp4");
        { QFile file(output); require(file.open(QIODevice::WriteOnly), "Cannot create sentinel"); file.write("old video"); }
        verifyTiming(source24, output, 24, 60, "software");
    });
    check("cancellation preserves output and unrelated partial file", [&] {
        app::ProjectViewModel vm; populate(vm, source24);
        const auto output = temp.filePath("cancel.mp4");
        for (const auto& path : {output, output + ".part.mp4"}) {
            QFile file(path); require(file.open(QIODevice::WriteOnly), "Cannot create sentinel"); file.write("preserved");
        }
        bool canceled = false;
        const auto connection = QObject::connect(&vm, &app::ProjectViewModel::exportProgressChanged, &vm, [&] {
            if (!canceled && vm.isExporting() && vm.exportProgress() > 0) { canceled = true; vm.cancelExport(); }
        });
        const auto result = exportVideo(vm, output);
        QObject::disconnect(connection);
        require(canceled && result.finished && !result.success, "Cancellation failed");
        require(readBytes(output) == "preserved" && readBytes(output + ".part.mp4") == "preserved", "Cancellation damaged existing files");
        require(QDir(temp.path()).entryList({"cancel.mp4.*.part.mp4"}, QDir::Files).isEmpty(), "Cancellation leaked temporary files");
        vm.shutdown();
    });
#ifdef _WIN32
    check("locked destination survives commit failure", [&] {
        const auto output = temp.filePath("locked.mp4");
        { QFile file(output); require(file.open(QIODevice::WriteOnly), "Cannot create sentinel"); file.write("preserved"); }
        HANDLE lock = CreateFileW(reinterpret_cast<LPCWSTR>(output.utf16()), GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        require(lock != INVALID_HANDLE_VALUE, "Cannot lock sentinel");
        app::ProjectViewModel vm; populate(vm, source24);
        const auto result = exportVideo(vm, output);
        CloseHandle(lock);
        require(result.finished && !result.success, "Locked destination unexpectedly replaced");
        require(readBytes(output) == "preserved", "Commit failure removed existing destination");
        require(QDir(temp.path()).entryList({"locked.mp4.*.part.mp4"}, QDir::Files).isEmpty(), "Commit failure leaked temporary files");
        vm.shutdown();
    });
#endif
    std::cout << "[ExportReadiness] failures=" << failures << std::endl;
    return failures ? 1 : 0;
}
