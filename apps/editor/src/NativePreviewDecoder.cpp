// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "NativePreviewDecoder.h"
#include "media/ColorMatrix.h"
#include "media/FrameGeometry.h"
#include "media/HdrToneMap.h"
#include <vector>
#include <QTransform>
#include "media/DecodeSession.h"
#include <filesystem>
#include <cmath>
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libswscale/swscale.h>
}
namespace editor::app {
struct NativePreviewDecoder::Impl {
    media::DecodeSession decoder;
    AVFrame* current{av_frame_alloc()}, *next{av_frame_alloc()};
    double currentSeconds{0},nextSeconds{0}; bool haveCurrent{false},haveNext{false},eof{false};
    std::string error;
    Impl(const QString& file,AVBufferRef* device) {
        const auto result=decoder.open(std::filesystem::path(file.toStdU16String()),device);
        if(!result) error=result.error();
        if(!current || !next) error="Memória insuficiente para leitura da mídia";
    }
    ~Impl() { av_frame_free(&current); av_frame_free(&next); }
};
NativePreviewDecoder::NativePreviewDecoder(QString file,AVBufferRef* device) : m(std::make_unique<Impl>(file,device)) {}
NativePreviewDecoder::~NativePreviewDecoder()=default;
core::Result<NativePreviewFrame> NativePreviewDecoder::frameAt(double seconds,std::function<bool()> canceled) {
    using Result=core::Result<NativePreviewFrame>;
    if(!m->error.empty()) return Result::error(m->error);
    const double target=seconds;
    auto read=[&](AVFrame* frame,double& time) {
        core::RationalTime pts; const auto result=m->decoder.readNextNativeFrame(frame,pts); time=pts.toSeconds(); return result;
    };
    if(!m->haveCurrent || target<m->currentSeconds-.000001 || target>(m->haveNext?m->nextSeconds:m->currentSeconds)+.75) {
        auto sought=m->decoder.seek(core::RationalTime::fromSeconds(target,m->decoder.timeBase()));
        if(!sought) return Result::error(sought.error());
        m->haveCurrent=m->haveNext=m->eof=false;
        auto result=read(m->current,m->currentSeconds);
        if(!result || !result.value()) return Result::error(result ? "Mídia sem quadro disponível" : result.error());
        m->haveCurrent=true;
    }
    for(int i=0;i<10000;++i) {
        if(canceled && canceled()) return Result::error("Leitura cancelada");
        if(!m->haveNext && !m->eof) {
            const auto result=read(m->next,m->nextSeconds);
            if(!result) return Result::error(result.error());
            m->haveNext=result.value(); m->eof=!result.value();
        }
        if(!m->haveNext || m->nextSeconds>target+.000001) {
            const auto* selected=m->haveNext && std::abs(m->nextSeconds-target)<std::abs(m->currentSeconds-target) ? m->next : m->current;
            auto frame=retainNativePreviewFrame(selected);
            if(!frame.frame) return Result::error("Falha ao reter quadro");
            return Result::ok(std::move(frame));
        }
        av_frame_unref(m->current); av_frame_move_ref(m->current,m->next);
        m->currentSeconds=m->nextSeconds; m->haveNext=false;
    }
    return Result::error("Busca excedeu o limite de quadros");
}
QImage nativePreviewImage(const NativePreviewFrame& source,QSize size) {
    if(!source.frame || !size.isValid()) return {};
    const auto* properties=source.frame.get();
    const int rotation=media::frameRotation(properties);
    const QSize scaledSize=media::swapsAxes(rotation) ? size.transposed() : size;
    AVFrame* frame=source.frame.get(); AVFrame* transferred=nullptr;
    if(frame->hw_frames_ctx) {
        transferred=av_frame_alloc();
        if(!transferred || av_hwframe_transfer_data(transferred,frame,0)<0) { av_frame_free(&transferred); return {}; }
        frame=transferred;
    }
    QImage image(scaledSize,QImage::Format_RGBA8888);
    if(media::isHdrTransfer(properties->color_trc)) {
        struct HdrHolder { SwsContext* context{}; ~HdrHolder() { sws_freeContext(context); } };
        thread_local HdrHolder hdr;
        hdr.context=sws_getCachedContext(hdr.context,frame->width,frame->height,static_cast<AVPixelFormat>(frame->format),
            scaledSize.width(),scaledSize.height(),AV_PIX_FMT_RGBA64LE,SWS_AREA|SWS_ACCURATE_RND,nullptr,nullptr,nullptr);
        if(!hdr.context) { av_frame_free(&transferred); return {}; }
        const int* hdrCoefficients=sws_getCoefficients(media::swsColorspace(properties->colorspace, properties->width, properties->height));
        sws_setColorspaceDetails(hdr.context,hdrCoefficients,properties->color_range==AVCOL_RANGE_JPEG,hdrCoefficients,1,0,1<<16,1<<16);
        std::vector<uint16_t> wide(static_cast<size_t>(scaledSize.width())*scaledSize.height()*4);
        uint8_t* widePlanes[]={reinterpret_cast<uint8_t*>(wide.data()),nullptr,nullptr,nullptr};
        int wideStrides[]={scaledSize.width()*8,0,0,0};
        const int converted=sws_scale(hdr.context,frame->data,frame->linesize,0,frame->height,widePlanes,wideStrides);
        av_frame_free(&transferred);
        if(converted<=0) return {};
        media::toneMapHdrRgba64(wide.data(),scaledSize.width(),scaledSize.height(),scaledSize.width()*8,
                                image.bits(),static_cast<int>(image.bytesPerLine()),properties->color_trc);
        if(rotation!=0) image=image.transformed(QTransform().rotate(rotation));
        return image;
    }
    const int scalerFlags=(scaledSize.width()<frame->width||scaledSize.height()<frame->height)
        ?(SWS_AREA|SWS_ACCURATE_RND):(SWS_LANCZOS|SWS_ACCURATE_RND|SWS_FULL_CHR_H_INT);
    struct ScalerHolder { SwsContext* context{}; ~ScalerHolder() { sws_freeContext(context); } };
    thread_local ScalerHolder holder;
    holder.context=sws_getCachedContext(holder.context,frame->width,frame->height,static_cast<AVPixelFormat>(frame->format),
        scaledSize.width(),scaledSize.height(),AV_PIX_FMT_RGBA,scalerFlags,nullptr,nullptr,nullptr);
    SwsContext* scaler=holder.context;
    if(!scaler) { av_frame_free(&transferred); return {}; }
    const int* coefficients=sws_getCoefficients(media::swsColorspace(properties->colorspace, properties->width, properties->height));
    sws_setColorspaceDetails(scaler,coefficients,properties->color_range==AVCOL_RANGE_JPEG,coefficients,1,0,1<<16,1<<16);
    uint8_t* planes[]={image.bits(),nullptr,nullptr,nullptr}; int strides[]={static_cast<int>(image.bytesPerLine()),0,0,0};
    const int result=sws_scale(scaler,frame->data,frame->linesize,0,frame->height,planes,strides);
    const bool interlaced=(properties->flags & AV_FRAME_FLAG_INTERLACED)!=0;
    av_frame_free(&transferred);
    if(result<=0) return {};
    if(interlaced) media::blendInterlacedRgba(image.bits(),image.width(),image.height(),static_cast<int>(image.bytesPerLine()));
    if(rotation!=0) image=image.transformed(QTransform().rotate(rotation));
    return image;
}
}
