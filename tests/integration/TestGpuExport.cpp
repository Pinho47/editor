// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "GpuExportRenderer.h"
#include "TimelineCompositor.h"
#include "export/ExportPipeline.h"
#include "media/DecodeSession.h"
#include "TestMediaFixture.h"
#include <QGuiApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QImage>
#include <cmath>
#include <iostream>
#include <stdexcept>
extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}
using namespace editor;
static void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
static core::RationalTime at(double seconds) { return core::RationalTime::fromSeconds(seconds, core::Rational(1, 120000)); }
static std::filesystem::path rotatedCopy(const std::filesystem::path& input, const std::filesystem::path& output) {
    AVFormatContext* source = nullptr;
    if (avformat_open_input(&source, input.string().c_str(), nullptr, nullptr) < 0) return {};
    AVFormatContext* target = nullptr;
    bool ok = avformat_find_stream_info(source, nullptr) >= 0
        && avformat_alloc_output_context2(&target, nullptr, "mp4", output.string().c_str()) >= 0 && target;
    for (unsigned int i = 0; ok && i < source->nb_streams; ++i) {
        AVStream* stream = avformat_new_stream(target, nullptr);
        ok = stream && avcodec_parameters_copy(stream->codecpar, source->streams[i]->codecpar) >= 0;
        if (!ok) break;
        stream->codecpar->codec_tag = 0;
        stream->time_base = source->streams[i]->time_base;
        AVPacketSideData* matrix = av_packet_side_data_new(&stream->codecpar->coded_side_data,
            &stream->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX, 9 * sizeof(int32_t), 0);
        ok = matrix != nullptr;
        if (ok) av_display_rotation_set(reinterpret_cast<int32_t*>(matrix->data), 90);
    }
    ok = ok && avio_open(&target->pb, output.string().c_str(), AVIO_FLAG_WRITE) >= 0
        && avformat_write_header(target, nullptr) >= 0;
    AVPacket* packet = av_packet_alloc();
    while (ok && av_read_frame(source, packet) >= 0) {
        av_packet_rescale_ts(packet, source->streams[packet->stream_index]->time_base,
                             target->streams[packet->stream_index]->time_base);
        ok = av_interleaved_write_frame(target, packet) >= 0;
        av_packet_unref(packet);
    }
    av_packet_free(&packet);
    if (ok) ok = av_write_trailer(target) >= 0;
    if (target) { if (target->pb) avio_closep(&target->pb); avformat_free_context(target); }
    avformat_close_input(&source);
    return ok ? output : std::filesystem::path{};
}
int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    app::GpuExportRenderer gpu;
    const auto available = gpu.initialize(320, 240);
    if (!available) { std::cerr << "[GPU] SKIP " << available.error() << '\n'; return 77; }
    try {
        const auto source = test_support::ensureVideoFixture(); require(!source.empty(), "Missing source fixture");
        timeline::Project project;
        timeline::MediaAsset asset;
        asset.id = "video"; asset.filePath = source.string(); asset.hasVideo = true;
        asset.width = 320; asset.height = 180; asset.duration = at(12);
        project.addAsset(asset);
        timeline::ClipInstance clip;
        clip.id = "clip"; clip.assetId = asset.id; clip.timelineStart = at(0); clip.duration = at(12);
        auto& clips = project.activeSequence().tracks[0].clips;
        clips.push_back(clip);
        require(gpu.render(project, at(1)).value(), "Plain video did not use native GPU path");
        AVFrame* downloaded = av_frame_alloc(); require(downloaded, "Frame allocation failed");
        require(av_hwframe_transfer_data(downloaded, gpu.frame(), 0) >= 0, "GPU readback failed");
        require(downloaded->data[0][10 * downloaded->linesize[0] + 160] <= 20, "Top aspect bar is not black");
        require(downloaded->data[0][230 * downloaded->linesize[0] + 160] <= 20, "Bottom aspect bar is not black");
        require(downloaded->data[0][120 * downloaded->linesize[0] + 160] > 30, "GPU picture is blank");
        av_frame_free(&downloaded);
        const auto fallback = [&] { auto r = gpu.render(project, at(1)); require(r.isOk() && r.value(), "Visual feature did not use GPU composition"); };
        clips[0].effectPreset = 2; fallback(); clips[0].effectPreset = 0;
        clips[0].positionX = 12; fallback(); clips[0].positionX = 0;
        clips[0].cropLeft = .1; fallback(); clips[0].cropLeft = 0;
        clips[0].fadeInSeconds = 2; fallback(); clips[0].fadeInSeconds = 0;
        clips[0].zoomEnd = 2; fallback(); clips[0].zoomEnd = 1;
        clips[0].isText = true; fallback(); clips[0].isText = false;
        clips.push_back(clip); fallback(); clips.pop_back();
        require(gpu.render(project, at(11.99)).value(), "Last picture unavailable");
        require(gpu.render(project, at(.2)).value(), "Backward seek failed");
        {
            // Ampliação (320x180 -> 640x360) deve passar pela composição com Lanczos,
            // não pelo escalonador do processador de vídeo do driver.
            app::GpuExportRenderer upscaler;
            require(upscaler.initialize(640, 360).isOk(), "Upscale renderer unavailable");
            const auto upscaled = upscaler.render(project, at(1));
            require(upscaled.isOk() && upscaled.value(), "Upscaled frame did not render on GPU");
            const QImage composed = upscaler.readbackRgba();
            require(composed.size() == QSize(640, 360), "Upscaled frame did not use the GPU composition");
            const QRgb center = composed.pixel(320, 180);
            require(qRed(center) + qGreen(center) + qBlue(center) > 90, "Upscaled GPU picture is blank");
            AVFrame* nv12 = av_frame_alloc(); require(nv12, "Frame allocation failed");
            require(av_hwframe_transfer_data(nv12, upscaler.frame(), 0) >= 0, "Upscaled readback failed");
            require(nv12->width == 640 && nv12->height == 360 && nv12->data[0][180 * nv12->linesize[0] + 320] > 30,
                    "Upscaled encoder surface is wrong");
            av_frame_free(&nv12);
        }

        {
            QTemporaryDir unicodeDir;
            require(unicodeDir.isValid(), "Failed to create temporary directory for Unicode GPU test");
            const QString unicodePath = unicodeDir.filePath(QString::fromUtf8("edição-vídeo.mp4"));
            require(QFile::copy(QString::fromStdU16String(source.u16string()), unicodePath),
                    "Failed to copy video fixture to Unicode path");
            timeline::Project unicodeProject;
            timeline::MediaAsset unicodeAsset = asset;
            unicodeAsset.id = "video-unicode";
            unicodeAsset.filePath = unicodePath.toUtf8().toStdString();
            unicodeProject.addAsset(unicodeAsset);
            timeline::ClipInstance unicodeClip = clip;
            unicodeClip.id = "clip-unicode";
            unicodeClip.assetId = unicodeAsset.id;
            unicodeProject.activeSequence().tracks[0].clips.push_back(unicodeClip);
            auto unicodeRes = gpu.render(unicodeProject, at(1));
            require(unicodeRes.isOk() && unicodeRes.value(), "Unicode path did not render on native GPU path");
        }
        {
            QTemporaryDir rotatedDir;
            const auto rotatedPath = rotatedCopy(source,
                std::filesystem::path(rotatedDir.filePath("rotated.mp4").toStdWString()));
            require(!rotatedPath.empty(), "Could not create rotated fixture");
            timeline::Project rotatedProject;
            timeline::MediaAsset rotatedAsset = asset;
            rotatedAsset.id = "video-rotated";
            rotatedAsset.filePath = rotatedPath.string();
            rotatedAsset.width = 180;
            rotatedAsset.height = 320;
            rotatedProject.addAsset(rotatedAsset);
            timeline::ClipInstance rotatedClip = clip;
            rotatedClip.id = "clip-rotated";
            rotatedClip.assetId = rotatedAsset.id;
            rotatedProject.activeSequence().tracks[0].clips.push_back(rotatedClip);
            auto rotatedRender = gpu.render(rotatedProject, at(1));
            require(rotatedRender.isOk() && rotatedRender.value(), "Rotated video did not render on GPU");
            AVFrame* rotatedFrame = av_frame_alloc(); require(rotatedFrame, "Frame allocation failed");
            require(av_hwframe_transfer_data(rotatedFrame, gpu.frame(), 0) >= 0, "GPU readback failed");
            const auto luma = [&](int x, int y) { return rotatedFrame->data[0][y * rotatedFrame->linesize[0] + x]; };
            require(luma(30, 120) <= 20 && luma(290, 120) <= 20, "Rotated video is not pillarboxed");
            require(luma(160, 120) > 30, "Rotated picture is blank");
            av_frame_free(&rotatedFrame);
        }
        {
            QTemporaryDir downloadDir;
            const auto downloadOutput = std::filesystem::path(downloadDir.filePath("gpu-download.mp4").toStdWString());
            exporter::ExportSettings softwareSettings;
            softwareSettings.outputPath = downloadOutput.string(); softwareSettings.width = 320; softwareSettings.height = 240;
            softwareSettings.fps = core::Rational(30, 1); softwareSettings.bitrateMbps = 2;
            softwareSettings.encoderPreference = "software"; softwareSettings.preferHardware = false;
            softwareSettings.enableAudio = false;
            exporter::ExportPipeline softwarePipeline;
            require(softwarePipeline.initialize(softwareSettings).isOk(), "Software encoder failed");
            require(!softwarePipeline.acceptsNativeFrames(), "Software encoder unexpectedly accepts GPU surfaces");
            for (int frame = 0; frame < 30; ++frame) {
                require(gpu.render(project, at(frame / 30.0)).value(), "GPU render failed");
                require(softwarePipeline.encodeDownloadedVideoFrame(gpu.frame(), frame).isOk(), "GPU download encode failed");
            }
            require(softwarePipeline.finalize().isOk(), "Software finalize failed");
            media::DecodeSession downloadDecoder;
            require(downloadDecoder.open(downloadOutput, nullptr, false).isOk(), "Download export cannot be opened");
            QImage picture(320, 240, QImage::Format_RGBA8888);
            core::RationalTime downloadPts;
            require(downloadDecoder.readNextVideoFrameDirect(320, 240, picture.bits(), picture.bytesPerLine(), downloadPts).value(),
                    "Download export has no frame");
            require(picture.pixelColor(160, 120).value() > 30 && picture.pixelColor(160, 10).value() < 30,
                    "Downloaded GPU composition lost the picture or the aspect bars");
        }
        QTemporaryDir temp;
        const auto output = std::filesystem::path(temp.filePath("native-and-composed.mp4").toStdWString());
        exporter::ExportSettings settings;
        settings.outputPath = output.string(); settings.width = 320; settings.height = 240;
        settings.fps = core::Rational(60, 1); settings.bitrateMbps = 3;
        settings.encoderPreference = "nvidia"; settings.enableAudio = false;
        exporter::ExportPipeline pipeline;
        require(pipeline.initialize(settings, gpu.frames()).isOk(), "NVENC surface input failed");
        require(pipeline.usedEncoderName().find("NVIDIA") != std::string::npos, "Unexpected encoder");
        QImage blue(320, 240, QImage::Format_RGBA8888); blue.fill(Qt::blue);
        for (int frame = 0; frame < 121; ++frame) {
            if (frame >= 40 && frame < 60) {
                require(pipeline.encodeVideoFrame(blue.constBits(), 320, 240, frame).isOk(), "CPU composition upload failed");
            } else {
                require(gpu.render(project, at(frame / 60.0)).value(), "Native render failed");
                require(pipeline.encodeNativeVideoFrame(gpu.frame(), frame).isOk(), "Native encode failed");
            }
        }
        require(pipeline.finalize().isOk(), "NVENC finalization failed");
        media::DecodeSession decoder;
        require(decoder.open(output).isOk(), "Could not open exported video");
        QImage rgba(320, 240, QImage::Format_RGBA8888);
        core::RationalTime pts; int frames = 0;
        while (true) {
            auto decoded = decoder.readNextVideoFrameDirect(320, 240, rgba.bits(), rgba.bytesPerLine(), pts);
            require(decoded.isOk(), "Export decode failed"); if (!decoded.value()) break;
            if (frames >= 43 && frames <= 56) {
                const auto color = rgba.pixelColor(160, 120);
                require(color.blue() > 230 && color.red() < 25 && color.green() < 25, "Composed frame lost pixels or channel order");
            }
            ++frames;
        }
        require(frames == 121, "Mixed GPU/CPU export lost final frames");
        std::cout << "[GPU] PASS NVENC, aspect bars, content, fallback features, seek, EOF and 121 mixed frames\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << "[GPU] FAIL " << e.what() << '\n'; return 1; }
}
