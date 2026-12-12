// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

 
 
 
 
 
 

#include <algorithm>
#include <iostream>
#include <filesystem>
#include <vector>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <string>

#include <QGuiApplication>
#include <QVariantList>
#include <QVariantMap>
#include <QEventLoop>
#include <QTimer>

#include "ProjectViewModel.h"
#include "VideoFrameProvider.h"
#include "TimelineCompositor.h"
#include "export/ExportPipeline.h"
#include "media/MediaProbe.h"
#include "media/DecodeSession.h"

#define TEST_ASSERT(expr) \
    do { \
        if (!(expr)) { \
            std::cerr << "FALHA na assercao na linha " << __LINE__ << ": " #expr "\n"; \
            std::abort(); \
        } \
    } while (0)

namespace fs = std::filesystem;
using namespace editor;

namespace {

QVariantMap trackMap(const QVariantList& tracks, int idx) {
    TEST_ASSERT(idx >= 0 && idx < tracks.size());
    return tracks[idx].toMap();
}

QVariantList clipsOf(const QVariantMap& track) {
    return track["clips"].toList();
}

QVariantMap clipAt(const QVariantList& tracks, int trackIdx, int clipIdx) {
    QVariantList clips = clipsOf(trackMap(tracks, trackIdx));
    TEST_ASSERT(clipIdx >= 0 && clipIdx < clips.size());
    return clips[clipIdx].toMap();
}

double clipSec(const QVariantMap& clip, const char* key) {
    bool ok = false;
    double v = clip[key].toDouble(&ok);
    TEST_ASSERT(ok);
    return v;
}

void fillPattern(std::vector<uint8_t>& rgba, int w, int h, int f, int phase = 0) {
     
    uint8_t r = static_cast<uint8_t>((f * 5 + phase) % 256);
    uint8_t g = static_cast<uint8_t>((f * 11 + 40) % 256);
    uint8_t b = static_cast<uint8_t>((f * 17 + 90) % 256);
    for (int i = 0; i < w * h; ++i) {
        rgba[i * 4 + 0] = r;
        rgba[i * 4 + 1] = g;
        rgba[i * 4 + 2] = b;
        rgba[i * 4 + 3] = 255;
    }
}

bool near(double a, double b, double tol) {
    return std::abs(a - b) <= tol;
}

 
fs::path generateTestVideo(const std::string& name, int numFrames, bool withAudio, int phase = 0) {
    fs::path out = fs::temp_directory_path() / name;
    std::error_code ec;
    fs::remove(out, ec);

    const int w = 320, h = 240, fps = 30;
    exporter::ExportSettings s;
    s.outputPath = out.string();
    s.width = w;
    s.height = h;
    s.fps = core::Rational(fps, 1);
    s.bitrateMbps = 2;
    s.videoCodec = "h264";
    s.encoderPreference = "auto";
    s.enableAudio = withAudio;
    s.sampleRate = 48000;

    exporter::ExportPipeline pipeline;
    auto initRes = pipeline.initialize(s);
    TEST_ASSERT(initRes.isOk());

    std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);
    const int samplesPerFrame = 48000 / fps;
    std::vector<int16_t> audio(static_cast<size_t>(samplesPerFrame) * 2);
    for (int f = 0; f < numFrames; ++f) {
        fillPattern(rgba, w, h, f, phase);
        TEST_ASSERT(pipeline.encodeVideoFrame(rgba.data(), w, h, f).isOk());
        if (withAudio) {
            TEST_ASSERT(pipeline.encodeAudioSamples(audio.data(), samplesPerFrame).isOk());
        }
    }
    TEST_ASSERT(pipeline.finalize().isOk());
    TEST_ASSERT(fs::exists(out));
    TEST_ASSERT(fs::file_size(out, ec) > 1024);
    return out;
}

}

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    std::cout << "[TestTimelineSync] Cenario recortar->apagar->mover + seeks + par V/A...\n";

     
    fs::path videoOnly = generateTestVideo("sync_test_video.mp4", 90, false);
    fs::path videoAudio = generateTestVideo("sync_test_va.mp4", 90, true);
    fs::path transitionAudio = generateTestVideo("sync_test_transition_va.mp4", 90, true, 150);
    std::cout << "[TestTimelineSync] Midia sintetica gerada.\n";

    media::MediaProbe probe;
    {
        auto r = probe.probe(videoOnly);
        TEST_ASSERT(r.isOk());
        TEST_ASSERT(r.value().hasVideo());
        TEST_ASSERT(!r.value().hasAudio());
        TEST_ASSERT(near(r.value().durationSeconds, 3.0, 0.25));
    }
    {
        auto r = probe.probe(videoAudio);
        TEST_ASSERT(r.isOk());
        TEST_ASSERT(r.value().hasVideo());
        TEST_ASSERT(r.value().hasAudio());
    }
    std::cout << "[TestTimelineSync] Probe com/sem audio: OK.\n";

     
    auto* frameProvider = new editor::app::VideoFrameProvider();
    editor::app::ProjectViewModel vm(frameProvider);

    vm.importMedia(QString::fromStdString(videoOnly.string()));
    TEST_ASSERT(vm.assets().size() == 1);
    QString assetId = vm.assets().first().toMap()["id"].toString();
     
    const double fullDur = vm.assets().first().toMap()["duration"].toDouble();
    TEST_ASSERT(fullDur > 2.5 && fullDur < 3.5);

    vm.addClip(assetId, 0, 0.0);
    {
        QVariantList tracks = vm.tracks();
        TEST_ASSERT(clipsOf(trackMap(tracks, 0)).size() == 1);
        QVariantMap c = clipAt(tracks, 0, 0);
        TEST_ASSERT(near(clipSec(c, "startSeconds"), 0.0, 1e-3));
        TEST_ASSERT(near(clipSec(c, "durationSeconds"), fullDur, 1e-6));
        TEST_ASSERT(near(clipSec(c, "sourceInSeconds"), 0.0, 1e-3));
    }

    vm.seek(1.0);
    vm.splitAtPlayhead();
    {
        QVariantList tracks = vm.tracks();
        TEST_ASSERT(clipsOf(trackMap(tracks, 0)).size() == 2);
        QVariantMap left = clipAt(tracks, 0, 0);
        QVariantMap right = clipAt(tracks, 0, 1);
        TEST_ASSERT(near(clipSec(left, "startSeconds"), 0.0, 1e-3));
        TEST_ASSERT(near(clipSec(left, "durationSeconds"), 1.0, 1e-3));
        TEST_ASSERT(near(clipSec(right, "startSeconds"), 1.0, 1e-3));
        TEST_ASSERT(near(clipSec(right, "durationSeconds"), fullDur - 1.0, 1e-3));
        TEST_ASSERT(near(clipSec(right, "sourceInSeconds"), 1.0, 1e-3));
    }
    std::cout << "[TestTimelineSync] Split em 1.0s: OK.\n";

     
    {
        QVariantList tracks = vm.tracks();
        vm.selectClip(clipAt(tracks, 0, 0)["id"].toString());
    }
    vm.deleteSelectedClip();
    {
        QVariantList tracks = vm.tracks();
        TEST_ASSERT(clipsOf(trackMap(tracks, 0)).size() == 1);
        QVariantMap c = clipAt(tracks, 0, 0);
        TEST_ASSERT(near(clipSec(c, "startSeconds"), 1.0, 1e-3));
        TEST_ASSERT(near(clipSec(c, "sourceInSeconds"), 1.0, 1e-3));
    }
    {
        QVariantList tracks = vm.tracks();
        QString restId = clipAt(tracks, 0, 0)["id"].toString();
        vm.moveClip(restId, 0.0);
    }
    std::string movedId;
    {
        QVariantList tracks = vm.tracks();
        TEST_ASSERT(clipsOf(trackMap(tracks, 0)).size() == 1);
        QVariantMap c = clipAt(tracks, 0, 0);
        TEST_ASSERT(near(clipSec(c, "startSeconds"), 0.0, 1e-3));
        TEST_ASSERT(near(clipSec(c, "durationSeconds"), fullDur - 1.0, 1e-3));
        TEST_ASSERT(near(clipSec(c, "sourceInSeconds"), 1.0, 1e-3));
        movedId = c["id"].toString().toStdString();
    }
    std::cout << "[TestTimelineSync] Apagar + mover p/ inicio: OK.\n";

     
    {
        QVariantList tracks = vm.tracks();
        QVariantMap c = clipAt(tracks, 0, 0);
        timeline::ClipInstance clip;
        clip.timelineStart = core::RationalTime::fromSeconds(clipSec(c, "startSeconds"), core::Rational(1, 30));
        clip.duration = core::RationalTime::fromSeconds(clipSec(c, "durationSeconds"), core::Rational(1, 30));
         
         
        clip.sourceIn = core::RationalTime::fromSeconds(clipSec(c, "sourceInSeconds"), core::Rational(1, 1000000));
        clip.speed = 1.0;
        core::RationalTime t = core::RationalTime::fromSeconds(0.5, core::Rational(1, 30));
        double src = app::TimelineCompositor::sourceTimeFor(clip, t).toSeconds();
        TEST_ASSERT(near(src, 1.5, 1e-3));
         
        clip.speed = 2.0;
        double srcFast = app::TimelineCompositor::sourceTimeFor(clip, t).toSeconds();
        TEST_ASSERT(near(srcFast, 2.0, 1e-3));
        clip.speed = 0.5;
        TEST_ASSERT(near(app::TimelineCompositor::sourceTimeFor(clip, t).toSeconds(), 1.25, 1e-3));
    }
    std::cout << "[TestTimelineSync] sourceTimeFor apos mover (1x e 2x): OK.\n";

     
    {
        media::DecodeSession dec;
        TEST_ASSERT(dec.open(videoOnly).isOk());
        const int w = 320, h = 240;
        std::vector<uint8_t> buf(static_cast<size_t>(w) * h * 4);
        for (double target : {2.5, 0.2, 1.7, 2.9, 0.0}) {
            core::RationalTime t = core::RationalTime::fromSeconds(target, core::Rational(1, 1000));
            core::RationalTime pts(core::RationalTime(0, core::Rational(1, 30)));
            auto res = dec.seekToExactFrameDirect(t, w, h, buf.data(), w * 4, pts);
            TEST_ASSERT(res.isOk() && res.value());
            double got = pts.toSeconds();
            TEST_ASSERT(near(got, target, 0.15));
        }
         
         
         
        {
            core::RationalTime t0 = core::RationalTime::fromSeconds(0.5, core::Rational(1, 1000));
            TEST_ASSERT(dec.seek(t0).isOk());
            int inWindow = 0;
            for (int i = 0; i < 40 && inWindow < 8; ++i) {
                core::RationalTime pts(core::RationalTime(0, core::Rational(1, 30)));
                auto res = dec.readNextVideoFrameDirect(w, h, buf.data(), w * 4, pts);
                TEST_ASSERT(res.isOk() && res.value());
                double got = pts.toSeconds();
                if (got >= 0.5 - 0.015) {
                    TEST_ASSERT(got < 1.6);
                    ++inWindow;
                }
            }
            TEST_ASSERT(inWindow == 8);
        }
    }
    std::cout << "[TestTimelineSync] Seeks fora de ordem + sequencial: OK.\n";

     
    vm.newProject();
    vm.importMedia(QString::fromStdString(videoAudio.string()));
    TEST_ASSERT(vm.assets().size() == 1);
    const double fullDur2 = vm.assets().first().toMap()["duration"].toDouble();
    TEST_ASSERT(fullDur2 > 2.5 && fullDur2 < 3.5);
    QString assetId2 = vm.assets().first().toMap()["id"].toString();
    vm.addClip(assetId2, 0, 0.0);
    std::string vId, aId, linkL;
    {
        QVariantList tracks = vm.tracks();
        TEST_ASSERT(clipsOf(trackMap(tracks, 0)).size() == 1);
        TEST_ASSERT(clipsOf(trackMap(tracks, 1)).size() == 1);
        QVariantMap v = clipAt(tracks, 0, 0);
        QVariantMap a = clipAt(tracks, 1, 0);
        TEST_ASSERT(near(clipSec(v, "startSeconds"), 0.0, 1e-3));
        TEST_ASSERT(near(clipSec(a, "startSeconds"), 0.0, 1e-3));
        TEST_ASSERT(near(clipSec(v, "durationSeconds"), fullDur2, 1e-6));
        TEST_ASSERT(near(clipSec(a, "durationSeconds"), fullDur2, 1e-6));
        linkL = v["linkId"].toString().toStdString();
        TEST_ASSERT(!linkL.empty());
        TEST_ASSERT(a["linkId"].toString().toStdString() == linkL);
        vId = v["id"].toString().toStdString();
        aId = a["id"].toString().toStdString();
    }
    TEST_ASSERT(vm.selectedClipId() == QString::fromStdString(vId));
    TEST_ASSERT(vm.selectedLinkedClipId() == QString::fromStdString(aId));
    TEST_ASSERT(vm.selectedClipProps().value("hasVideo").toBool());
    TEST_ASSERT(vm.selectedClipProps().value("hasAudio").toBool());
    vm.updateClipProperty(QString::fromStdString(vId), "speed", 2.0);
    TEST_ASSERT(near(vm.selectedClipProps().value("speed").toDouble(), 1.0, 1e-9));
    std::cout << "[TestTimelineSync] Auto-link V/A no Áudio 1: OK.\n";

    vm.seek(1.0);
    vm.splitAtPlayhead();
    std::string linkA, linkB;
    {
        QVariantList tracks = vm.tracks();
        for (int ti = 0; ti < tracks.size(); ++ti) {
            QVariantList clips = clipsOf(trackMap(tracks, ti));
            for (int ci = 0; ci < clips.size(); ++ci) {
                QVariantMap c = clips[ci].toMap();
                std::cout << "  [dump] track " << ti << " clip " << ci
                          << " id=" << c["id"].toString().toStdString()
                          << " link=" << c["linkId"].toString().toStdString()
                          << " start=" << clipSec(c, "startSeconds")
                          << " srcIn=" << clipSec(c, "sourceInSeconds") << "\n";
            }
        }
        TEST_ASSERT(clipsOf(trackMap(tracks, 0)).size() == 2);
        TEST_ASSERT(clipsOf(trackMap(tracks, 1)).size() == 2);
        QVariantMap vl = clipAt(tracks, 0, 0), vr = clipAt(tracks, 0, 1);
        QVariantMap al = clipAt(tracks, 1, 0), ar = clipAt(tracks, 1, 1);
        TEST_ASSERT(near(clipSec(vl, "startSeconds"), 0.0, 1e-3));
        TEST_ASSERT(near(clipSec(vr, "startSeconds"), 1.0, 1e-3));
        TEST_ASSERT(near(clipSec(al, "startSeconds"), 0.0, 1e-3));
        TEST_ASSERT(near(clipSec(ar, "startSeconds"), 1.0, 1e-3));
        TEST_ASSERT(near(clipSec(vr, "sourceInSeconds"), 1.0, 1e-3));
        TEST_ASSERT(near(clipSec(ar, "sourceInSeconds"), 1.0, 1e-3));
        linkA = vl["linkId"].toString().toStdString();
        linkB = vr["linkId"].toString().toStdString();
        TEST_ASSERT(!linkA.empty() && !linkB.empty() && linkA != linkB);
        TEST_ASSERT(al["linkId"].toString().toStdString() == linkA);
        TEST_ASSERT(ar["linkId"].toString().toStdString() == linkB);
        vId = vr["id"].toString().toStdString();
    }
    std::cout << "[TestTimelineSync] Split do par (links A/B): OK.\n";

     
    vm.selectClip(QString::fromStdString(vId));
    vm.deleteSelectedClip();
    {
        QVariantList tracks = vm.tracks();
        TEST_ASSERT(clipsOf(trackMap(tracks, 0)).size() == 1);
        TEST_ASSERT(clipsOf(trackMap(tracks, 1)).size() == 1);
    }
     
    {
        QVariantList tracks = vm.tracks();
        QString leftV = clipAt(tracks, 0, 0)["id"].toString();
        vm.moveClip(leftV, 0.5);
    }
    {
        QVariantList tracks = vm.tracks();
        TEST_ASSERT(near(clipSec(clipAt(tracks, 0, 0), "startSeconds"), 0.5, 1e-3));
        TEST_ASSERT(near(clipSec(clipAt(tracks, 1, 0), "startSeconds"), 0.5, 1e-3));
        TEST_ASSERT(near(clipSec(clipAt(tracks, 0, 0), "sourceInSeconds"), 0.0, 1e-3));
        TEST_ASSERT(near(clipSec(clipAt(tracks, 1, 0), "sourceInSeconds"), 0.0, 1e-3));
    }
    std::cout << "[TestTimelineSync] Mover em par + delete em par: OK.\n";

     
    {
        QVariantList tracks = vm.tracks();
        vm.selectClip(clipAt(tracks, 0, 0)["id"].toString());
    }
    vm.unlinkSelectedClip();
    {
        QVariantList tracks = vm.tracks();
        TEST_ASSERT(clipAt(tracks, 0, 0)["linkId"].toString().isEmpty());
        TEST_ASSERT(clipAt(tracks, 1, 0)["linkId"].toString().isEmpty());
    }
    std::cout << "[TestTimelineSync] Unlink manual: OK.\n";

     
    vm.newProject();
    vm.importMedia(QString::fromStdString(videoAudio.string()));
    TEST_ASSERT(vm.assets().size() == 1);
    const QString linkedCopyAssetId = vm.assets().first().toMap()["id"].toString();
    vm.toggleTrackLock(1);
    vm.addAudioTrack();
    vm.addVideoTrack();
    const int linkedCopyVideoTrack = 0;
    const int linkedCopyAudioTrack = vm.tracks().size() - 1;
    vm.addClip(linkedCopyAssetId, linkedCopyVideoTrack, 0.0);
    QVariantList linkedCopyTracks = vm.tracks();
    TEST_ASSERT(clipsOf(trackMap(linkedCopyTracks, linkedCopyVideoTrack)).size() == 1);
    TEST_ASSERT(clipsOf(trackMap(linkedCopyTracks, linkedCopyAudioTrack)).size() == 1);
    TEST_ASSERT(clipsOf(trackMap(linkedCopyTracks, 1)).isEmpty());
    const QVariantMap originalVideo = clipAt(linkedCopyTracks, linkedCopyVideoTrack, 0);
    const QVariantMap originalAudio = clipAt(linkedCopyTracks, linkedCopyAudioTrack, 0);
    const QString originalLinkedId = originalVideo["linkId"].toString();
    TEST_ASSERT(!originalLinkedId.isEmpty());
    TEST_ASSERT(originalAudio["linkId"].toString() == originalLinkedId);

    const QString originalVideoId = originalVideo["id"].toString();
    vm.selectClip(originalVideoId);
    vm.duplicateSelectedClip();
    linkedCopyTracks = vm.tracks();
    TEST_ASSERT(clipsOf(trackMap(linkedCopyTracks, linkedCopyVideoTrack)).size() == 2);
    TEST_ASSERT(clipsOf(trackMap(linkedCopyTracks, linkedCopyAudioTrack)).size() == 2);
    const QVariantMap duplicatedVideo = clipAt(linkedCopyTracks, linkedCopyVideoTrack, 1);
    const QVariantMap duplicatedAudio = clipAt(linkedCopyTracks, linkedCopyAudioTrack, 1);
    const QString duplicatedLinkId = duplicatedVideo["linkId"].toString();
    TEST_ASSERT(!duplicatedVideo["id"].toString().isEmpty());
    TEST_ASSERT(duplicatedVideo["id"].toString() != originalVideoId);
    TEST_ASSERT(!duplicatedLinkId.isEmpty() && duplicatedLinkId != originalLinkedId);
    TEST_ASSERT(duplicatedAudio["linkId"].toString() == duplicatedLinkId);
    TEST_ASSERT(vm.selectedClipId() == duplicatedVideo["id"].toString());
    TEST_ASSERT(vm.selectedLinkedClipId() == duplicatedAudio["id"].toString());
    TEST_ASSERT(near(clipSec(duplicatedVideo, "startSeconds"), fullDur2, 1e-3));
    TEST_ASSERT(near(clipSec(duplicatedAudio, "startSeconds"), fullDur2, 1e-3));
    TEST_ASSERT(near(clipSec(duplicatedVideo, "durationSeconds"), fullDur2, 1e-6));
    TEST_ASSERT(near(clipSec(duplicatedAudio, "durationSeconds"), fullDur2, 1e-6));

    vm.copySelectedClip();
    const double linkedPastePosition = fullDur2 * 2.0 + 1.0;
    vm.clearSelection();
    vm.seek(linkedPastePosition);
    vm.pasteClipAtPlayhead();
    linkedCopyTracks = vm.tracks();
    TEST_ASSERT(clipsOf(trackMap(linkedCopyTracks, linkedCopyVideoTrack)).size() == 3);
    TEST_ASSERT(clipsOf(trackMap(linkedCopyTracks, linkedCopyAudioTrack)).size() == 3);
    const QVariantMap pastedVideo = clipAt(linkedCopyTracks, linkedCopyVideoTrack, 2);
    const QVariantMap pastedAudio = clipAt(linkedCopyTracks, linkedCopyAudioTrack, 2);
    const QString pastedLinkId = pastedVideo["linkId"].toString();
    TEST_ASSERT(!pastedVideo["id"].toString().isEmpty());
    TEST_ASSERT(pastedVideo["id"].toString() != duplicatedVideo["id"].toString());
    TEST_ASSERT(!pastedLinkId.isEmpty());
    TEST_ASSERT(pastedLinkId != originalLinkedId && pastedLinkId != duplicatedLinkId);
    TEST_ASSERT(pastedAudio["linkId"].toString() == pastedLinkId);
    TEST_ASSERT(vm.selectedClipId() == pastedVideo["id"].toString());
    TEST_ASSERT(vm.selectedLinkedClipId() == pastedAudio["id"].toString());
    TEST_ASSERT(near(clipSec(pastedVideo, "startSeconds"), linkedPastePosition, 1e-3));
    TEST_ASSERT(near(clipSec(pastedAudio, "startSeconds"), linkedPastePosition, 1e-3));
    TEST_ASSERT(near(clipSec(pastedVideo, "sourceInSeconds"), clipSec(duplicatedVideo, "sourceInSeconds"), 1e-6));
    TEST_ASSERT(near(clipSec(pastedAudio, "sourceInSeconds"), clipSec(duplicatedAudio, "sourceInSeconds"), 1e-6));
    TEST_ASSERT(near(clipSec(pastedVideo, "durationSeconds"), clipSec(duplicatedVideo, "durationSeconds"), 1e-6));
    TEST_ASSERT(near(clipSec(pastedAudio, "durationSeconds"), clipSec(duplicatedAudio, "durationSeconds"), 1e-6));

     
    vm.toggleTrackLock(linkedCopyAudioTrack);
    vm.addAudioTrack();
    vm.addVideoTrack();
    const int destinationVideoTrack = 0;
    const int destinationAudioTrack = vm.tracks().size() - 1;
    vm.addClip(linkedCopyAssetId, destinationVideoTrack, 0.0);
    linkedCopyTracks = vm.tracks();
    const QVariantMap destinationSourceVideo = clipAt(linkedCopyTracks, destinationVideoTrack, 0);
    const QVariantMap destinationSourceAudio = clipAt(linkedCopyTracks, destinationAudioTrack, 0);
    TEST_ASSERT(!destinationSourceVideo["linkId"].toString().isEmpty());
    TEST_ASSERT(destinationSourceAudio["linkId"].toString()
                == destinationSourceVideo["linkId"].toString());
    vm.selectClip(destinationSourceVideo["id"].toString());
    const double selectedTrackPastePosition = fullDur2 * 3.0 + 1.0;
    vm.seek(selectedTrackPastePosition);
    vm.pasteClipAtPlayhead();
    linkedCopyTracks = vm.tracks();
    TEST_ASSERT(clipsOf(trackMap(linkedCopyTracks, destinationVideoTrack)).size() == 2);
    TEST_ASSERT(clipsOf(trackMap(linkedCopyTracks, destinationAudioTrack)).size() == 2);
    const QVariantMap selectedTrackPastedVideo =
        clipAt(linkedCopyTracks, destinationVideoTrack, 1);
    const QVariantMap selectedTrackPastedAudio =
        clipAt(linkedCopyTracks, destinationAudioTrack, 1);
    const QString selectedTrackPastedLink =
        selectedTrackPastedVideo["linkId"].toString();
    TEST_ASSERT(!selectedTrackPastedLink.isEmpty());
    TEST_ASSERT(selectedTrackPastedLink != originalLinkedId
                && selectedTrackPastedLink != duplicatedLinkId
                && selectedTrackPastedLink != pastedLinkId
                && selectedTrackPastedLink != destinationSourceVideo["linkId"].toString());
    TEST_ASSERT(selectedTrackPastedAudio["linkId"].toString() == selectedTrackPastedLink);
    TEST_ASSERT(vm.selectedClipId() == selectedTrackPastedVideo["id"].toString());
    TEST_ASSERT(vm.selectedLinkedClipId() == selectedTrackPastedAudio["id"].toString());
    TEST_ASSERT(near(clipSec(selectedTrackPastedVideo, "startSeconds"),
                     selectedTrackPastePosition, 1e-3));
    TEST_ASSERT(near(clipSec(selectedTrackPastedAudio, "startSeconds"),
                     selectedTrackPastePosition, 1e-3));
    std::cout << "[TestTimelineSync] Duplicar/colar V+A no playhead e faixas selecionadas: OK.\n";

     
    fs::path overlayVideo = generateTestVideo("sync_test_overlay.mp4", 90, false, 150);
    vm.newProject();
    vm.applyProjectSettings(320, 240, 30.0, 2, false);
    vm.importMedia(QString::fromStdString(videoOnly.string()));
    vm.importMedia(QString::fromStdString(overlayVideo.string()));
    TEST_ASSERT(vm.assets().size() == 2);
    const QString baseAssetId = vm.assets()[0].toMap()["id"].toString();
    const QString overlayAssetId = vm.assets()[1].toMap()["id"].toString();
    vm.addClip(baseAssetId, 0, 0.0);
    vm.addVideoTrack();
    TEST_ASSERT(trackMap(vm.tracks(), 0).value("clips").toList().isEmpty());
    vm.addClip(overlayAssetId, 0, 0.0);
    const QString overlayClipId = trackMap(vm.tracks(), 0)
        .value("clips").toList().first().toMap().value("id").toString();
    vm.updateClipProperty(overlayClipId, "positionX", 100.0);

    QImage previewFrame;
    QEventLoop previewLoop;
    const auto previewConnection = QObject::connect(
        &vm, &editor::app::ProjectViewModel::frameUpdated, &previewLoop,
        [&](const QImage& frame) {
            if (!frame.isNull() && frame.size() == QSize(320, 240)) {
                previewFrame = frame;
                previewLoop.quit();
            }
        });
    QTimer previewTimeout;
    previewTimeout.setSingleShot(true);
    QObject::connect(&previewTimeout, &QTimer::timeout, &previewLoop, &QEventLoop::quit);
    vm.seek(0.5);
    previewTimeout.start(10000);
    previewLoop.exec();
    QObject::disconnect(previewConnection);

    TEST_ASSERT(!previewFrame.isNull());
    const QColor overlayPixel = previewFrame.pixelColor(previewFrame.width() / 2,
                                                         previewFrame.height() / 2);
    const QColor exposedBasePixel = previewFrame.pixelColor(20, previewFrame.height() / 2);
     
     
     
    TEST_ASSERT(overlayPixel.red() > 170);
    TEST_ASSERT(exposedBasePixel.red() < 120);
    std::cout << "[TestTimelineSync] Preview com duas camadas, posição e ordem superior: OK.\n";

     
    vm.newProject();
    vm.applyProjectSettings(320, 240, 30.0, 2, false);
    vm.importMedia(QString::fromStdString(videoAudio.string()));
    vm.importMedia(QString::fromStdString(transitionAudio.string()));
    TEST_ASSERT(vm.assets().size() == 2);
    const QString outgoingAsset = vm.assets()[0].toMap()["id"].toString();
    const QString incomingAsset = vm.assets()[1].toMap()["id"].toString();
    const double outgoingDuration = vm.assets()[0].toMap()["duration"].toDouble();
    vm.addClip(outgoingAsset, 0, 0.0);
    vm.addClip(incomingAsset, 0, outgoingDuration);
    QVariantList transitionTracks = vm.tracks();
    TEST_ASSERT(clipsOf(trackMap(transitionTracks, 0)).size() == 2);
    TEST_ASSERT(clipsOf(trackMap(transitionTracks, 1)).size() == 2);
    const QString outgoingId = clipAt(transitionTracks, 0, 0)["id"].toString();
    const QString incomingId = clipAt(transitionTracks, 0, 1)["id"].toString();
    vm.selectClip(incomingId);
    TEST_ASSERT(vm.selectedClipProps().value("canCrossDissolve").toBool());
    vm.setCrossDissolve(incomingId, 0.5);
    transitionTracks = vm.tracks();
    const QVariantMap outgoingClip = clipAt(transitionTracks, 0, 0);
    const QVariantMap incomingClip = clipAt(transitionTracks, 0, 1);
    const QVariantMap outgoingAudioClip = clipAt(transitionTracks, 1, 0);
    const QVariantMap incomingAudioClip = clipAt(transitionTracks, 1, 1);
    TEST_ASSERT(near(clipSec(incomingClip, "startSeconds"), outgoingDuration - 0.5, 1e-3));
    TEST_ASSERT(near(clipSec(incomingClip, "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(outgoingClip, "transitionOutSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(incomingAudioClip, "startSeconds"), outgoingDuration - 0.5, 1e-3));
    TEST_ASSERT(near(clipSec(incomingAudioClip, "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(outgoingAudioClip, "transitionOutSeconds"), 0.5, 1e-6));
    TEST_ASSERT(incomingAudioClip["transitionFromClipId"].toString() == outgoingId);

    const fs::path transitionProject = fs::temp_directory_path() / "sync_test_transition.editorproj";
    const fs::path transitionChainProject = fs::temp_directory_path() / "sync_test_transition_chain.editorproj";
    const fs::path transitionExport = fs::temp_directory_path() / "sync_test_transition_export.mp4";
    const fs::path transitionChainExport = fs::temp_directory_path() / "sync_test_transition_chain_export.mp4";
    vm.saveProject(QString::fromStdString(transitionProject.string()));
    TEST_ASSERT(fs::exists(transitionProject));
    vm.newProject();
    vm.loadProject(QString::fromStdString(transitionProject.string()));
    vm.selectClip(incomingId);
    transitionTracks = vm.tracks();
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 1), "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 1, 1), "transitionInSeconds"), 0.5, 1e-6));

    const double overlapTime = clipSec(clipAt(transitionTracks, 0, 1), "startSeconds") + 0.25;
    const double outputFrameTime = std::round(overlapTime * 30.0) / 30.0;
    QImage dissolvePreview;
    QEventLoop dissolvePreviewLoop;
    const auto dissolvePreviewConnection = QObject::connect(
        &vm, &editor::app::ProjectViewModel::frameUpdated, &dissolvePreviewLoop,
        [&](const QImage& frame) {
            if (!frame.isNull() && frame.size() == QSize(320, 240)) {
                dissolvePreview = frame;
                dissolvePreviewLoop.quit();
            }
        });
    QTimer dissolvePreviewTimeout;
    dissolvePreviewTimeout.setSingleShot(true);
    QObject::connect(&dissolvePreviewTimeout, &QTimer::timeout,
                     &dissolvePreviewLoop, &QEventLoop::quit);
    vm.seek(outputFrameTime);
    dissolvePreviewTimeout.start(10000);
    dissolvePreviewLoop.exec();
    QObject::disconnect(dissolvePreviewConnection);
    TEST_ASSERT(!dissolvePreview.isNull());
    const QColor previewBlend = dissolvePreview.pixelColor(160, 120);
    TEST_ASSERT(previewBlend.red() > 145 && previewBlend.red() < 195);

    QString exportMessage;
    bool exportFinished = false;
    bool exportSucceeded = false;
    QEventLoop exportLoop;
    QTimer exportTimeout;
    exportTimeout.setSingleShot(true);
    const auto exportConnection = QObject::connect(
        &vm, &editor::app::ProjectViewModel::exportFinished, &exportLoop,
        [&](bool success, const QString& message) {
            exportFinished = true;
            exportSucceeded = success;
            exportMessage = message;
            exportLoop.quit();
        });
    QObject::connect(&exportTimeout, &QTimer::timeout, &exportLoop, &QEventLoop::quit);
    vm.startExport(QString::fromStdString(transitionExport.string()), 320, 240, 30, 2, false);
    exportTimeout.start(30000);
    if (!exportFinished) exportLoop.exec();
    exportTimeout.stop();
    QObject::disconnect(exportConnection);
    TEST_ASSERT(exportFinished && exportSucceeded);
    TEST_ASSERT(fs::exists(transitionExport));

    media::DecodeSession transitionDecoder;
    TEST_ASSERT(transitionDecoder.open(transitionExport).isOk());
    std::vector<uint8_t> exportedRgba(320 * 240 * 4);
    core::RationalTime exportedPts(core::RationalTime(0, core::Rational(1, 30)));
    auto exportedFrame = transitionDecoder.seekToExactFrameDirect(
        core::RationalTime::fromSeconds(outputFrameTime, core::Rational(1, 30)),
        320, 240, exportedRgba.data(), 320 * 4, exportedPts);
    TEST_ASSERT(exportedFrame.isOk() && exportedFrame.value());
    const QColor exportBlend(exportedRgba[(120 * 320 + 160) * 4 + 0],
                             exportedRgba[(120 * 320 + 160) * 4 + 1],
                             exportedRgba[(120 * 320 + 160) * 4 + 2]);
    TEST_ASSERT(std::abs(exportBlend.red() - previewBlend.red()) < 24);

     
    editor::app::VideoFrameProvider combinedFrameProvider;
    editor::app::ProjectViewModel combinedVm(&combinedFrameProvider);
    combinedVm.newProject();
    combinedVm.applyProjectSettings(320, 240, 30.0, 2, false);
    combinedVm.importMedia(QString::fromStdString(videoOnly.string()));
    combinedVm.importMedia(QString::fromStdString(overlayVideo.string()));
    TEST_ASSERT(combinedVm.assets().size() == 2);
    const QString combinedBaseAsset = combinedVm.assets()[0].toMap()["id"].toString();
    const QString combinedOverlayAsset = combinedVm.assets()[1].toMap()["id"].toString();
    combinedVm.addClip(combinedBaseAsset, 0, 0.0);
    combinedVm.addVideoTrack();
    const int combinedOverlayTrack = 0;
    combinedVm.addClip(combinedOverlayAsset, combinedOverlayTrack, 0.0);
    QVariantList combinedTracks = combinedVm.tracks();
    const QString combinedBaseId = clipAt(combinedTracks, 1, 0)["id"].toString();
    const QString combinedOverlayId = clipAt(combinedTracks, combinedOverlayTrack, 0)["id"].toString();
    combinedVm.setClipFadeIn(combinedBaseId, 0.6);
    combinedVm.setClipFadeOut(combinedBaseId, 0.6);
    combinedVm.setClipFadeIn(combinedOverlayId, 0.75);
    combinedVm.setClipFadeOut(combinedOverlayId, 0.75);
    combinedVm.updateClipProperty(combinedOverlayId, "positionX", 72.0);
    combinedVm.updateClipProperty(combinedOverlayId, "positionY", -12.0);
    combinedVm.updateClipProperty(combinedOverlayId, "scale", 0.9);
    combinedVm.updateClipProperty(combinedOverlayId, "opacity", 0.82);
    combinedVm.updateClipProperty(combinedOverlayId, "colorExposure", 0.2);
    combinedVm.addTextClip(QStringLiteral("PARIDADE"), 2.8);
    combinedTracks = combinedVm.tracks();
    TEST_ASSERT(clipsOf(trackMap(combinedTracks, 1)).size() == 1);
    QString combinedTextId;
    for (int trackIndex = 0; trackIndex < combinedTracks.size(); ++trackIndex) {
        for (const QVariant& clipValue : clipsOf(trackMap(combinedTracks, trackIndex))) {
            const QVariantMap clip = clipValue.toMap();
            if (clip["type"].toString() == "text") combinedTextId = clip["id"].toString();
        }
    }
    TEST_ASSERT(!combinedTextId.isEmpty());
    combinedVm.updateClipTextFontSize(combinedTextId, 48);
    combinedVm.selectClip(combinedOverlayId);
    const QVariantMap transformedOverlay = combinedVm.selectedClipProps();
    TEST_ASSERT(near(clipSec(transformedOverlay, "positionX"), 72.0, 1e-6));
    TEST_ASSERT(near(clipSec(transformedOverlay, "positionY"), -12.0, 1e-6));
    TEST_ASSERT(near(clipSec(transformedOverlay, "scale"), 0.9, 1e-6));
    TEST_ASSERT(near(clipSec(transformedOverlay, "opacity"), 0.82, 1e-6));
    TEST_ASSERT(near(clipSec(transformedOverlay, "fadeIn"), 0.75, 1e-6));
    TEST_ASSERT(near(clipSec(transformedOverlay, "fadeOut"), 0.75, 1e-6));
    TEST_ASSERT(near(clipSec(transformedOverlay, "colorExposure"), 0.2, 1e-6));
    TEST_ASSERT(transformedOverlay["isText"].toBool() == false);

    auto captureCombinedPreview = [&](double timeSeconds) {
        QImage captured;
        QEventLoop loop;
        const auto connection = QObject::connect(
            &combinedVm, &editor::app::ProjectViewModel::frameUpdated, &loop,
            [&](const QImage& frame) {
                if (!frame.isNull() && frame.size() == QSize(320, 240)) {
                    captured = frame;
                    loop.quit();
                }
            });
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        combinedVm.seek(timeSeconds);
        timeout.start(10000);
        if (captured.isNull()) loop.exec();
        timeout.stop();
        QObject::disconnect(connection);
        TEST_ASSERT(!captured.isNull());
        return captured;
    };

    const std::array<double, 3> combinedFrameTimes = {
        7.0 / 30.0, 1.0, 82.0 / 30.0  
    };
    std::array<QImage, 3> combinedPreviews;
    for (size_t i = 0; i < combinedFrameTimes.size(); ++i) {
        combinedPreviews[i] = captureCombinedPreview(combinedFrameTimes[i]);
    }

    const fs::path combinedExport = fs::temp_directory_path() / "sync_test_combined_export.mp4";
    std::error_code combinedEc;
    fs::remove(combinedExport, combinedEc);
    bool combinedExportFinished = false;
    bool combinedExportSucceeded = false;
    QEventLoop combinedExportLoop;
    QTimer combinedExportTimeout;
    combinedExportTimeout.setSingleShot(true);
    const auto combinedExportConnection = QObject::connect(
        &combinedVm, &editor::app::ProjectViewModel::exportFinished, &combinedExportLoop,
        [&](bool success, const QString&) {
            combinedExportFinished = true;
            combinedExportSucceeded = success;
            combinedExportLoop.quit();
        });
    QObject::connect(&combinedExportTimeout, &QTimer::timeout,
                     &combinedExportLoop, &QEventLoop::quit);
    combinedVm.startExport(QString::fromStdString(combinedExport.string()), 320, 240, 30, 2, false);
    combinedExportTimeout.start(30000);
    if (!combinedExportFinished) combinedExportLoop.exec();
    combinedExportTimeout.stop();
    QObject::disconnect(combinedExportConnection);
    TEST_ASSERT(combinedExportFinished && combinedExportSucceeded);

    media::DecodeSession combinedDecoder;
    TEST_ASSERT(combinedDecoder.open(combinedExport).isOk());
    auto meanRgbError = [](const QImage& expected, const QImage& actual) {
        TEST_ASSERT(expected.size() == actual.size());
        uint64_t total = 0;
        for (int y = 0; y < expected.height(); ++y) {
            for (int x = 0; x < expected.width(); ++x) {
                const QColor left = expected.pixelColor(x, y);
                const QColor right = actual.pixelColor(x, y);
                total += static_cast<uint64_t>(std::abs(left.red() - right.red()));
                total += static_cast<uint64_t>(std::abs(left.green() - right.green()));
                total += static_cast<uint64_t>(std::abs(left.blue() - right.blue()));
            }
        }
        return static_cast<double>(total)
            / static_cast<double>(expected.width() * expected.height() * 3);
    };
    std::array<double, 3> combinedErrors{};
    for (size_t i = 0; i < combinedFrameTimes.size(); ++i) {
        QImage exported(320, 240, QImage::Format_RGBA8888);
        core::RationalTime pts(core::RationalTime(0, core::Rational(1, 30)));
        const auto result = combinedDecoder.seekToExactFrameDirect(
            core::RationalTime::fromSeconds(combinedFrameTimes[i], core::Rational(1, 30)),
            320, 240, exported.bits(), exported.bytesPerLine(), pts);
        TEST_ASSERT(result.isOk() && result.value());
        combinedErrors[i] = meanRgbError(combinedPreviews[i], exported);
        TEST_ASSERT(combinedErrors[i] < 12.0);
    }
    fs::remove(combinedExport, combinedEc);
    std::cout << "[TestTimelineSync] Cena combinada preview/export (camadas, transformacao, texto e fades), erro RGB medio: "
              << combinedErrors[0] << "/" << combinedErrors[1] << "/" << combinedErrors[2] << "\n";

     
    const double incomingEndBeforeChain = clipSec(incomingClip, "endSeconds");
    vm.addClip(incomingAsset, 0, incomingEndBeforeChain);
    transitionTracks = vm.tracks();
    const QVariantList chainedVideoClips = clipsOf(trackMap(transitionTracks, 0));
    TEST_ASSERT(chainedVideoClips.size() == 3);
    const QString chainedClipId = chainedVideoClips.last().toMap()["id"].toString();
    vm.selectClip(chainedClipId);
    TEST_ASSERT(vm.selectedClipProps().value("canCrossDissolve").toBool());
    TEST_ASSERT(near(vm.selectedClipProps().value("crossDissolveMaxSeconds").toDouble(), 2.5, 1e-3));
    vm.setCrossDissolve(chainedClipId, 0.5);
    TEST_ASSERT(vm.statusMessage().contains("aplicado"));
    transitionTracks = vm.tracks();
    const QVariantMap middleClip = clipAt(transitionTracks, 0, 1);
    const QVariantMap chainedClip = clipAt(transitionTracks, 0, 2);
    const QVariantMap middleAudio = clipAt(transitionTracks, 1, 1);
    const QVariantMap chainedAudio = clipAt(transitionTracks, 1, 2);
    TEST_ASSERT(near(clipSec(middleClip, "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(middleClip, "transitionOutSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(chainedClip, "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(middleClip["transitionFromClipId"].toString() == outgoingId);
    TEST_ASSERT(middleClip["transitionToClipId"].toString() == chainedClipId);
    TEST_ASSERT(chainedClip["transitionFromClipId"].toString() == middleClip["id"].toString());
    TEST_ASSERT(near(clipSec(middleAudio, "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(middleAudio, "transitionOutSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(chainedAudio, "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(chainedClip, "startSeconds"), incomingEndBeforeChain - 0.5, 1e-3));
    TEST_ASSERT(clipSec(middleClip, "transitionInSeconds")
                + clipSec(middleClip, "transitionOutSeconds")
                <= clipSec(middleClip, "durationSeconds") + 1e-6);

    vm.saveProject(QString::fromStdString(transitionChainProject.string()));
    TEST_ASSERT(fs::exists(transitionChainProject));
    vm.newProject();
    vm.loadProject(QString::fromStdString(transitionChainProject.string()));
    transitionTracks = vm.tracks();
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 1), "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 1), "transitionOutSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 1, 1), "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 1, 1), "transitionOutSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 2), "transitionInSeconds"), 0.5, 1e-6));

    const double chainFrameTime = std::round((clipSec(chainedClip, "startSeconds") + 0.25) * 30.0) / 30.0;
    QImage chainPreview;
    QEventLoop chainPreviewLoop;
    const auto chainPreviewConnection = QObject::connect(
        &vm, &editor::app::ProjectViewModel::frameUpdated, &chainPreviewLoop,
        [&](const QImage& frame) {
            if (!frame.isNull() && frame.size() == QSize(320, 240)) {
                chainPreview = frame;
                chainPreviewLoop.quit();
            }
        });
    QTimer chainPreviewTimeout;
    chainPreviewTimeout.setSingleShot(true);
    QObject::connect(&chainPreviewTimeout, &QTimer::timeout,
                     &chainPreviewLoop, &QEventLoop::quit);
    chainPreviewTimeout.start(10000);
    vm.seek(chainFrameTime);
    if (chainPreview.isNull()) chainPreviewLoop.exec();
    chainPreviewTimeout.stop();
    QObject::disconnect(chainPreviewConnection);
    TEST_ASSERT(!chainPreview.isNull());

    bool chainExportFinished = false;
    bool chainExportSucceeded = false;
    QEventLoop chainExportLoop;
    QTimer chainExportTimeout;
    chainExportTimeout.setSingleShot(true);
    const auto chainExportConnection = QObject::connect(
        &vm, &editor::app::ProjectViewModel::exportFinished, &chainExportLoop,
        [&](bool success, const QString&) {
            chainExportFinished = true;
            chainExportSucceeded = success;
            chainExportLoop.quit();
        });
    QObject::connect(&chainExportTimeout, &QTimer::timeout,
                     &chainExportLoop, &QEventLoop::quit);
    vm.startExport(QString::fromStdString(transitionChainExport.string()), 320, 240, 30, 2, false);
    if (!chainExportFinished) {
        chainExportTimeout.start(30000);
        chainExportLoop.exec();
    }
    chainExportTimeout.stop();
    QObject::disconnect(chainExportConnection);
    TEST_ASSERT(chainExportFinished && chainExportSucceeded);
    media::DecodeSession chainDecoder;
    TEST_ASSERT(chainDecoder.open(transitionChainExport).isOk());
    std::vector<uint8_t> chainRgba(320 * 240 * 4);
    core::RationalTime chainPts(core::RationalTime(0, core::Rational(1, 30)));
    const auto chainDecoded = chainDecoder.seekToExactFrameDirect(
        core::RationalTime::fromSeconds(chainFrameTime, core::Rational(1, 30)),
        320, 240, chainRgba.data(), 320 * 4, chainPts);
    TEST_ASSERT(chainDecoded.isOk() && chainDecoded.value());
    const QColor chainExportPixel(chainRgba[(120 * 320 + 160) * 4 + 0],
                                  chainRgba[(120 * 320 + 160) * 4 + 1],
                                  chainRgba[(120 * 320 + 160) * 4 + 2]);
    TEST_ASSERT(chainPreview.pixelColor(160, 120).red() > 80
                && chainPreview.pixelColor(160, 120).red() < 160);
    TEST_ASSERT(std::abs(chainExportPixel.red() - chainPreview.pixelColor(160, 120).red()) < 24);

    vm.setCrossDissolve(chainedClipId, std::numeric_limits<double>::quiet_NaN());
    TEST_ASSERT(vm.statusMessage().contains("número válido"));
    transitionTracks = vm.tracks();
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 1), "transitionOutSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 2), "transitionInSeconds"), 0.5, 1e-6));

     
    vm.setCrossDissolve(chainedClipId, 2.75);
    transitionTracks = vm.tracks();
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 1), "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 1), "transitionOutSeconds"), 2.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 2), "transitionInSeconds"), 2.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 1, 1), "transitionOutSeconds"), 2.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 1, 2), "transitionInSeconds"), 2.5, 1e-6));
    vm.setCrossDissolve(chainedClipId, 0.5);
    transitionTracks = vm.tracks();
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 2), "startSeconds"),
                     incomingEndBeforeChain - 0.5, 1e-3));

     
    vm.setCrossDissolve(incomingId, 0.0);
    transitionTracks = vm.tracks();
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 1), "startSeconds"),
                     outgoingDuration, 1e-3));
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 0, 0), "transitionOutSeconds") == 0.0);
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 0, 1), "transitionInSeconds") == 0.0);
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 1), "transitionOutSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 2), "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 1, 1), "transitionInSeconds") == 0.0);
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 1, 1), "transitionOutSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 1, 2), "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 2), "startSeconds"),
                     incomingEndBeforeChain, 1e-3));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 1, 1), "startSeconds"),
                     outgoingDuration, 1e-3));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 1, 2), "startSeconds"),
                     incomingEndBeforeChain, 1e-3));
    vm.undo();
    transitionTracks = vm.tracks();
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 1), "startSeconds"),
                     outgoingDuration - 0.5, 1e-3));
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 0, 1), "transitionInSeconds") == 0.5);
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 0, 0), "transitionOutSeconds") == 0.5);
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 1), "transitionOutSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 1, 1), "transitionInSeconds"), 0.5, 1e-6));
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 1, 1), "transitionOutSeconds"), 0.5, 1e-6));
    vm.redo();
    transitionTracks = vm.tracks();
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 1), "startSeconds"),
                     outgoingDuration, 1e-3));
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 0, 1), "transitionInSeconds") == 0.0);
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 0, 0), "transitionOutSeconds") == 0.0);
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 1), "transitionOutSeconds"), 0.5, 1e-6));
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 1, 1), "transitionInSeconds") == 0.0);
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 1, 1), "transitionOutSeconds"), 0.5, 1e-6));

     
    vm.setCrossDissolve(chainedClipId, 0.0);
    transitionTracks = vm.tracks();
    TEST_ASSERT(near(clipSec(clipAt(transitionTracks, 0, 2), "startSeconds"),
                     outgoingDuration * 2.0, 1e-3));
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 0, 1), "transitionOutSeconds") == 0.0);
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 0, 2), "transitionInSeconds") == 0.0);
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 1, 1), "transitionOutSeconds") == 0.0);
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 1, 2), "transitionInSeconds") == 0.0);

     
    vm.setCrossDissolve(incomingId, 0.5);
    vm.selectClip(incomingId);
    vm.moveClip(incomingId, outgoingDuration + 0.1);
    transitionTracks = vm.tracks();
    const QVariantMap movedIncomingClip = clipAt(transitionTracks, 0, 1);
    const QVariantMap movedIncomingAudio = clipAt(transitionTracks, 1, 1);
    const double movedExpected = std::round((outgoingDuration + 0.1) * 30.0) / 30.0;
    TEST_ASSERT(near(clipSec(movedIncomingClip, "startSeconds"), movedExpected, 1e-3));
    TEST_ASSERT(near(clipSec(movedIncomingAudio, "startSeconds"), movedExpected, 1e-3));
    TEST_ASSERT(clipSec(movedIncomingClip, "transitionInSeconds") == 0.0);
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 0, 0), "transitionOutSeconds") == 0.0);
    TEST_ASSERT(clipSec(movedIncomingAudio, "transitionInSeconds") == 0.0);
    TEST_ASSERT(clipSec(clipAt(transitionTracks, 1, 0), "transitionOutSeconds") == 0.0);
    TEST_ASSERT(!vm.selectedClipProps().value("hasCrossDissolve").toBool());

    std::error_code transitionEc;
    fs::remove(transitionProject, transitionEc);
    fs::remove(transitionChainProject, transitionEc);
    fs::remove(transitionExport, transitionEc);
    fs::remove(transitionChainExport, transitionEc);
    std::cout << "[TestTimelineSync] Dissolve salvo, preview/export combinados e áudio vinculado: OK.\n";

     
    timeline::Project cropFlipProject("Crop e Flip");
    timeline::MediaAsset cropFlipAsset;
    cropFlipAsset.id = "crop-flip-asset";
    cropFlipAsset.hasVideo = true;
    cropFlipAsset.width = 100;
    cropFlipAsset.height = 100;
    cropFlipProject.addAsset(cropFlipAsset);
    timeline::ClipInstance cropFlipClip;
    cropFlipClip.id = "crop-flip-clip";
    cropFlipClip.assetId = cropFlipAsset.id;
    cropFlipClip.duration = core::RationalTime(30, core::Rational(1, 30));
    TEST_ASSERT(cropFlipProject.addClipToTrack(0, cropFlipClip).isOk());

    QImage quadrantSource(100, 100, QImage::Format_RGBA8888);
    for (int y = 0; y < quadrantSource.height(); ++y) {
        for (int x = 0; x < quadrantSource.width(); ++x) {
            const QColor color = y < 50
                ? (x < 50 ? QColor(Qt::red) : QColor(Qt::blue))
                : (x < 50 ? QColor(Qt::green) : QColor(Qt::yellow));
            quadrantSource.setPixelColor(x, y, color);
        }
    }
    const auto cropFlipTime = core::RationalTime(0, core::Rational(1, 30));
    auto& cropFlipClipRef = cropFlipProject.activeSequence().tracks[0].clips[0];
    cropFlipClipRef.flipHorizontal = true;
    QImage flippedHorizontal = editor::app::TimelineCompositor::compositeVideoLayers(
        cropFlipProject, cropFlipTime, 100, 100, {{cropFlipClip.id, quadrantSource}});
    TEST_ASSERT(flippedHorizontal.pixelColor(10, 10).blue() > 220);
    TEST_ASSERT(flippedHorizontal.pixelColor(90, 10).red() > 220);

    cropFlipClipRef.flipHorizontal = false;
    cropFlipClipRef.flipVertical = true;
    QImage flippedVertical = editor::app::TimelineCompositor::compositeVideoLayers(
        cropFlipProject, cropFlipTime, 100, 100, {{cropFlipClip.id, quadrantSource}});
    TEST_ASSERT(flippedVertical.pixelColor(10, 10).green() > 220);
    TEST_ASSERT(flippedVertical.pixelColor(10, 90).red() > 220);

    cropFlipClipRef.flipVertical = false;
    cropFlipClipRef.cropLeft = 0.2;
    QImage cropped = editor::app::TimelineCompositor::compositeVideoLayers(
        cropFlipProject, cropFlipTime, 100, 100, {{cropFlipClip.id, quadrantSource}});
    TEST_ASSERT(cropped.pixelColor(10, 10).red() < 20 && cropped.pixelColor(10, 10).green() < 20);
    TEST_ASSERT(cropped.pixelColor(30, 10).red() > 220);
    TEST_ASSERT(cropped.pixelColor(90, 10).blue() > 220);
    std::cout << "[TestTimelineSync] Crop e flip horizontal/vertical no compositor: OK.\n";

     
    cropFlipClipRef.cropLeft = 0.0;
    QImage graySource(100, 100, QImage::Format_RGBA8888);
    graySource.fill(QColor(64, 64, 64));
    cropFlipClipRef.colorExposure = 1.0;
    QImage exposed = editor::app::TimelineCompositor::compositeVideoLayers(
        cropFlipProject, cropFlipTime, 100, 100, {{cropFlipClip.id, graySource}});
    const QColor exposedPixel = exposed.pixelColor(50, 50);
    TEST_ASSERT(std::abs(exposedPixel.red() - 128) <= 1);
    TEST_ASSERT(exposedPixel.red() == exposedPixel.green()
                && exposedPixel.green() == exposedPixel.blue());

    cropFlipClipRef.colorExposure = 0.0;
    cropFlipClipRef.colorContrast = 1.0;
    QImage contrasted = editor::app::TimelineCompositor::compositeVideoLayers(
        cropFlipProject, cropFlipTime, 100, 100, {{cropFlipClip.id, graySource}});
    TEST_ASSERT(contrasted.pixelColor(50, 50).red() < 4);

    cropFlipClipRef.colorContrast = 0.0;
    cropFlipClipRef.colorSaturation = -1.0;
    QImage desaturated = editor::app::TimelineCompositor::compositeVideoLayers(
        cropFlipProject, cropFlipTime, 100, 100, {{cropFlipClip.id, quadrantSource}});
    const QColor grayRed = desaturated.pixelColor(10, 10);
    TEST_ASSERT(std::abs(grayRed.red() - grayRed.green()) <= 1);
    TEST_ASSERT(std::abs(grayRed.green() - grayRed.blue()) <= 1);

    cropFlipClipRef.colorSaturation = 0.0;
    cropFlipClipRef.colorTemperature = 1.0;
    QImage warmed = editor::app::TimelineCompositor::compositeVideoLayers(
        cropFlipProject, cropFlipTime, 100, 100, {{cropFlipClip.id, graySource}});
    const QColor warmPixel = warmed.pixelColor(50, 50);
    TEST_ASSERT(warmPixel.red() > warmPixel.green());
    TEST_ASSERT(warmPixel.green() > warmPixel.blue());
    std::cout << "[TestTimelineSync] Exposicao, contraste, saturacao e temperatura no compositor: OK.\n";

    {
        vm.newProject();
        vm.applyProjectSettings(320, 240, 30.0, 2, false);
        vm.importMedia(QString::fromStdString(videoAudio.string()));
        const QString crossAsset = vm.assets()[0].toMap()["id"].toString();
        const int sourceVideo = vm.firstAvailableTrackIndex(true);
        vm.addClip(crossAsset, sourceVideo, 0.0);
        vm.addVideoTrack();
        vm.addAudioTrack();
        const auto trackOfType = [&](const char* type, int skip) {
            int seen = 0;
            const auto list = vm.tracks();
            for (int i = 0; i < list.size(); ++i) {
                if (list[i].toMap().value("type").toString() == QLatin1String(type) && seen++ == skip) return i;
            }
            return -1;
        };
        const int video0 = trackOfType("video", 1), video1 = trackOfType("video", 0);
        const int audio0 = trackOfType("audio", 0), audio1 = trackOfType("audio", 1);
        TEST_ASSERT(video0 >= 0 && video1 >= 0 && audio0 >= 0 && audio1 >= 0);
        const QString crossVideoId = clipAt(vm.tracks(), video0, 0)["id"].toString();
        const QString crossAudioId = clipAt(vm.tracks(), audio0, 0)["id"].toString();
        TEST_ASSERT(!crossVideoId.isEmpty() && !crossAudioId.isEmpty());

        vm.moveClipToTrack(crossVideoId, 1.0, audio1);
        TEST_ASSERT(clipsOf(trackMap(vm.tracks(), video0)).size() == 1);
        TEST_ASSERT(clipsOf(trackMap(vm.tracks(), audio1)).isEmpty());

        vm.moveClipToTrack(crossVideoId, 1.0, video1);
        auto movedTracks = vm.tracks();
        TEST_ASSERT(clipsOf(trackMap(movedTracks, video0)).isEmpty());
        TEST_ASSERT(clipsOf(trackMap(movedTracks, video1)).size() == 1);
        TEST_ASSERT(clipAt(movedTracks, video1, 0)["id"].toString() == crossVideoId);
        TEST_ASSERT(near(clipSec(clipAt(movedTracks, video1, 0), "startSeconds"), 1.0, 1e-3));
        TEST_ASSERT(clipsOf(trackMap(movedTracks, audio0)).size() == 1);
        TEST_ASSERT(near(clipSec(clipAt(movedTracks, audio0, 0), "startSeconds"), 1.0, 1e-3));

        vm.moveClipToTrack(crossAudioId, 1.0, video0);
        TEST_ASSERT(clipsOf(trackMap(vm.tracks(), audio0)).size() == 1);
        vm.moveClipToTrack(crossAudioId, 1.0, audio1);
        movedTracks = vm.tracks();
        TEST_ASSERT(clipsOf(trackMap(movedTracks, audio0)).isEmpty());
        TEST_ASSERT(clipsOf(trackMap(movedTracks, audio1)).size() == 1);

        vm.undo();
        TEST_ASSERT(clipsOf(trackMap(vm.tracks(), audio0)).size() == 1);
        vm.undo();
        TEST_ASSERT(clipsOf(trackMap(vm.tracks(), video0)).size() == 1);
        std::cout << "[TestTimelineSync] Mover clipes entre faixas do mesmo tipo (e recusar tipo diferente): OK.\n";
    }

    {
        vm.newProject();
        vm.applyProjectSettings(320, 240, 30.0, 2, false);
        vm.importMedia(QString::fromStdString(videoOnly.string()));
        const QString asset = vm.assets()[0].toMap()["id"].toString();
        const double d = vm.assets()[0].toMap()["duration"].toDouble();
        TEST_ASSERT(d > 1.0);
        const auto trackOfClip = [&](const QString& id) {
            const QVariantList list = vm.tracks();
            for (int ti = 0; ti < list.size(); ++ti)
                for (const auto& c : clipsOf(trackMap(list, ti)))
                    if (c.toMap()["id"].toString() == id) return ti;
            return -1;
        };
        const auto clipById = [&](const QString& id) {
            const QVariantList list = vm.tracks();
            for (int ti = 0; ti < list.size(); ++ti)
                for (const auto& c : clipsOf(trackMap(list, ti)))
                    if (c.toMap()["id"].toString() == id) return c.toMap();
            return QVariantMap();
        };
        const auto clipCount = [&]() {
            int count = 0;
            const QVariantList list = vm.tracks();
            for (int ti = 0; ti < list.size(); ++ti) count += clipsOf(trackMap(list, ti)).size();
            return count;
        };
        const auto noOverlaps = [&]() {
            const QVariantList list = vm.tracks();
            for (int ti = 0; ti < list.size(); ++ti) {
                std::vector<std::pair<double, double>> ranges;
                for (const auto& c : clipsOf(trackMap(list, ti))) {
                    const double s = clipSec(c.toMap(), "startSeconds");
                    ranges.push_back({s, s + clipSec(c.toMap(), "durationSeconds")});
                }
                std::sort(ranges.begin(), ranges.end());
                for (size_t i = 1; i < ranges.size(); ++i)
                    if (ranges[i].first < ranges[i - 1].second - 0.002) return false;
            }
            return true;
        };

        vm.addClip(asset, vm.firstAvailableTrackIndex(true), 0.0);
        const QString a = vm.selectedClipId();
        const int tracksBefore = vm.tracks().size();
        vm.addClip(asset, trackOfClip(a), d / 2.0);
        const QString overlay = vm.selectedClipId();
        TEST_ASSERT(vm.tracks().size() == tracksBefore + 1);
        TEST_ASSERT(trackOfClip(overlay) == 0);
        TEST_ASSERT(trackOfClip(a) == 1);
        TEST_ASSERT(noOverlaps());

        vm.addClip(asset, trackOfClip(a), d);
        const QString b = vm.selectedClipId();
        TEST_ASSERT(trackOfClip(b) == trackOfClip(a));
        vm.moveClip(b, d / 2.0);
        TEST_ASSERT(near(clipSec(clipById(b), "startSeconds"), d / 2.0, 1e-3));
        TEST_ASSERT(near(clipSec(clipById(a), "durationSeconds"), d / 2.0, 1e-3));
        TEST_ASSERT(noOverlaps());
        vm.undo();
        TEST_ASSERT(near(clipSec(clipById(a), "durationSeconds"), d, 1e-3));
        TEST_ASSERT(near(clipSec(clipById(b), "startSeconds"), d, 1e-3));

        vm.trimClipStart(b, d + 0.5);
        TEST_ASSERT(near(clipSec(clipById(b), "startSeconds"), d + 0.5, 0.02));
        vm.trimClipStart(b, 0.0);
        TEST_ASSERT(near(clipSec(clipById(b), "startSeconds"), d, 1e-3));
        TEST_ASSERT(noOverlaps());

        vm.selectClip(a);
        vm.rippleDeleteSelectedClip();
        TEST_ASSERT(clipById(a).isEmpty());
        TEST_ASSERT(near(clipSec(clipById(b), "startSeconds"), d, 1e-3));
        TEST_ASSERT(noOverlaps());
        vm.undo();
        TEST_ASSERT(!clipById(a).isEmpty());
        vm.selectClip(overlay);
        vm.deleteSelectedClip();
        vm.selectClip(a);
        vm.rippleDeleteSelectedClip();
        TEST_ASSERT(near(clipSec(clipById(b), "startSeconds"), 0.0, 1e-3));
        vm.undo();
        vm.undo();
        TEST_ASSERT(!clipById(overlay).isEmpty());
        TEST_ASSERT(near(clipSec(clipById(b), "startSeconds"), d, 1e-3));

        const int baseTrack = trackOfClip(a);
        vm.toggleTrackLock(baseTrack);
        vm.selectClip(a);
        vm.deleteSelectedClip();
        TEST_ASSERT(!clipById(a).isEmpty());
        vm.moveClip(overlay, d);
        vm.undo();
        TEST_ASSERT(trackMap(vm.tracks(), baseTrack)["locked"].toBool());
        vm.toggleTrackLock(baseTrack);

        vm.selectClip(a);
        vm.seek(d * 1.25);
        const int countBeforeSplit = clipCount();
        vm.splitAtPlayhead();
        TEST_ASSERT(clipCount() == countBeforeSplit);

        vm.splitClipAtTime(b, d * 1.5);
        vm.splitClipAtTime(b, d * 1.25);
        TEST_ASSERT(clipCount() == countBeforeSplit + 2);
        vm.undo();
        TEST_ASSERT(clipCount() == countBeforeSplit + 1);
        vm.undo();
        TEST_ASSERT(clipCount() == countBeforeSplit);

        int fadeSignals = 0;
        const auto fadeConnection = QObject::connect(
            &vm, &editor::app::ProjectViewModel::selectedClipFadeChanged, [&] { ++fadeSignals; });
        vm.selectClip(overlay);
        TEST_ASSERT(fadeSignals > 0);
        QObject::disconnect(fadeConnection);
        std::cout << "[TestTimelineSync] Integridade (sem sobreposição, ripple, trava, divisão, undo): OK.\n";
    }

    std::error_code ec;
    fs::remove(videoOnly, ec);
    fs::remove(videoAudio, ec);
    fs::remove(transitionAudio, ec);
    fs::remove(overlayVideo, ec);

    std::cout << "[TestTimelineSync] SUCESSO: timeline, seeks e par V/A sincronizados.\n";
    return 0;
}
