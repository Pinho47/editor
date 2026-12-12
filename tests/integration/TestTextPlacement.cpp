// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QGuiApplication>
#include <QImage>
#include <iostream>
#include <stdexcept>
#include <climits>
#include "TimelineCompositor.h"
#include "GpuPreviewRenderer.h"
#include "PreviewScene.h"
#ifdef _WIN32
#include <d3d11.h>
#endif
using namespace editor;
static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
static core::RationalTime at(double seconds) {
    return core::RationalTime::fromSeconds(seconds, core::Rational(1, 120000));
}
struct TextStats {
    double relCenterX = 0, relCenterY = 0;
    double relWidth = 0, relHeight = 0;
    double relTop = 0, relLeft = 0;
    quint64 count = 0;
    bool empty() const { return count == 0; }
};
static TextStats textStats(const QImage& image) {
    require(!image.isNull(), "Imagem nula na medição do texto");
    quint64 sumX = 0, sumY = 0, count = 0;
    int minX = INT_MAX, maxX = -1, minY = INT_MAX, maxY = -1;
    for (int y = 0; y < image.height(); ++y) {
        const uchar* row = image.constScanLine(y);
        for (int x = 0; x < image.width(); ++x) {
            if (row[x * 4] > 40) {
                ++count; sumX += x; sumY += y;
                if (x < minX) minX = x;
                if (x > maxX) maxX = x;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            }
        }
    }
    TextStats stats;
    if (!count) return stats;
    stats.relCenterX = double(sumX) / count / image.width();
    stats.relCenterY = double(sumY) / count / image.height();
    stats.relWidth = double(maxX - minX + 1) / image.width();
    stats.relHeight = double(maxY - minY + 1) / image.height();
    stats.relTop = double(minY) / image.height();
    stats.relLeft = double(minX) / image.width();
    stats.count = count;
    return stats;
}
static timeline::Project projectWithText(double positionX, double positionY, double scale) {
    timeline::Project project;
    auto& sequence = project.activeSequence();
    sequence.width = 3840; sequence.height = 2160;
    timeline::ClipInstance text;
    text.id = "texto";
    text.isText = true;
    text.textContent = "POSICIONAMENTO";
    text.textFontFamily = "Arial";
    text.textFontSize = 120;
    text.textColor = "#FFFFFF";
    text.positionX = positionX;
    text.positionY = positionY;
    text.scale = scale;
    text.timelineStart = at(0);
    text.duration = at(10);
    sequence.tracks[0].clips.push_back(text);
    return project;
}
static QImage renderCpu(const timeline::Project& project, QSize size) {
    return app::TimelineCompositor::compositeVideoLayers(project, at(2.5), size.width(), size.height(), {});
}
static QImage renderGpu(void* device, const timeline::Project& project, QSize size) {
    app::GpuPreviewRenderer renderer(device);
    app::PreviewScene scene;
    scene.size = size;
    const auto& seq = project.activeSequence();
    scene.referenceSize = QSize(seq.width, seq.height);
    scene.time = at(2.5);
    for (const auto& layer : app::TimelineCompositor::collectVideoLayers(project, scene.time)) {
        app::PreviewLayer entry;
        entry.clip = *layer.clip;
        entry.mediaSize = size;
        scene.layers.push_back(std::move(entry));
    }
    const auto rendered = renderer.render(scene);
    if (!rendered) throw std::runtime_error(rendered.error().c_str());
    return renderer.readback();
}
static void relativeCheck(const TextStats& lhs, const TextStats& rhs, double centerTolerance,
                          double sizeTolerance, const char* label) {
    require(!lhs.empty() && !rhs.empty(), "Texto ausente na comparação");
    const double dcx = std::abs(lhs.relCenterX - rhs.relCenterX);
    const double dcy = std::abs(lhs.relCenterY - rhs.relCenterY);
    const double dw = std::abs(lhs.relWidth - rhs.relWidth);
    const double dh = std::abs(lhs.relHeight - rhs.relHeight);
    std::cout << label << " dcenter=(" << dcx << "," << dcy << ") dsize=(" << dw << "," << dh
              << ") a=(" << lhs.relCenterX << "," << lhs.relCenterY << ") b=("
              << rhs.relCenterX << "," << rhs.relCenterY << ")\n";
    require(dcx <= centerTolerance && dcy <= centerTolerance,
            std::string(label).append(": centro divergente").c_str());
    require(dw <= sizeTolerance && dh <= sizeTolerance,
            std::string(label).append(": tamanho divergente").c_str());
}
int main(int argc, char** argv) {
    QGuiApplication application(argc, argv);
    try {
        void* device = nullptr;
#ifdef _WIN32
        ID3D11Device* d3dDevice = nullptr;
        if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                &d3dDevice, nullptr, nullptr))) {
            device = d3dDevice;
        }
#endif
        const QSize half(1920, 1080), full(3840, 2160);
        const double centerTolerance = device ? 0.004 : 0.003;
        {
            const auto project = projectWithText(0, 0, 1);
            relativeCheck(textStats(renderCpu(project, half)), textStats(renderCpu(project, full)),
                          0.003, 0.006, "CPU 1080p vs CPU 4K centralizado");
            if (device) {
                relativeCheck(textStats(renderGpu(device, project, half)), textStats(renderCpu(project, half)),
                              centerTolerance, 0.01, "GPU prévia 1080p vs CPU 1080p centralizado");
                relativeCheck(textStats(renderGpu(device, project, full)), textStats(renderCpu(project, full)),
                              centerTolerance, 0.01, "GPU export 4K vs CPU 4K centralizado");
            }
        }
        {
            const auto project = projectWithText(600, -300, 1.6);
            relativeCheck(textStats(renderCpu(project, half)), textStats(renderCpu(project, full)),
                          0.003, 0.006, "CPU 1080p vs CPU 4K deslocado");
            if (device) {
                relativeCheck(textStats(renderGpu(device, project, full)), textStats(renderCpu(project, full)),
                              centerTolerance, 0.01, "GPU export 4K vs CPU 4K deslocado");
            }
        }
#ifdef _WIN32
        if (d3dDevice) d3dDevice->Release();
#endif
        std::cout << "TestTextPlacement: OK\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "TestTextPlacement: FALHOU: " << error.what() << "\n";
        return 1;
    }
}
