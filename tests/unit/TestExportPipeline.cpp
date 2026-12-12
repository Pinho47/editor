// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "export/ExportPipeline.h"
#include "media/MediaProbe.h"
#include "media/DecodeSession.h"
#include <iostream>
#include <vector>
#include <filesystem>
#include <cstdlib>
#include <cmath>

#define TEST_ASSERT(expr) \
    do { \
        if (!(expr)) { \
            std::cerr << "Falha na asserção na linha " << __LINE__ << ": " #expr "\n"; \
            std::abort(); \
        } \
    } while(0)

using namespace editor::core;
using namespace editor::exporter;
using namespace editor::media;

void verifyCompleteCfrTail(int fps) {
    const auto path=std::filesystem::temp_directory_path()/("editor_cfr_tail_"+std::to_string(fps)+".mp4");
    ExportSettings settings;
    settings.outputPath=path.string(); settings.width=320; settings.height=180;
    settings.fps=Rational(fps,1); settings.bitrateMbps=2;
    settings.encoderPreference="software"; settings.preferHardware=false; settings.enableAudio=false;
    const int frameCount=fps*2+1;
    std::vector<uint8_t> rgba(320*180*4,255);
    ExportPipeline exporter;
    TEST_ASSERT(exporter.initialize(settings).isOk());
    for(int i=0;i<frameCount;++i) {
        for(size_t pixel=0;pixel<rgba.size();pixel+=4) rgba[pixel]=static_cast<uint8_t>(i%256);
        TEST_ASSERT(exporter.encodeVideoFrame(rgba.data(),320,180,i).isOk());
    }
    TEST_ASSERT(exporter.finalize().isOk());
    DecodeSession decoder;
    TEST_ASSERT(decoder.open(path).isOk());
    RationalTime pts(0,Rational(1,fps)); int decoded=0;
    while(true) {
        const auto read=decoder.readNextVideoFrameDirect(320,180,rgba.data(),320*4,pts);
        TEST_ASSERT(read.isOk()); if(!read.value()) break; ++decoded;
    }
    decoder.close();
    std::cerr<<"[CfrTail] "<<fps<<" fps declared="<<frameCount<<" decoded="<<decoded<<std::endl;
    TEST_ASSERT(decoded==frameCount);
    const auto info=MediaProbe().probe(path);
    TEST_ASSERT(info.isOk());
    TEST_ASSERT(std::abs(info.value().primaryVideo()->fps.toDouble()-fps)<1e-6);
    TEST_ASSERT(std::abs(info.value().durationSeconds-static_cast<double>(frameCount)/fps)<.001001);
    std::error_code error;std::filesystem::remove(path,error);
}

