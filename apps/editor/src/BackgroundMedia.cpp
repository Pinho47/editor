// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "BackgroundMedia.h"
#include "DerivedMediaCache.h"
#include "timeline/Project.h"
#include "media/MediaProbe.h"
#include "media/DecodeSession.h"
#include "core/Uuid.h"
#include <QImageReader>
#include <QImage>
#include <QBuffer>
#include <QFileInfo>
#include <filesystem>

namespace editor::app {
core::Result<timeline::MediaAsset> probeMediaAsset(const QString& path) {
    using Result = core::Result<timeline::MediaAsset>;
    const QString key = DerivedMediaCache::sourceKey(path, "metadata-v2");
    if (key.isEmpty()) return Result::error("Arquivo não encontrado ou sem acesso");
    const auto cached = DerivedMediaCache::read(key, "json");
    if (!cached.isEmpty()) {
        auto project = timeline::Project::fromJson(cached.toStdString());
        if (project && project.value().assets().size() == 1) {
            auto asset = project.value().assets().front(); asset.id = core::Uuid::generate();
            return Result::ok(std::move(asset));
        }
    }
    const std::filesystem::path fsPath(path.toStdU16String());
    const auto encoded = fsPath.u8string();
    timeline::MediaAsset asset;
    asset.id = core::Uuid::generate(); asset.filePath = std::string(encoded.begin(), encoded.end());
    asset.fileName = QFileInfo(path).fileName().toUtf8().toStdString();
    if (timeline::isStillImagePath(asset.filePath)) {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        QSize size = reader.size();
        if (size.isValid() && (reader.transformation() & QImageIOHandler::TransformationRotate90)) {
            size.transpose();
        }
        if (!size.isValid()) {
            const QImage decoded = reader.read();
            size = decoded.size();
        }
        if (!size.isValid()) return Result::error("Imagem inválida");
        asset.hasVideo = true; asset.width = size.width(); asset.height = size.height();
        asset.fps = core::Rational(30,1); asset.videoCodec = "image";
        asset.duration = core::RationalTime::fromSeconds(5, core::Rational(1,120000));
    } else {
        media::MediaProbe probe;
        const auto result = probe.probe(fsPath);
        if (!result) return Result::error(result.error());
        const auto& info = result.value();
        asset.duration = info.duration; asset.hasVideo = info.hasVideo(); asset.hasAudio = info.hasAudio();
        if (const auto* v = info.primaryVideo()) {
            asset.width = v->displayWidth > 0 ? v->displayWidth : v->width;
            asset.height = v->displayHeight > 0 ? v->displayHeight : v->height;
            asset.fps = v->fps; asset.videoCodec = v->codecName;
        }
        if (const auto* a = info.primaryAudio()) { asset.audioCodec = a->codecName; asset.sampleRate = a->sampleRate; asset.audioChannels = a->channels; }
    }
    timeline::Project metadata("metadata"); metadata.addAsset(asset);
    DerivedMediaCache::write(key,"json",QByteArray::fromStdString(metadata.toJson()));
    return Result::ok(std::move(asset));
}
QString buildMediaThumbnail(const QString& path) {
    const QString key = DerivedMediaCache::sourceKey(path,"thumbnail-320-v2");
    const auto cached = DerivedMediaCache::read(key,"png");
    const QString destination = DerivedMediaCache::path(key,"png");
    if (!cached.isEmpty()) return destination;
    QImage image;
    if (timeline::isStillImagePath(path.toUtf8().toStdString())) {
        QImageReader reader(path); reader.setAutoTransform(true); reader.setQuality(100);
        const QImage full = reader.read();
        if (!full.isNull()) image = full.scaled(320, 180, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    } else {
        media::DecodeSession decoder;
        if (!decoder.open(std::filesystem::path(path.toStdU16String()), nullptr, false)) return {};
        const QSize size = QSize(decoder.displayWidth(),decoder.displayHeight()).scaled(320,180,Qt::KeepAspectRatio);
        if (!size.isValid()) return {};
        image = QImage(size,QImage::Format_RGBA8888); core::RationalTime pts;
        const auto read = decoder.readNextVideoFrameDirect(size.width(),size.height(),image.bits(),image.bytesPerLine(),pts);
        if (!read || !read.value()) return {};
    }
    if (image.isNull()) return {};
    QByteArray data; QBuffer buffer(&data); buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer,"PNG") || !DerivedMediaCache::write(key,"png",data)) return {};
    return destination;
}
}
