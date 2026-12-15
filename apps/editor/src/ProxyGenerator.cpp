// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "DerivedMediaCache.h"
#include "media/ColorMatrix.h"
#include "media/DecodeSession.h"
#include "media/MediaProbe.h"
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QThread>
#include <cmath>
#include <algorithm>
#include <filesystem>
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}
namespace editor::app {
namespace {
struct ProxyResources {
    AVFormatContext* output{}; AVCodecContext* encoder{};
    AVFrame* native{av_frame_alloc()}, *software{av_frame_alloc()}, *scaled{av_frame_alloc()};
    AVPacket* packet{av_packet_alloc()}; SwsContext* scaler{};
    ~ProxyResources() {
        sws_freeContext(scaler); av_packet_free(&packet); av_frame_free(&native);
        av_frame_free(&software); av_frame_free(&scaled); avcodec_free_context(&encoder);
        if (output) { if (output->pb) avio_closep(&output->pb); avformat_free_context(output); }
    }
};
}
core::Result<QString> generateVideoProxy(const QString& source, const std::atomic_bool& canceled,
        const std::atomic_bool& paused, std::function<void(double)> progress) {
    using Result = core::Result<QString>;
    const QString key = DerivedMediaCache::sourceKey(source, "proxy-h264-intra-720-v2");
    const QString destination = DerivedMediaCache::path(key, "mkv");
    if (destination.isEmpty()) return Result::error("Mídia inacessível para proxy");
    if (QFileInfo::exists(destination) && !QFileInfo(destination).isSymLink()
        && QJsonDocument::fromJson(DerivedMediaCache::read(key, "json")).object().value("complete").toBool()) return Result::ok(destination);
    DerivedMediaCache::prune();
    if (!DerivedMediaCache::canGenerate()) return Result::error("Espaço insuficiente para cache de prévia");
    QDir().mkpath(DerivedMediaCache::root());
    QLockFile lock(destination + ".lock");
    if (!lock.tryLock(0)) return Result::error("Proxy já está sendo preparado");
    const QString temporary = destination + ".partial";
    if (QFileInfo(temporary).isSymLink() || QFileInfo(destination).isSymLink()) return Result::error("Caminho de cache inválido");
    struct Cleanup { QString path; ~Cleanup() { if (!path.isEmpty()) QFile::remove(path); } } cleanup{temporary};
    media::DecodeSession decoder;
    auto opened = decoder.open(std::filesystem::path(source.toStdU16String()),nullptr,false);
    if (!opened) return Result::error(opened.error());
    if (decoder.rotationDegrees() != 0 || decoder.displayWidth() != decoder.videoWidth()
        || decoder.displayHeight() != decoder.videoHeight())
        return Result::error("Mídia girada ou anamórfica usa o original");
    ProxyResources r;
    if (!r.native || !r.software || !r.scaled || !r.packet) return Result::error("Memória insuficiente para proxy");
    const auto rate = decoder.timeBase();
    const double factor = std::min({1.0, 1280.0 / std::max(1, decoder.videoWidth()), 720.0 / std::max(1, decoder.videoHeight())});
    const int width = std::max(2, static_cast<int>(decoder.videoWidth()*factor) & ~1);
    const int height = std::max(2, static_cast<int>(decoder.videoHeight()*factor) & ~1);
    const AVCodec* codec = avcodec_find_encoder_by_name("libx264");
    if (!codec) return Result::error("Encoder de proxy indisponível");
    const QByteArray encodedPath = temporary.toUtf8();
    if (avformat_alloc_output_context2(&r.output, nullptr, "matroska", encodedPath.constData()) < 0 || !r.output)
        return Result::error("Não foi possível criar o proxy");
    r.encoder = avcodec_alloc_context3(codec);
    if (!r.encoder) return Result::error("Memória insuficiente para encoder");
    r.encoder->width = width; r.encoder->height = height; r.encoder->pix_fmt = AV_PIX_FMT_YUV420P;
    r.encoder->time_base = {static_cast<int>(rate.num()), static_cast<int>(rate.den())};
    r.encoder->gop_size = 1; r.encoder->max_b_frames = 0; r.encoder->thread_count = 1;
    r.encoder->colorspace=AVCOL_SPC_BT709; r.encoder->color_primaries=AVCOL_PRI_BT709;
    r.encoder->color_trc=AVCOL_TRC_BT709; r.encoder->color_range=AVCOL_RANGE_MPEG;
    if (r.output->oformat->flags & AVFMT_GLOBALHEADER) r.encoder->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    av_opt_set(r.encoder->priv_data, "preset", "ultrafast", 0);
    av_opt_set(r.encoder->priv_data, "crf", "20", 0);
    if (avcodec_open2(r.encoder, codec, nullptr) < 0) return Result::error("Falha ao iniciar encoder de proxy");
    AVStream* stream = avformat_new_stream(r.output, nullptr);
    if (!stream || avcodec_parameters_from_context(stream->codecpar, r.encoder) < 0) return Result::error("Falha ao criar trilha de proxy");
    stream->time_base = r.encoder->time_base;
    r.output->avoid_negative_ts = AVFMT_AVOID_NEG_TS_DISABLED;
    if (avio_open(&r.output->pb, encodedPath.constData(), AVIO_FLAG_WRITE) < 0 || avformat_write_header(r.output, nullptr) < 0)
        return Result::error("Falha ao escrever cabeçalho do proxy");
    r.scaled->format = r.encoder->pix_fmt; r.scaled->width = width; r.scaled->height = height;
    if (av_frame_get_buffer(r.scaled, 32) < 0) return Result::error("Falha ao alocar quadro do proxy");
    auto drain = [&]() {
        for (;;) {
            const int result = avcodec_receive_packet(r.encoder, r.packet);
            if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) return true;
            if (result < 0) return false;
            av_packet_rescale_ts(r.packet, r.encoder->time_base, stream->time_base);
            r.packet->stream_index = stream->index;
            const int written = av_interleaved_write_frame(r.output, r.packet);
            av_packet_unref(r.packet);
            if (written < 0) return false;
        }
    };
    qint64 count = 0, previous = AV_NOPTS_VALUE;
    double first = 0, last = 0;
    while (!canceled.load()) {
        while (paused.load() && !canceled.load()) QThread::msleep(20);
        if (canceled.load()) break;
        core::RationalTime pts;
        auto decoded = decoder.readNextNativeFrame(r.native, pts);
        if (!decoded) return Result::error(decoded.error());
        if (!decoded.value()) break;
        AVFrame* input = r.native;
        if (r.native->hw_frames_ctx) {
            av_frame_unref(r.software);
            if (av_hwframe_transfer_data(r.software, r.native, 0) < 0) return Result::error("Falha na transferência para proxy");
            input = r.software;
        }
        const auto* descriptor = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(input->format));
        if (!descriptor || descriptor->flags & AV_PIX_FMT_FLAG_ALPHA || descriptor->comp[0].depth > 8
            || r.native->color_trc == AVCOL_TRC_SMPTE2084 || r.native->color_trc == AVCOL_TRC_ARIB_STD_B67)
            return Result::error("Mídia usa original para preservar cor ou transparência");
        if (count == 0 && std::abs(pts.toSeconds()) > .05)
            return Result::error("Mídia com origem temporal especial usa original");
        if (pts.ticks() <= previous && count > 0) return Result::error("Timestamps não monotônicos no original");
        previous = pts.ticks();
        r.scaler = sws_getCachedContext(r.scaler, input->width, input->height, static_cast<AVPixelFormat>(input->format),
            width, height, r.encoder->pix_fmt, SWS_AREA, nullptr, nullptr, nullptr);
        if (!r.scaler || av_frame_make_writable(r.scaled) < 0) return Result::error("Falha ao converter proxy");
        const int* inputCoefficients=sws_getCoefficients(media::swsColorspace(r.native->colorspace, r.native->width, r.native->height));
        sws_setColorspaceDetails(r.scaler,inputCoefficients,r.native->color_range==AVCOL_RANGE_JPEG,
            sws_getCoefficients(SWS_CS_ITU709),0,0,1<<16,1<<16);
        sws_scale(r.scaler, input->data, input->linesize, 0, input->height, r.scaled->data, r.scaled->linesize);
        r.scaled->pts = pts.rescaledTo(rate).ticks();
        if (avcodec_send_frame(r.encoder, r.scaled) < 0 || !drain()) return Result::error("Falha ao codificar proxy");
        if (count == 0) first = pts.toSeconds();
        last = pts.toSeconds(); ++count;
        if (count % 30 == 0) {
            if (!DerivedMediaCache::canGenerate()) return Result::error("Cache pausado por falta de espaço");
            if (progress) progress(std::clamp(last/std::max(.001,decoder.duration().toSeconds()),0.0,1.0));
        }
    }
    if (canceled.load()) return Result::error("Preparação de proxy cancelada");
    if (!count || avcodec_send_frame(r.encoder, nullptr) < 0 || !drain() || av_write_trailer(r.output) < 0)
        return Result::error("Falha ao finalizar proxy");
    avio_closep(&r.output->pb);
    media::MediaProbe probe;
    const auto verified = probe.probe(std::filesystem::path(temporary.toStdU16String()));
    if (!verified || !verified.value().hasVideo()) return Result::error("Proxy gerado não passou na verificação");
    if (canceled.load()) return Result::error("Preparação de proxy cancelada");
    if (QFileInfo::exists(destination)) QFile::remove(destination);
    if (!QFile::rename(temporary, destination)) return Result::error("Não foi possível publicar o proxy");
    cleanup.path.clear();
    const auto manifest = QJsonDocument(QJsonObject{{"complete",true},{"frames",count},{"firstPts",first},{"lastPts",last},
        {"source",source},{"width",width},{"height",height}}).toJson(QJsonDocument::Compact);
    if (!DerivedMediaCache::write(key,"json",manifest)) { QFile::remove(destination); return Result::error("Falha ao validar manifesto do proxy"); }
    return Result::ok(destination);
}
}
