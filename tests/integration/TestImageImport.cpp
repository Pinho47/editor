// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <iostream>

#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QTemporaryDir>
#include <QTimer>

#include "ProjectViewModel.h"
#include "TimelineCompositor.h"
#include "VideoFrameProvider.h"
#include "media/DecodeSession.h"

namespace {

QImage makeSquarePattern() {
    QImage img(1024, 1024, QImage::Format_ARGB32);
    for (int y = 0; y < img.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            row[x] = x < img.width() / 2 ? qRgba(255, 0, 0, 255) : qRgba(0, 0, 255, 255);
        }
    }
    return img;
}

int failures = 0;

void check(bool ok, const char* what) {
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << what << "\n";
    if (!ok) ++failures;
}

bool isBlack(const QColor& c) { return c.red() < 8 && c.green() < 8 && c.blue() < 8; }

}

int main(int argc, char** argv) {
    std::cout.setf(std::ios::unitbuf);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);

    check(editor::app::TimelineCompositor::fitInside(1024, 1024, 1920, 1080) == QSize(1080, 1080),
          "fitInside 1024x1024 em 1920x1080 -> 1080x1080");
    check(editor::app::TimelineCompositor::fitInside(1920, 1080, 1920, 1080) == QSize(1920, 1080),
          "fitInside 1920x1080 em 1920x1080 -> 1920x1080");
    check(editor::app::TimelineCompositor::fitInside(1920, 1080, 960, 960) == QSize(960, 540),
          "fitInside 16:9 em caixa quadrada -> 960x540");

    QTemporaryDir dir;
    assert(dir.isValid());
    const QString pngPath = dir.filePath("quadrado_1024.png");
    check(makeSquarePattern().save(pngPath, "PNG"), "PNG de teste 1024x1024 gravado");

    editor::app::VideoFrameProvider frameProvider;
    editor::app::ProjectViewModel vm(&frameProvider);
    vm.setProjectWidth(1920);
    vm.setProjectHeight(1080);

    vm.importMedia(pngPath);
    check(vm.assets().size() == 1, "imagem importada como um asset");
    if (vm.assets().isEmpty()) {
        std::cout << "[FAIL] abortando: sem asset\n";
        return 1;
    }
    const auto asset = vm.assets().first().toMap();
    check(asset.value("hasVideo").toBool(), "imagem tratada como mídia visual (hasVideo)");
    check(asset.value("hasAudio").toBool() == false, "imagem sem áudio");
    check(asset.value("resolution").toString() == "1024x1024",
          "dimensões originais 1024x1024 preservadas no asset");

    vm.addClip(asset.value("id").toString(), 0, 0.0);

    QString imageClipId;
    for (const auto& track : vm.tracks()) {
        for (const auto& clip : track.toMap().value("clips").toList()) {
            if (imageClipId.isEmpty()) imageClipId = clip.toMap().value("id").toString();
        }
    }
    check(!imageClipId.isEmpty(), "clipe da imagem criado na timeline");
    vm.trimClipEnd(imageClipId, 12.0);
    check(std::abs(vm.totalDurationSeconds() - 12.0) < 0.05,
          "imagem esticada para 12 s na timeline");
    QImage frame;
    QObject::connect(&vm, &editor::app::ProjectViewModel::frameUpdated, &vm,
                     [&](const QImage& f) { if (!f.isNull()) frame = f; });
    vm.seek(0.5);

    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    timeout.start(20000);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QTimer poll;
    poll.setInterval(50);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (!frame.isNull() && frame.width() == 1920 && frame.height() == 1080) loop.quit();
    });
    poll.start();
    loop.exec();

    check(!frame.isNull(), "prévia emitiu um quadro");
    if (frame.isNull()) return 1;
    std::cout << "       tamanho da prévia: " << frame.width() << "x" << frame.height() << "\n";
    check(frame.width() == 1920 && frame.height() == 1080, "prévia no tamanho da sequência 1920x1080");

    check(isBlack(frame.pixelColor(10, 540)), "lateral esquerda preta (faixa)");
    check(isBlack(frame.pixelColor(1910, 540)), "lateral direita preta (faixa)");
    check(isBlack(frame.pixelColor(410, 540)), "pixel x=410 ainda fora da imagem (preto)");
    for (int x : {300, 420, 470, 960, 1450, 1500}) {
        std::cout << "       pixel x=" << x << " y=540: " << frame.pixelColor(x, 540).name().toStdString() << "\n";
    }
    const QColor leftHalf = frame.pixelColor(470, 540);
    check(leftHalf.red() > 200 && leftHalf.blue() < 60, "metade esquerda da imagem é vermelha em x=470");
    const QColor rightHalf = frame.pixelColor(1450, 540);
    check(rightHalf.blue() > 200 && rightHalf.red() < 60, "metade direita da imagem é azul em x=1450");
    check(isBlack(frame.pixelColor(1510, 540)), "pixel x=1510 fora da imagem (preto)");

    const QString firstBefore = vm.tracks().first().toMap().value("name").toString();
    vm.addVideoTrack();
    const QString newTopName = vm.tracks().first().toMap().value("name").toString();
    check(newTopName != firstBefore, "nova faixa de vídeo entra no topo da lista");
    vm.moveTrack(0, 1);
    check(vm.tracks().first().toMap().value("name").toString() == firstBefore,
          "faixa original arrastada de volta para o topo da lista");
    vm.undo();
    check(vm.tracks().first().toMap().value("name").toString() == newTopName,
          "reordenação desfeita com undo");

    check(editor::app::TimelineCompositor::stillTargetSize(3840, 2160, 1920, 1080, 2.0) == QSize(3840, 2160),
          "stillTargetSize preserva resolução nativa 4K em zoom 2x na exportação 1080p");
    check(editor::app::TimelineCompositor::stillTargetSize(2000, 2000, 1920, 1080, 0.25) == QSize(270, 270),
          "stillTargetSize calcula resolução exata 270x270 para overlay reduzido a 0.25x");
    {
        QImage checker(64, 64, QImage::Format_ARGB32);
        for (int y = 0; y < 64; ++y) {
            auto* row = reinterpret_cast<QRgb*>(checker.scanLine(y));
            for (int x = 0; x < 64; ++x) {
                const int v = ((x + y) & 1) ? 255 : 0;
                row[x] = qRgba(v, v, v, 255);
            }
        }
        const QString bmpPath = dir.filePath("checker_64.bmp");
        check(checker.save(bmpPath, "BMP"), "BMP de alta frequência 64x64 gravado");
        const QImage smoothLoaded = editor::app::TimelineCompositor::loadStillImage(
            bmpPath.toStdString(), QSize(16, 16));
        check(!smoothLoaded.isNull() && smoothLoaded.size() == QSize(16, 16),
              "loadStillImage redimensionou BMP 64x64 para 16x16");
        const int midLuma = smoothLoaded.pixelColor(8, 8).red();
        check(midLuma > 90 && midLuma < 165,
              "loadStillImage aplicou filtro de área suave (SmoothTransformation) sem aliasing Nearest-Neighbor");
    }
    {
        vm.trimClipEnd(imageClipId, 0.5);
        const QString outMp4 = dir.filePath("bitmap_export_quality.mp4");
        bool exportDone = false;
        bool exportOk = false;
        QEventLoop expLoop;
        QTimer expTimeout;
        expTimeout.setSingleShot(true);
        expTimeout.start(20000);
        QObject::connect(&expTimeout, &QTimer::timeout, &expLoop, &QEventLoop::quit);
        QObject::connect(&vm, &editor::app::ProjectViewModel::exportFinished, &expLoop,
                         [&](bool ok, const QString&) {
                             exportDone = true;
                             exportOk = ok;
                             expLoop.quit();
                         });
        vm.startExportWithOptions(outMp4, 640, 360, 30.0, 25, "h264", "auto", 192, 48000, 2);
        if (!exportDone) expLoop.exec();
        check(exportDone && exportOk, "exportação de bitmap concluída com sucesso");
        if (exportOk) {
            editor::media::DecodeSession dec;
            check(dec.open(std::filesystem::path(outMp4.toStdU16String()), nullptr, false).isOk(),
                  "MP4 exportado de bitmap aberto para verificação");
            QImage decoded(640, 360, QImage::Format_RGBA8888);
            editor::core::RationalTime pts;
            const auto rd = dec.readNextVideoFrameDirect(640, 360, decoded.bits(), decoded.bytesPerLine(), pts);
            check(rd.isOk() && rd.value(), "primeiro quadro do MP4 de bitmap decodificado");
            const QColor expLeft = decoded.pixelColor(200, 180);
            const QColor expRight = decoded.pixelColor(440, 180);
            check(expLeft.red() > 210 && expLeft.blue() < 45, "metade esquerda vermelha preservada na exportação MP4");
            check(expRight.blue() > 210 && expRight.red() < 45, "metade direita azul preservada na exportação MP4");
        }
    }
    vm.shutdown();

    std::cout << (failures == 0 ? "\nTODOS OS TESTES PASSARAM\n" : "\nFALHAS: ") << (failures == 0 ? "" : std::to_string(failures)) << "\n";
    return failures == 0 ? 0 : 1;
}
