// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "DiagnosticViewModel.h"
#include <QUrl>
#include <QFileInfo>
#include <QVariantMap>
#include <QtConcurrent/QtConcurrentRun>
#include <QMutex>
#include <QMutexLocker>
#include <QElapsedTimer>

namespace editor::app {

DiagnosticViewModel::DiagnosticViewModel(QObject* parent)
    : QObject(parent) {
    connect(&m_refreshWatcher, &QFutureWatcher<ScanResult>::finished, this, [this] {
        const auto result = m_refreshWatcher.result();
        m_adapters = result.adapters;
        m_encoderCaps = result.encoders;
        m_refreshing = false;
        emit adaptersChanged();
        emit refreshingChanged();
    });
    startGpuRefresh(false);
}

void DiagnosticViewModel::refreshGpuList() { startGpuRefresh(true); }

void DiagnosticViewModel::startGpuRefresh(bool force) {
    if (m_refreshing) return;
    static QMutex mutex;
    static QFuture<ScanResult> cached;
    static QElapsedTimer age;
    static bool initialized = false;
    QMutexLocker lock(&mutex);
    if (!initialized || (!cached.isRunning() && (force || age.elapsed() > 30000))) {
        cached = QtConcurrent::run([] {
            ScanResult result;
            hardware::GpuDiscoveryService gpuService;
            hardware::EncoderCapabilityService encoderService;
            auto adapters = gpuService.enumerateAdapters();
            for (const auto& a : adapters) {
                QVariantMap map;
                map["name"] = QString::fromStdString(a.name);
                map["vendor"] = QString::fromStdString(a.vendorString());
                map["vram"] = QString("%1 MB").arg(a.dedicatedVideoMemoryMB());
                map["isSoftware"] = a.isSoftware;
                map["luid"] = QString("0x%1").arg(a.luid, 0, 16);
                result.adapters.append(map);
            }
            auto caps = encoderService.queryAll();
            for (const auto& c : caps) {
                QVariantMap map;
                map["display"] = QString::fromStdString(c.displayName);
                map["encoder"] = QString::fromStdString(c.encoderName);
                map["available"] = c.available;
                map["unavailableReason"] = QString::fromStdString(c.unavailableReason);
                QString codecStr;
                switch (c.codec) {
                case hardware::VideoCodecKind::H264: codecStr = "H.264"; break;
                case hardware::VideoCodecKind::HEVC: codecStr = "HEVC"; break;
                case hardware::VideoCodecKind::AV1: codecStr = "AV1"; break;
                default: codecStr = "?"; break;
                }
                map["codec"] = codecStr;
                map["backend"] = QString::fromStdString(
                    hardware::EncoderCapabilityService::backendDisplayName(c.backend));
                result.encoders.append(map);
            }
            return result;
        });
        initialized = true;
        age.restart();
    }
    m_refreshing = true;
    emit refreshingChanged();
    m_refreshWatcher.setFuture(cached);
}

void DiagnosticViewModel::inspectFile(const QString& fileUrlOrPath) {
     
     
    QString cleanPath = fileUrlOrPath;
    const QUrl url(fileUrlOrPath);
    if (url.isLocalFile()) {
        cleanPath = url.toLocalFile();
    }

    std::filesystem::path fsPath(cleanPath.toStdU16String());
    auto result = m_mediaProbe.probe(fsPath);

    if (!result) {
        m_hasMediaInfo = false;
        m_mediaStatus = QString("Erro ao inspecionar midia: %1").arg(QString::fromStdString(result.error()));
        emit mediaInfoChanged();
        return;
    }

    const auto& info = result.value();
    m_hasMediaInfo = true;
    m_mediaStatus = "Midia analisada com sucesso pelo FFmpeg!";
    m_mediaFilePath = QString::fromStdString(info.filePath);
    m_mediaFormat = QString("%1 (%2)")
                        .arg(QString::fromStdString(info.formatName))
                        .arg(QString::fromStdString(info.formatLongName));
    m_mediaDuration = QString("%1 s").arg(info.durationSeconds, 0, 'f', 2);

    if (info.hasVideo()) {
        const auto* v = info.primaryVideo();
        m_mediaResolution = QString("%1 x %2").arg(v->width).arg(v->height);
        m_mediaVideoCodec = QString::fromStdString(v->codecName);
        m_mediaFps = QString("%1 fps %2")
                         .arg(v->fps.toDouble(), 0, 'f', 3)
                         .arg(v->isVfr ? "(Taxa Variavel - VFR)" : "(Taxa Constante - CFR)");
        m_mediaColor = QString("Espaco: %1 | Gama: %2 | Range: %3")
                           .arg(QString::fromStdString(v->colorMatrix))
                           .arg(QString::fromStdString(v->colorTransfer))
                           .arg(QString::fromStdString(v->colorRange));
    } else {
        m_mediaResolution = "N/A (Sem video)";
        m_mediaVideoCodec = "N/A";
        m_mediaFps = "N/A";
        m_mediaColor = "N/A";
    }

    if (info.hasAudio()) {
        const auto* a = info.primaryAudio();
        m_mediaAudioCodec = QString("%1 (%2 Hz, %3 canais - %4)")
                                .arg(QString::fromStdString(a->codecName))
                                .arg(a->sampleRate)
                                .arg(a->channels)
                                .arg(QString::fromStdString(a->channelLayout));
    } else {
        m_mediaAudioCodec = "N/A (Sem audio)";
    }

    emit mediaInfoChanged();
}

}