int main() {
    {
        ExportSettings invalid;
        invalid.outputPath = (std::filesystem::temp_directory_path() / "editor_invalid_export.mp4").string();
        invalid.encoderPreference = "software";
        invalid.preferHardware = false;
        ExportPipeline pipeline;
        invalid.bitrateMbps = 0; TEST_ASSERT(!pipeline.initialize(invalid).isOk());
        TEST_ASSERT(!pipeline.videoEncoderUnavailable());
        invalid.bitrateMbps = -10; TEST_ASSERT(!pipeline.initialize(invalid).isOk());
        invalid.bitrateMbps = 501; TEST_ASSERT(!pipeline.initialize(invalid).isOk());
        invalid.bitrateMbps = 50; invalid.width = 319; TEST_ASSERT(!pipeline.initialize(invalid).isOk());
        invalid.width = 320; invalid.videoCodec = "typo"; TEST_ASSERT(!pipeline.initialize(invalid).isOk());
        invalid.videoCodec = "h264"; invalid.enableAudio = false;
        TEST_ASSERT(pipeline.initialize(invalid).isOk());
        TEST_ASSERT(!pipeline.videoEncoderUnavailable());
        std::vector<uint8_t> rgba(320 * 720 * 4, 255);
        TEST_ASSERT(!pipeline.encodeVideoFrame(nullptr, 320, 720, 0).isOk());
        TEST_ASSERT(!pipeline.encodeVideoFrame(rgba.data(), -1, 720, 0).isOk());
        TEST_ASSERT(!pipeline.encodeVideoFrame(rgba.data(), 320, 720, -1).isOk());
        pipeline.abort();
        std::error_code error; std::filesystem::remove(invalid.outputPath, error);
        const auto missingDirectory = std::filesystem::temp_directory_path() / "editor_missing_export_directory_193719";
        TEST_ASSERT(!std::filesystem::exists(missingDirectory));
        invalid.outputPath = (missingDirectory / "output.mp4").string();
        TEST_ASSERT(!pipeline.initialize(invalid).isOk());
        TEST_ASSERT(!pipeline.videoEncoderUnavailable());
    }
    verifyCompleteCfrTail(30);
    verifyCompleteCfrTail(60);
    std::cout << "[TestExportPipeline] Iniciando teste de exportacao e codificacao H.264 MP4...\n";

    std::filesystem::path outFile = std::filesystem::temp_directory_path() / "test_gate_export.mp4";
    std::error_code ec;
    std::filesystem::remove(outFile, ec);

    ExportSettings settings;
    settings.outputPath = outFile.string();
    settings.width = 640;
    settings.height = 360;
    settings.fps = Rational(30, 1);
    settings.bitrateMbps = 2;
    settings.preferHardware = true;

    ExportPipeline pipeline;
    auto initRes = pipeline.initialize(settings);
    TEST_ASSERT(initRes.isOk());

    std::cout << "Encoder selecionado e inicializado com sucesso: " << pipeline.usedEncoderName() << "\n";

    const int w = settings.width;
    const int h = settings.height;
    std::vector<uint8_t> frameRgba(w * h * 4);

    for (int frameIdx = 0; frameIdx < 60; ++frameIdx) {
        uint8_t r = static_cast<uint8_t>((frameIdx * 4) % 256);
        uint8_t g = static_cast<uint8_t>(128 + 127 * std::sin(frameIdx * 0.1));
        uint8_t b = static_cast<uint8_t>(255 - r);

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int px = (y * w + x) * 4;
                frameRgba[px + 0] = r;
                frameRgba[px + 1] = g;
                frameRgba[px + 2] = b;
                frameRgba[px + 3] = 255;
            }
        }

        auto encRes = pipeline.encodeVideoFrame(frameRgba.data(), w, h, frameIdx);
        TEST_ASSERT(encRes.isOk());
    }

    auto finRes = pipeline.finalize();
    TEST_ASSERT(finRes.isOk());

    TEST_ASSERT(std::filesystem::exists(outFile));
    uintmax_t outSize = std::filesystem::file_size(outFile, ec);
    std::cout << "Arquivo MP4 gerado com sucesso! Tamanho: " << outSize << " bytes\n";
    TEST_ASSERT(outSize > 1024);

    MediaProbe probe;
    auto probeRes = probe.probe(outFile);
    TEST_ASSERT(probeRes.isOk());

    const auto& info = probeRes.value();
    std::cout << "Validacao da midia exportada via MediaProbe:\n"
              << "  Container: " << info.formatName << "\n"
              << "  Duracao: " << info.durationSeconds << " s\n"
              << "  Streams de Video: " << info.videoStreams.size() << "\n";

    TEST_ASSERT(info.hasVideo());
    const auto* v = info.primaryVideo();
    TEST_ASSERT(v->codecName == "h264");
    TEST_ASSERT(v->width == 640);
    TEST_ASSERT(v->height == 360);
    TEST_ASSERT(info.durationSeconds >= 1.8 && info.durationSeconds <= 2.2);

    std::filesystem::remove(outFile, ec);

    std::cout << "[TestExportPipeline] Pipeline de exportacao H.264 / MP4 validado com SUCESSO ABSOLUTO!\n";
    return 0;
}
