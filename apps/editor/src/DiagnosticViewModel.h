// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QVariantList>
#include <QString>
#include <QFutureWatcher>
#include "hardware/GpuDiscoveryService.h"
#include "hardware/EncoderCapabilities.h"
#include "media/MediaProbe.h"

namespace editor::app {

class DiagnosticViewModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList adapters READ adapters NOTIFY adaptersChanged)
    Q_PROPERTY(QVariantList encoderCapabilities READ encoderCapabilities NOTIFY adaptersChanged)
    Q_PROPERTY(bool isRefreshing READ isRefreshing NOTIFY refreshingChanged)
    Q_PROPERTY(bool hasMediaInfo READ hasMediaInfo NOTIFY mediaInfoChanged)
    Q_PROPERTY(QString mediaStatus READ mediaStatus NOTIFY mediaInfoChanged)
    Q_PROPERTY(QString mediaFilePath READ mediaFilePath NOTIFY mediaInfoChanged)
    Q_PROPERTY(QString mediaFormat READ mediaFormat NOTIFY mediaInfoChanged)
    Q_PROPERTY(QString mediaDuration READ mediaDuration NOTIFY mediaInfoChanged)
    Q_PROPERTY(QString mediaResolution READ mediaResolution NOTIFY mediaInfoChanged)
    Q_PROPERTY(QString mediaVideoCodec READ mediaVideoCodec NOTIFY mediaInfoChanged)
    Q_PROPERTY(QString mediaAudioCodec READ mediaAudioCodec NOTIFY mediaInfoChanged)
    Q_PROPERTY(QString mediaFps READ mediaFps NOTIFY mediaInfoChanged)
    Q_PROPERTY(QString mediaColor READ mediaColor NOTIFY mediaInfoChanged)

public:
    explicit DiagnosticViewModel(QObject* parent = nullptr);

    [[nodiscard]] QVariantList adapters() const { return m_adapters; }
    [[nodiscard]] QVariantList encoderCapabilities() const { return m_encoderCaps; }
    [[nodiscard]] bool isRefreshing() const { return m_refreshing; }
    [[nodiscard]] bool hasMediaInfo() const { return m_hasMediaInfo; }
    [[nodiscard]] QString mediaStatus() const { return m_mediaStatus; }
    [[nodiscard]] QString mediaFilePath() const { return m_mediaFilePath; }
    [[nodiscard]] QString mediaFormat() const { return m_mediaFormat; }
    [[nodiscard]] QString mediaDuration() const { return m_mediaDuration; }
    [[nodiscard]] QString mediaResolution() const { return m_mediaResolution; }
    [[nodiscard]] QString mediaVideoCodec() const { return m_mediaVideoCodec; }
    [[nodiscard]] QString mediaAudioCodec() const { return m_mediaAudioCodec; }
    [[nodiscard]] QString mediaFps() const { return m_mediaFps; }
    [[nodiscard]] QString mediaColor() const { return m_mediaColor; }

    Q_INVOKABLE void refreshGpuList();
    Q_INVOKABLE void inspectFile(const QString& fileUrlOrPath);

signals:
    void adaptersChanged();
    void mediaInfoChanged();
    void refreshingChanged();

private:
    struct ScanResult { QVariantList adapters; QVariantList encoders; };
    void startGpuRefresh(bool force);
    QFutureWatcher<ScanResult> m_refreshWatcher;
    bool m_refreshing{false};
    media::MediaProbe m_mediaProbe;

    QVariantList m_adapters;
    QVariantList m_encoderCaps;
    bool m_hasMediaInfo{false};
    QString m_mediaStatus{"Selecione um arquivo de video ou audio para inspecionar os metadados tecnicos."};
    QString m_mediaFilePath;
    QString m_mediaFormat;
    QString m_mediaDuration;
    QString m_mediaResolution;
    QString m_mediaVideoCodec;
    QString m_mediaAudioCodec;
    QString m_mediaFps;
    QString m_mediaColor;
};

}
