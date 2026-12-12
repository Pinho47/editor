// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PreparedPreview.h"
#include "DerivedMediaCache.h"
#include "TimelineCompositor.h"
#include "GpuExportRenderer.h"
#include "NativePreviewDecoder.h"
#include "export/ExportPipeline.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QThread>
#include <set>
#include <map>
#include <cmath>

namespace editor::app {
QString preparedPreviewKey(const timeline::Project& project,double start,double end,QSize size) {
    auto subset=project; subset.setName("preview");
    auto& sequence=subset.activeSequence(); std::set<std::string> assets;
    sequence.name="preview";
    sequence.tracks.erase(std::remove_if(sequence.tracks.begin(),sequence.tracks.end(),[](const auto& track) {
        return track.type!=timeline::TrackType::Video || track.muted;
    }),sequence.tracks.end());
    for(auto& track:sequence.tracks) {
        track.locked=false; track.volume=1; track.name.clear();
        track.clips.erase(std::remove_if(track.clips.begin(),track.clips.end(),[&](const auto& clip) {
            return clip.timelineStart.toSeconds()>=end || clip.timelineEnd().toSeconds()<=start;
        }),track.clips.end());
        for(auto& clip:track.clips) { clip.volume=1; clip.name.clear(); clip.linkId.clear(); if(!clip.assetId.empty()) assets.insert(clip.assetId); }
    }
    auto& media=subset.assets();
    media.erase(std::remove_if(media.begin(),media.end(),[&](const auto& asset) { return !assets.contains(asset.id); }),media.end());
    QByteArray fingerprints;
    for(auto& asset:media) {
        asset.hasAudio=false; asset.audioCodec.clear(); asset.audioChannels=asset.sampleRate=0;
        fingerprints+=DerivedMediaCache::sourceKey(QString::fromStdString(asset.filePath),"range-source-v1").toUtf8();
    }
    fingerprints+=QByteArray::fromStdString(subset.toJson());
    fingerprints+=QByteArray::number(start,'g',17)+":"+QByteArray::number(end,'g',17)+":"+QByteArray::number(size.width())+"x"+QByteArray::number(size.height())+":composition-v1";
    return QString::fromLatin1(QCryptographicHash::hash(fingerprints,QCryptographicHash::Sha256).toHex());
}
core::Result<PreparedPreviewRange> buildPreparedPreview(timeline::Project project,double start,double end,QSize size,
        bool disk,qint64 ramBudget,const std::atomic_bool& canceled,const std::atomic_bool& paused,std::function<void(double)> progress) {
    using Result=core::Result<PreparedPreviewRange>;
    PreparedPreviewRange range; range.size=size; range.fps=project.activeSequence().fps;
    range.firstFrame=static_cast<int64_t>(std::floor(start*range.fps.toDouble()));
    range.endFrame=static_cast<int64_t>(std::ceil(end*range.fps.toDouble()));
    if(!disk) {
        const qint64 frameBytes=static_cast<qint64>(size.width())*size.height()*4;
        range.endFrame=std::min<int64_t>(range.endFrame,range.firstFrame+ramBudget/std::max<qint64>(1,frameBytes));
    }
    if(range.endFrame<=range.firstFrame || !size.isValid()) return Result::error("Memória insuficiente para preparar este trecho");
    range.key=preparedPreviewKey(project,range.start(),range.end(),size);
    std::vector<QImage> images;
    if(!disk) images.reserve(range.endFrame-range.firstFrame);
    QString temporary;
    std::unique_ptr<QLockFile> lock;
    struct Cleanup { QString path; ~Cleanup() { if(!path.isEmpty()) QFile::remove(path); } } cleanup;
    exporter::ExportPipeline encoder;
    GpuExportRenderer gpu; const bool gpuAvailable=gpu.initialize(size.width(),size.height()).isOk();
    bool gpuEncoding=false;
    if(disk) {
        DerivedMediaCache::prune();
        if(!DerivedMediaCache::canGenerate()) return Result::error("Espaço insuficiente para preparar o trecho");
        QDir().mkpath(DerivedMediaCache::root());
        range.file=DerivedMediaCache::path(range.key,"mkv"); temporary=range.file+".partial.mkv"; cleanup.path=temporary;
        if(QFileInfo(range.file).isSymLink() || QFileInfo(temporary).isSymLink()) return Result::error("Caminho de cache inválido");
        lock=std::make_unique<QLockFile>(range.file+".lock");
        if(!lock->tryLock(0)) return Result::error("Trecho já está sendo preparado");
        exporter::ExportSettings settings; settings.outputPath=temporary.toUtf8().toStdString();
        settings.width=size.width(); settings.height=size.height(); settings.fps=range.fps;
        settings.enableAudio=false; settings.encoderPreference=gpuAvailable?"nvidia":"software"; settings.preferHardware=gpuAvailable;
        settings.bitrateMbps=20; settings.intraOnly=true;
        auto initialized=encoder.initialize(settings,gpuAvailable?gpu.frames():nullptr);
        if(!initialized && gpuAvailable) { settings.encoderPreference="software"; settings.preferHardware=false; initialized=encoder.initialize(settings); }
        if(!initialized) return Result::error(initialized.error());
        gpuEncoding=gpuAvailable && encoder.usedEncoderName().find("NVIDIA")!=std::string::npos;
    }
    std::map<std::string,std::unique_ptr<NativePreviewDecoder>> decoders;
    std::map<std::string,QImage> rawStills;
    std::map<std::string,QImage> stills;
    for(int64_t index=range.firstFrame;index<range.endFrame;++index) {
        while(paused.load() && !canceled.load()) QThread::msleep(20);
        if(canceled.load()) { encoder.abort(); return Result::error("Preparação de trecho cancelada"); }
        const auto time=core::RationalTime::fromFrames(index,range.fps);
        QImage composed;
        bool native=false;
        if(gpuAvailable) {
            const auto rendered=gpu.render(project,time);
            if(!rendered) { encoder.abort(); return Result::error(rendered.error()); }
            native=rendered.value();
            if(native && !(disk && gpuEncoding)) composed=gpu.readbackRgba();
        }
        std::vector<std::pair<std::string,QImage>> decoded;
        std::set<std::string> active;
        if(!native) for(const auto& layer:TimelineCompositor::collectVideoLayers(project,time)) {
            if(!layer.asset || layer.clip->isText) continue;
            const auto fit=TimelineCompositor::fitInside(layer.asset->width,layer.asset->height,size.width(),size.height());
            QImage image;
            if(timeline::isStillImagePath(layer.asset->filePath)) {
                const auto stillFit=TimelineCompositor::stillTargetSize(
                    layer.asset->width,layer.asset->height,size.width(),size.height(),layer.clip->scaleAt(time));
                const auto stillKey=layer.asset->filePath+"|"+std::to_string(stillFit.width())+"x"+std::to_string(stillFit.height());
                auto found=stills.find(stillKey);
                if(found==stills.end()) {
                    auto raw=rawStills.find(layer.asset->filePath);
                    if(raw==rawStills.end()) raw=rawStills.emplace(layer.asset->filePath,
                        TimelineCompositor::loadStillImage(layer.asset->filePath,{})).first;
                    QImage scaled=raw->second;
                    if(!scaled.isNull() && stillFit.isValid() && scaled.size()!=stillFit) {
                        scaled=scaled.scaled(stillFit,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
                    }
                    if(stills.size()>=16) stills.clear();
                    found=stills.emplace(stillKey,std::move(scaled)).first;
                }
                image=found->second;
            } else {
                const auto id=layer.clip->id+"|"+layer.asset->filePath; active.insert(id);
                auto& decoder=decoders[id];
                if(!decoder) decoder=std::make_unique<NativePreviewDecoder>(QString::fromStdString(layer.asset->filePath),nullptr);
                const auto frame=decoder->frameAt(TimelineCompositor::sourceTimeFor(*layer.clip,time).toSeconds(),[&] { return canceled.load(); });
                if(!frame) { encoder.abort(); return Result::error(frame.error()); }
                image=nativePreviewImage(frame.value(),fit);
            }
            if(image.isNull()) { encoder.abort(); return Result::error("Falha ao compor mídia do trecho"); }
            decoded.emplace_back(layer.clip->id,std::move(image));
        }
        for(auto it=decoders.begin();it!=decoders.end();) { if(!active.contains(it->first)) it=decoders.erase(it); else ++it; }
        if(!native) composed=TimelineCompositor::compositeVideoLayers(project,time,size.width(),size.height(),decoded);
        if(disk) {
            const auto result=native && gpuEncoding ? encoder.encodeNativeVideoFrame(gpu.frame(),index-range.firstFrame)
                : encoder.encodeVideoFrame(composed.constBits(),size.width(),size.height(),index-range.firstFrame);
            if(!result) { encoder.abort(); return Result::error(result.error()); }
            if(index%30==0 && !DerivedMediaCache::canGenerate()) { encoder.abort(); return Result::error("Cache pausado por falta de espaço"); }
        } else { if(composed.isNull()) return Result::error("Falha ao ler composição preparada"); images.push_back(composed); }
        if(progress) progress(static_cast<double>(index-range.firstFrame+1)/(range.endFrame-range.firstFrame));
    }
    if(canceled.load()) { encoder.abort(); return Result::error("Preparação de trecho cancelada"); }
    if(disk) {
        const auto finalized=encoder.finalize(); if(!finalized) return Result::error(finalized.error());
        if(QFileInfo::exists(range.file)) QFile::remove(range.file);
        if(!QFile::rename(temporary,range.file)) return Result::error("Falha ao publicar trecho preparado");
        cleanup.path.clear();
        const QJsonObject manifest{{"type","composition"},{"project",QString::fromStdString(project.activeSequence().id)},
            {"key",range.key},{"first",range.firstFrame},{"end",range.endFrame},{"fpsNum",range.fps.num()},
            {"fpsDen",range.fps.den()},{"width",size.width()},{"height",size.height()}};
        if(!DerivedMediaCache::write(range.key,"json",QJsonDocument(manifest).toJson(QJsonDocument::Compact))) {
            QFile::remove(range.file); return Result::error("Falha ao registrar trecho preparado");
        }
    } else range.images=std::make_shared<const std::vector<QImage>>(std::move(images));
    return Result::ok(std::move(range));
}
std::vector<PreparedPreviewRange> discoverPreparedPreviews(const timeline::Project& project) {
    std::vector<PreparedPreviewRange> result;
    const auto files=QDir(DerivedMediaCache::root()).entryInfoList({"*.json"},QDir::Files|QDir::NoSymLinks,QDir::Time);
    for(const auto& file:files) {
        const auto object=QJsonDocument::fromJson(DerivedMediaCache::read(file.completeBaseName(),"json")).object();
        if(object["type"]!="composition" || object["project"].toString()!=QString::fromStdString(project.activeSequence().id)) continue;
        const auto num=object["fpsNum"].toInteger(),den=object["fpsDen"].toInteger();
        if(num<=0 || den<=0) continue;
        PreparedPreviewRange range; range.key=object["key"].toString(); range.file=DerivedMediaCache::path(range.key,"mkv");
        range.firstFrame=object["first"].toInteger(); range.endFrame=object["end"].toInteger(); range.fps=core::Rational(num,den);
        range.size=QSize(object["width"].toInt(),object["height"].toInt());
        if(range.firstFrame<0 || range.endFrame<=range.firstFrame || !range.size.isValid() || !QFileInfo::exists(range.file)) continue;
        if(preparedPreviewKey(project,range.start(),range.end(),range.size)!=range.key) continue;
        result.push_back(range); if(result.size()==8) break;
    }
    return result;
}
}
