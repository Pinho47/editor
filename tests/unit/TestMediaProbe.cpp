// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "media/MediaProbe.h"
#include <iostream>
#include <filesystem>
#include <cstdlib>

using namespace editor::media;

int main() {
    std::cout << "[TestMediaProbe] Iniciando teste de inspeção com FFmpeg libav*...\n";

    MediaProbe probe;

    std::vector<std::filesystem::path> candidates = {
        "D:/Videos/Desktop/Desktop 2026.10.02 - 00.50.56.04.mp4",
        "D:/Videos/Desktop/Desktop 2026.10.02 - 01.48.31.05.mp4"
    };

    std::filesystem::path testFile;
    for (const auto& path : candidates) {
        if (std::filesystem::exists(path)) {
            testFile = path;
            break;
        }
    }

    if (testFile.empty()) {
        std::cout << "[TestMediaProbe] Nenhum arquivo de video fixo encontrado. Testando arquivo inexistente para validar erro limpo...\n";
        auto res = probe.probe("arquivo_inexistente.mp4");
        if (!res) {
            std::cout << "[TestMediaProbe] Erro reportado com seguranca: " << res.error() << "\n";
            std::cout << "[TestMediaProbe] Teste concluido com sucesso!\n";
            return 0;
        }
        std::cerr << "Falha: deveria ter retornado erro para arquivo inexistente.\n";
        return 1;
    }

    std::cout << "Inspecionando arquivo real: " << testFile.string() << "\n";
    auto res = probe.probe(testFile);
    if (!res) {
        std::cerr << "Falha ao inspecionar midia real: " << res.error() << "\n";
        return 1;
    }

    const auto& info = res.value();
    std::cout << "  Container: " << info.formatName << " (" << info.formatLongName << ")\n";
    std::cout << "  Tamanho: " << (info.fileSizeBytes / (1024 * 1024)) << " MB\n";
    std::cout << "  Duracao: " << info.durationSeconds << " s (" << info.duration.toString() << ")\n";
    std::cout << "  Streams de Video: " << info.videoStreams.size() << "\n";

    if (info.hasVideo()) {
        const auto* v = info.primaryVideo();
        std::cout << "    [Video 0] Codec: " << v->codecName << " (" << v->codecLongName << ")\n";
        std::cout << "    Resolucao: " << v->width << "x" << v->height << "\n";
        std::cout << "    Pixel Format: " << v->pixelFormat << "\n";
        std::cout << "    FPS: " << v->fps.toDouble() << " (" << v->fps.toString() << ")\n";
        std::cout << "    TimeBase: " << v->timeBase.toString() << "\n";
        std::cout << "    VFR: " << (v->isVfr ? "Sim" : "Nao") << "\n";
        std::cout << "    Color Range: " << v->colorRange << " | Primaries: " << v->colorPrimaries << "\n";
    }

    std::cout << "  Streams de Audio: " << info.audioStreams.size() << "\n";
    if (info.hasAudio()) {
        const auto* a = info.primaryAudio();
        std::cout << "    [Audio 0] Codec: " << a->codecName << " (" << a->codecLongName << ")\n";
        std::cout << "    Sample Rate: " << a->sampleRate << " Hz\n";
        std::cout << "    Canais: " << a->channels << " (" << a->channelLayout << ")\n";
    }

    std::cout << "[TestMediaProbe] Sucesso absoluto na leitura e extracao técnica de metadados!\n";
    return 0;
}
