// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "timeline/Project.h"
#include <iostream>
#include <cstdlib>
#include <cmath>
#include <filesystem>

#define TEST_ASSERT(expr) \
    do { \
        if (!(expr)) { \
            std::cerr << "Falha na asserção na linha " << __LINE__ << ": " #expr "\n"; \
            std::abort(); \
        } \
    } while(0)

using namespace editor::core;
using namespace editor::timeline;

int main() {
    std::cout << "[TestProjectTimeline] Iniciando testes de modelo de projeto e timeline...\n";

    Project proj("Projeto Teste Gate B");
    TEST_ASSERT(proj.name() == "Projeto Teste Gate B");

    MediaAsset asset;
    asset.id = "asset-clip-01";
    asset.filePath = "C:/Videos/source.mp4";
    asset.fileName = "source.mp4";
    asset.duration = RationalTime(300, Rational(1, 30));
    asset.width = 1920;
    asset.height = 1080;
    asset.fps = Rational(30, 1);
    asset.hasVideo = true;
    asset.hasAudio = true;
    proj.addAsset(asset);

    TEST_ASSERT(proj.assets().size() == 1);
    TEST_ASSERT(proj.findAsset("asset-clip-01") != nullptr);

    ClipInstance clip;
    clip.id = "clip-root";
    clip.assetId = "asset-clip-01";
    clip.name = "Clipe 1";
    clip.timelineStart = RationalTime(0, Rational(1, 30));
    clip.duration = RationalTime(300, Rational(1, 30));
    clip.sourceIn = RationalTime(0, Rational(1, 30));
    clip.positionX = 125.0;
    clip.positionY = -48.0;
    clip.scale = 1.25;
    clip.rotationDegrees = 17.5;
    clip.cropLeft = 0.12;
    clip.cropTop = 0.08;
    clip.cropRight = 0.2;
    clip.cropBottom = 0.1;
    clip.flipHorizontal = true;
    clip.flipVertical = true;
    clip.colorExposure = 1.25;
    clip.colorContrast = -0.3;
    clip.colorSaturation = 0.45;
    clip.colorTemperature = -0.2;

    auto addRes = proj.addClipToTrack(0, clip);
    TEST_ASSERT(addRes.isOk());

    auto& seq = proj.activeSequence();
    TEST_ASSERT(seq.tracks[0].clips.size() == 1);
    TEST_ASSERT(seq.totalDuration().toSeconds() == 10.0);

    RationalTime splitPoint(120, Rational(1, 30));
    auto splitRes = proj.splitClip(0, "clip-root", splitPoint);
    TEST_ASSERT(splitRes.isOk());

    TEST_ASSERT(seq.tracks[0].clips.size() == 2);
    const auto& c1 = seq.tracks[0].clips[0];
    const auto& c2 = seq.tracks[0].clips[1];

    TEST_ASSERT(c1.timelineStart.ticks() == 0);
    TEST_ASSERT(c1.duration.ticks() == 120);
    TEST_ASSERT(c1.timelineEnd().ticks() == 120);

    TEST_ASSERT(c2.timelineStart.ticks() == 120);
    TEST_ASSERT(c2.duration.ticks() == 180);
    TEST_ASSERT(c2.timelineEnd().ticks() == 300);
    TEST_ASSERT(c2.sourceIn.ticks() == 120);

    {
        Project fast("speed split");
        auto accelerated=seq.tracks[0].clips[0];
        accelerated.id="fast"; accelerated.timelineStart=RationalTime::fromSeconds(0,Rational(1,30));
        accelerated.sourceIn=RationalTime::fromSeconds(2,Rational(1,30));
        accelerated.duration=RationalTime::fromSeconds(4,Rational(1,30)); accelerated.speed=2;
        TEST_ASSERT(fast.addClipToTrack(0,accelerated).isOk());
        TEST_ASSERT(fast.splitClip(0,"fast",RationalTime::fromSeconds(1,Rational(1,30))).isOk());
        TEST_ASSERT(std::abs(fast.activeSequence().tracks[0].clips[1].sourceIn.toSeconds()-4)<.001);
    }
    auto& transitionOut = seq.tracks[0].clips[0];
    auto& transitionIn = seq.tracks[0].clips[1];
    transitionIn.timelineStart = RationalTime::fromSeconds(3.5, Rational(1, 30));
    transitionIn.transitionFromClipId = transitionOut.id;
    transitionIn.transitionInSeconds = 0.5;
    transitionOut.transitionToClipId = transitionIn.id;
    transitionOut.transitionOutSeconds = 0.5;

    std::filesystem::path testProjFile = std::filesystem::temp_directory_path() / "test_gate_b_project.json";
    auto saveRes = proj.saveToFile(testProjFile);
    TEST_ASSERT(saveRes.isOk());
    TEST_ASSERT(std::filesystem::exists(testProjFile));

    auto loadRes = Project::loadFromFile(testProjFile);
    TEST_ASSERT(loadRes.isOk());

    const auto& loaded = loadRes.value();
    TEST_ASSERT(loaded.name() == "Projeto Teste Gate B");
    TEST_ASSERT(loaded.assets().size() == 1);
    TEST_ASSERT(loaded.assets()[0].filePath == "C:/Videos/source.mp4");

    const auto& loadedSeq = loaded.activeSequence();
    TEST_ASSERT(loadedSeq.tracks[0].clips.size() == 2);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].duration.ticks() == 120);
    TEST_ASSERT(loadedSeq.tracks[0].clips[1].duration.ticks() == 180);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].positionX == 125.0);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].positionY == -48.0);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].scale == 1.25);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].rotationDegrees == 17.5);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].cropLeft == 0.12);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].cropTop == 0.08);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].cropRight == 0.2);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].cropBottom == 0.1);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].flipHorizontal);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].flipVertical);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].colorExposure == 1.25);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].colorContrast == -0.3);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].colorSaturation == 0.45);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].colorTemperature == -0.2);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].transitionToClipId
                == loadedSeq.tracks[0].clips[1].id);
    TEST_ASSERT(loadedSeq.tracks[0].clips[0].transitionOutSeconds == 0.5);
    TEST_ASSERT(loadedSeq.tracks[0].clips[1].transitionFromClipId
                == loadedSeq.tracks[0].clips[0].id);
    TEST_ASSERT(loadedSeq.tracks[0].clips[1].transitionInSeconds == 0.5);
    TEST_ASSERT(loadedSeq.totalDuration().toSeconds() == 9.5);

    Project transitionSplitProject = loaded;
    auto transitionSplit = transitionSplitProject.splitClip(
        0, loadedSeq.tracks[0].clips[1].id,
        RationalTime::fromSeconds(5.0, Rational(1, 30)));
    TEST_ASSERT(transitionSplit.isOk());
    const auto& splitTrack = transitionSplitProject.activeSequence().tracks[0];
    TEST_ASSERT(splitTrack.clips.size() == 3);
    TEST_ASSERT(splitTrack.clips[0].transitionToClipId == splitTrack.clips[1].id);
    TEST_ASSERT(splitTrack.clips[1].transitionFromClipId == splitTrack.clips[0].id);
    TEST_ASSERT(splitTrack.clips[1].transitionToClipId.empty());
    TEST_ASSERT(splitTrack.clips[2].transitionFromClipId.empty());

    Project insideSplitProject = loaded;
    TEST_ASSERT(insideSplitProject.splitClip(
        0, loadedSeq.tracks[0].clips[1].id,
        RationalTime::fromSeconds(3.75, Rational(1, 30))).isOk());
    const auto& insideTrack = insideSplitProject.activeSequence().tracks[0];
    TEST_ASSERT(insideTrack.clips.size() == 3);
    TEST_ASSERT(insideTrack.clips[0].transitionToClipId.empty());
    TEST_ASSERT(insideTrack.clips[1].transitionFromClipId.empty());

    {
        Project fadeProject("Fades");
        ClipInstance fadeClip;
        fadeClip.id = "fade-clip";
        fadeClip.timelineStart = RationalTime(0, Rational(1, 30));
        fadeClip.duration = RationalTime(300, Rational(1, 30));
        fadeClip.sourceIn = RationalTime(0, Rational(1, 30));
        fadeClip.fadeInSeconds = 2.0;
        fadeClip.fadeOutSeconds = 2.0;
        TEST_ASSERT(fadeProject.addClipToTrack(0, fadeClip).isOk());
        TEST_ASSERT(fadeProject.splitClip(0, "fade-clip",
                                          RationalTime::fromSeconds(1.0, Rational(1, 30))).isOk());
        const auto& fadeTrack = fadeProject.activeSequence().tracks[0];
        TEST_ASSERT(fadeTrack.clips.size() == 2);
        TEST_ASSERT(std::abs(fadeTrack.clips[0].fadeOutSeconds) < 1e-9);
        TEST_ASSERT(std::abs(fadeTrack.clips[0].fadeInSeconds - 1.0) < 1e-9);
        TEST_ASSERT(std::abs(fadeTrack.clips[1].fadeInSeconds - 1.0) < 1e-9);
        TEST_ASSERT(std::abs(fadeTrack.clips[1].fadeOutSeconds - 2.0) < 1e-9);
    }

    {
        auto legacy = Project::fromJson(R"({"schemaVersion":0,"name":"Antigo","assets":[],"sequences":[]})");
        TEST_ASSERT(legacy.isOk());
        TEST_ASSERT(legacy.value().schemaVersion() == 1);
        auto future = Project::fromJson(R"({"schemaVersion":7,"name":"Futuro","assets":[],"sequences":[]})");
        TEST_ASSERT(!future.isOk());
        TEST_ASSERT(future.error().find("mais nova") != std::string::npos);
    }

    {
        const std::string corrupted = R"({"schemaVersion":1,"name":"X","assets":[],"sequences":[{"id":"s","name":"S","width":1920,"height":1080,"fpsNum":0,"fpsDen":1,"tracks":[{"id":"t","name":"V","type":"video","clips":[{"id":"c","timelineStartTicks":10,"timelineStartNum":0,"timelineStartDen":30,"durationTicks":30,"durationNum":1,"durationDen":30,"sourceInTicks":0,"sourceInNum":1,"sourceInDen":30,"speed":0},{"id":"c","timelineStartTicks":90,"timelineStartNum":1,"timelineStartDen":30,"durationTicks":0,"durationNum":1,"durationDen":0}]}]}]})";
        auto corruptedRes = Project::fromJson(corrupted);
        TEST_ASSERT(corruptedRes.isOk());
        const auto& corruptedSeq = corruptedRes.value().activeSequence();
        TEST_ASSERT(corruptedSeq.fps.toDouble() > 0.0);
        TEST_ASSERT(corruptedSeq.totalDuration().toSeconds() > 0.0);
        TEST_ASSERT(corruptedSeq.tracks[0].clips[0].speed >= 0.1);
        TEST_ASSERT(corruptedSeq.tracks[0].clips[1].duration.toSeconds() > 0.0);
        TEST_ASSERT(corruptedSeq.tracks[0].clips[0].id != corruptedSeq.tracks[0].clips[1].id);
    }

     
     
    proj.setName("Projeto Teste Atualizado");
    auto overwriteRes = proj.saveToFile(testProjFile);
    TEST_ASSERT(overwriteRes.isOk());
    TEST_ASSERT(!std::filesystem::exists(testProjFile.string() + ".tmp"));
    auto overwriteLoad = Project::loadFromFile(testProjFile);
    TEST_ASSERT(overwriteLoad.isOk());
    TEST_ASSERT(overwriteLoad.value().name() == "Projeto Teste Atualizado");

    std::error_code ec;
    std::filesystem::remove(testProjFile, ec);

    std::cout << "[TestProjectTimeline] Gate B concluido com sucesso absoluto: persistencia, corte e integridade!\n";
    return 0;
}
