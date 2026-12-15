// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "UpdateManifest.h"
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QTimer>
#include <QSaveFile>
#include <QPointer>
#include <functional>
#include <memory>

namespace editor::update {
struct UpdateConfig {
    QString repository;
    QByteArray publicKey;
    QString currentVersion;
    QString cacheDirectory;
    bool installed = false;
};
class UpdateService final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString version READ version NOTIFY changed)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString notes READ notes NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(bool automaticDownloads READ automaticDownloads WRITE setAutomaticDownloads NOTIFY changed)
    Q_PROPERTY(bool exporting READ exporting WRITE setExporting NOTIFY changed)
public:
    using SignatureVerifier = std::function<bool(const QByteArray&, const QByteArray&, const QByteArray&)>;
    explicit UpdateService(UpdateConfig config, QObject* parent = nullptr,
        QNetworkAccessManager* network = nullptr, SignatureVerifier verifier = verifySignature,
        QString settingsFile = {});
    bool available() const { return m_available; }
    QString state() const { return m_state; }
    QString message() const { return m_message; }
    QString version() const { return m_manifest.version; }
    QString currentVersion() const { return m_config.currentVersion; }
    QString notes() const { return m_notes; }
    double progress() const { return m_progress; }
    bool automaticDownloads() const;
    void setAutomaticDownloads(bool enabled);
    bool exporting() const { return m_exporting; }
    void setExporting(bool exporting);
    Q_INVOKABLE void check(bool manual = true);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void retry();
    Q_INVOKABLE void prepareInstall();
    Q_INVOKABLE void abortInstall();
    Q_INVOKABLE void start();
signals:
    void changed();
    void helperReady();
private:
    void status(const QString& state, const QString& message);
    void fetch(QUrl url, qsizetype limit, std::function<void(QByteArray)> done);
    void request(QUrl url, int redirects, qsizetype limit, std::function<void(QByteArray)> done);
    void download();
    void fail(const QString& error);
    UpdateConfig m_config;
    QNetworkAccessManager* m_network;
    SignatureVerifier m_verify;
    std::unique_ptr<QSettings> m_settings;
    bool m_available = false, m_exporting = false, m_cancelled = false, m_manual = false;
    bool m_retryDownload = false, m_startupCheck = false;
    QString m_state = "disabled", m_message, m_notes, m_attempt;
    QUrl m_downloadUrl;
    QByteArray m_manifestBytes, m_signature;
    Manifest m_manifest;
    double m_progress = 0;
    QPointer<QNetworkReply> m_reply;
    QTimer m_schedule;
};
}
