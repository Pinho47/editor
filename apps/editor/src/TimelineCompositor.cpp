// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "TimelineCompositor.h"

#include <QPainter>
#include <QFont>
#include <QColor>
#include <QImageReader>
#include <algorithm>
#include <array>
#include <cmath>

namespace editor::app {

QSize TimelineCompositor::fitInside(int srcW, int srcH, int boxW, int boxH) {
    if (srcW <= 0 || srcH <= 0 || boxW <= 0 || boxH <= 0) return QSize(boxW, boxH);
    const double scale = std::min(static_cast<double>(boxW) / srcW,
                                  static_cast<double>(boxH) / srcH);
    const int w = std::max(2, static_cast<int>(std::lround(srcW * scale)) & ~1);
    const int h = std::max(2, static_cast<int>(std::lround(srcH * scale)) & ~1);
    return QSize(std::min(w, boxW), std::min(h, boxH));
}

QSize TimelineCompositor::stillTargetSize(int srcW, int srcH, int boxW, int boxH, double visualScale) {
    const QSize base = fitInside(srcW, srcH, boxW, boxH);
    const double clampedScale = std::clamp(std::isfinite(visualScale) ? visualScale : 1.0, 0.05, 4.0);
    if (std::abs(clampedScale - 1.0) < 1e-4) return base;
    const int maxW = std::clamp(std::max(srcW, boxW * 2), std::max(2, base.width()), 4096);
    const int maxH = std::clamp(std::max(srcH, boxH * 2), std::max(2, base.height()), 4096);
    const int targetBoxW = std::clamp(static_cast<int>(std::lround(boxW * clampedScale)), 2, maxW);
    const int targetBoxH = std::clamp(static_cast<int>(std::lround(boxH * clampedScale)), 2, maxH);
    return fitInside(srcW, srcH, targetBoxW, targetBoxH);
}

QSize TimelineCompositor::previewSize(int sequenceW, int sequenceH, int divisor, QSize limit) {
    sequenceW = std::max(2, sequenceW);
    sequenceH = std::max(2, sequenceH);
    if (!limit.isValid()) limit = QSize(1920, 1080);
    const QSize base = fitInside(sequenceW, sequenceH,
                                std::min(sequenceW, limit.width()), std::min(sequenceH, limit.height()));
    divisor = divisor == 2 || divisor == 4 ? divisor : 1;
    return QSize(std::max(2, (base.width() / divisor) & ~1),
                 std::max(2, (base.height() / divisor) & ~1));
}

QImage TimelineCompositor::loadStillImage(const std::string& path, QSize size) {
    QImageReader reader(QString::fromStdString(path));
    reader.setAutoTransform(true);
    reader.setQuality(100);
    QImage image = reader.read();
    if (image.isNull()) return image;
    image = image.convertToFormat(QImage::Format_RGBA8888);
    if (!size.isEmpty() && image.size() != size) {
        image = image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    return image;
}

namespace {

QImage applyColorAdjustments(const QImage& source, const timeline::ClipInstance& clip) {
    if (std::abs(clip.colorExposure) < 1e-9
        && std::abs(clip.colorContrast) < 1e-9
        && std::abs(clip.colorSaturation) < 1e-9
        && std::abs(clip.colorTemperature) < 1e-9
        && clip.effectPreset == 0 && clip.vignette < 1e-9) {
        return source;
    }

    QImage adjusted = source.convertToFormat(QImage::Format_RGBA8888);
    const double exposure = std::exp2(clip.colorExposure);
    const double contrast = 1.0 + clip.colorContrast;
    const double saturation = 1.0 + clip.colorSaturation;
    const double temperature = clip.colorTemperature * 0.18;
    std::array<double,256> redTable{}, greenTable{}, blueTable{};
    for (int channel=0;channel<256;++channel) {
        const double value=channel/255.0;
        redTable[channel]=(value*exposure+temperature-.5)*contrast+.5;
        greenTable[channel]=(value*exposure-.5)*contrast+.5;
        blueTable[channel]=(value*exposure-temperature-.5)*contrast+.5;
    }
    const bool adjustSaturation=std::abs(clip.colorSaturation)>1e-9;
    const bool vignette=clip.vignette>1e-9;
    std::vector<double> horizontal(vignette ? adjusted.width() : 0);
    for (size_t x=0;x<horizontal.size();++x) {
        const double nx=(2.0*x+1.0)/adjusted.width()-1.0;
        horizontal[x]=nx*nx;
    }
    auto byte=[](double value) -> uchar {
        if (value<=0) return 0;
        if (value>=1) return 255;
        return static_cast<uchar>(value*255.0+.5);
    };
    auto* bits=adjusted.bits();
    const qsizetype stride=adjusted.bytesPerLine();
    for (int y=0;y<adjusted.height();++y) {
        auto* pixel=bits+y*stride;
        const double ny=(2.0*y+1.0)/adjusted.height()-1.0;
        const double vertical=ny*ny;
        for (int x=0;x<adjusted.width();++x,pixel+=4) {
            double red=redTable[pixel[0]], green=greenTable[pixel[1]], blue=blueTable[pixel[2]];
            double luma=0;
            if (adjustSaturation || clip.effectPreset==1) {
                luma=.2126*red+.7152*green+.0722*blue;
                if (adjustSaturation) {
                    red=luma+(red-luma)*saturation;
                    green=luma+(green-luma)*saturation;
                    blue=luma+(blue-luma)*saturation;
                }
            }
            if (clip.effectPreset==1) {
                red=green=blue=luma;
            } else if (clip.effectPreset==2) {
                const double r=red,g=green,b=blue;
                red=.393*r+.769*g+.189*b;
                green=.349*r+.686*g+.168*b;
                blue=.272*r+.534*g+.131*b;
            } else if (clip.effectPreset==3) {
                red=1-red; green=1-green; blue=1-blue;
            }
            if (vignette) {
                const double edge=std::clamp((horizontal[x]+vertical-.2)/1.8,0.0,1.0);
                const double shade=1-clip.vignette*edge*edge*(3-2*edge);
                red*=shade; green*=shade; blue*=shade;
            }
            pixel[0]=byte(red); pixel[1]=byte(green); pixel[2]=byte(blue);
        }
    }
    return adjusted;
}

}

std::vector<VideoLayer> TimelineCompositor::collectVideoLayers(
    const timeline::Project& project, const core::RationalTime& time) {
    std::vector<VideoLayer> layers;
    const auto& seq = project.activeSequence();
    for (auto it = seq.tracks.rbegin(); it != seq.tracks.rend(); ++it) {
        const auto& trk = *it;
        if (trk.type != timeline::TrackType::Video) continue;
        if (trk.muted) continue;
        std::vector<const timeline::ClipInstance*> active;
        for (const auto& cl : trk.clips) {
            if (cl.contains(time)) active.push_back(&cl);
        }
         
         
        std::stable_sort(active.begin(), active.end(), [](const auto* left, const auto* right) {
            return left->timelineStart < right->timelineStart;
        });
        for (const auto* cl : active) {
            VideoLayer layer;
            layer.clip = cl;
            if (!cl->isText) {
                layer.asset = project.findAsset(cl->assetId);
                 
            }
            layers.push_back(layer);
        }
    }
    return layers;
}

std::vector<media::AudioClipSource> TimelineCompositor::collectAudioSources(
    const timeline::Project& project, const core::RationalTime& time) {
    std::vector<media::AudioClipSource> sources;
    const auto& seq = project.activeSequence();
    for (const auto& trk : seq.tracks) {
        if (trk.muted) continue;
         
         
        for (const auto& cl : trk.clips) {
        if (!cl.contains(time) || cl.isText) continue;
        if (std::abs(cl.speed - 1.0) > 1e-3) continue;
        if (trk.type != timeline::TrackType::Audio &&
            hasLinkedAudioCounterpart(project, cl, time)) {
            continue;
        }
        const auto* asset = project.findAsset(cl.assetId);
        if (!asset || !asset->hasAudio) continue;
        media::AudioClipSource src;
        src.clipId = cl.id;
        src.filePath = asset->filePath;
         
         
         
        src.sourceStartSec = cl.sourceIn.toSeconds();
        src.durationSec = cl.duration.toSeconds();
        src.fadeInSec = cl.fadeInSeconds;
        src.fadeOutSec = cl.fadeOutSeconds;
        src.transitionInSec = cl.transitionInSeconds;
        src.transitionOutSec = cl.transitionOutSeconds;
        src.timelineStartSec = cl.timelineStart.toSeconds();
        const double trackVol = (trk.type == timeline::TrackType::Audio) ? trk.volume : 1.0;
        src.volume = cl.volume * trackVol;
        sources.push_back(src);
        }
    }
    return sources;
}

std::vector<media::AudioClipSource> TimelineCompositor::collectAudioWindow(
        const timeline::Project& project,const core::RationalTime& time,double lookAheadSeconds) {
    auto sources=collectAudioSources(project,time);
    std::vector<core::RationalTime> starts;
    const double end=time.toSeconds()+std::max(0.0,lookAheadSeconds);
    for(const auto& track:project.activeSequence().tracks) if(!track.muted)
        for(const auto& clip:track.clips) if(!clip.isText && clip.timelineStart>time && clip.timelineStart.toSeconds()<=end)
            starts.push_back(clip.timelineStart);
    std::sort(starts.begin(),starts.end());
    for(size_t i=0;i<std::min<size_t>(8,starts.size()) && sources.size()<16;++i)
        for(const auto& source:collectAudioSources(project,starts[i]))
            if(std::none_of(sources.begin(),sources.end(),[&](const auto& existing) { return source.clipId==existing.clipId; })) sources.push_back(source);
    return sources;
}

core::RationalTime TimelineCompositor::sourceTimeFor(
    const timeline::ClipInstance& clip, const core::RationalTime& timelineTime) {
    const double speed = (clip.speed > 0.001) ? clip.speed : 1.0;
    core::RationalTime elapsed = timelineTime - clip.timelineStart;
    if (elapsed.toSeconds() < 0.0) {
        return clip.sourceIn;
    }
    if (std::abs(speed - 1.0) < 1e-9) {
        return clip.sourceIn + elapsed;
    }
     
    const double srcOffsetSec = elapsed.toSeconds() * speed;
    core::RationalTime offset = core::RationalTime::fromSeconds(srcOffsetSec, clip.sourceIn.timeBase());
    return clip.sourceIn + offset;
}

namespace {

double smoothstep01(double value) {
    value = std::clamp(value, 0.0, 1.0);
    return value * value * (3.0 - 2.0 * value);
}

}

TimelineCompositor::TextDrawState TimelineCompositor::textDrawState(
        const timeline::ClipInstance& clip, double localSeconds,
        double canvasW, double canvasH) {
    TextDrawState st;
    const int inAnim = std::clamp(clip.textInAnimation, 0, 6);
    const int outAnim = std::clamp(clip.textOutAnimation, 0, 6);
    const double dur = std::max(0.001, clip.duration.toSeconds());
    const double kAnim = timeline::kTextAnimationSeconds;

    int anim = 0;
    bool entering = true;
    double eased = 1.0;
    if (inAnim > 0 && localSeconds >= 0.0 && localSeconds < kAnim) {
        anim = inAnim;
        entering = true;
        eased = smoothstep01(localSeconds / kAnim);
    } else if (outAnim > 0 && dur > kAnim && localSeconds > dur - kAnim) {
        anim = outAnim;
        entering = false;
        eased = smoothstep01((localSeconds - (dur - kAnim)) / kAnim);
    }

    switch (anim) {
    case 1:
        st.alpha = entering ? eased : 1.0 - eased;
        break;
    case 2:
        st.dy = entering ? (1.0 - eased) * canvasH * 0.12
                         : eased * canvasH * 0.12;
        break;
    case 3:
        st.dy = -(entering ? (1.0 - eased) : eased) * canvasH * 0.12;
        break;
    case 4:
        st.dx = -(entering ? (1.0 - eased) : eased) * canvasW * 0.15;
        break;
    case 5:
        st.dx = (entering ? (1.0 - eased) : eased) * canvasW * 0.15;
        break;
    case 6:
        st.scale = entering ? 0.55 + 0.45 * eased : 1.0 + 0.45 * eased;
        st.alpha = entering ? eased : 1.0 - eased;
        break;
    default:
        break;
    }
    return st;
}

void TimelineCompositor::drawTextClip(QPainter& painter, const QRectF& canvas,
                                      const timeline::ClipInstance& clip,
                                      double localSeconds, double extraAlpha, QSize referenceSize) {
    const TextDrawState state = textDrawState(clip, localSeconds,
                                              canvas.width(), canvas.height());
    const double alpha = std::clamp(extraAlpha * state.alpha, 0.0, 1.0);
    if (alpha <= 0.002) return;

    const QFont font(
        QString::fromStdString(clip.textFontFamily),
        std::max(8, static_cast<int>(clip.textFontSize * canvas.height() / 720)),
        QFont::Bold);
    painter.save();
    painter.setFont(font);
    painter.setPen(QColor(QString::fromStdString(clip.textColor)));
    painter.setOpacity(alpha);
    painter.translate(canvas.center().x() + state.dx + clip.positionX * canvas.width() / std::max(1, referenceSize.width()),
                      canvas.center().y() + state.dy + clip.positionY * canvas.height() / std::max(1, referenceSize.height()));
    painter.scale(state.scale * clip.scale, state.scale * clip.scale);
    painter.translate(-canvas.width() * 0.5, -canvas.height() * 0.5);
    painter.drawText(canvas, Qt::AlignCenter, QString::fromStdString(clip.textContent));
    painter.restore();
}

QRectF TimelineCompositor::textBounds(const QRectF& canvas, const timeline::ClipInstance& clip,
                                     double localSeconds, QSize referenceSize) {
    const QFont font(QString::fromStdString(clip.textFontFamily),
        std::max(8, static_cast<int>(clip.textFontSize * canvas.height() / 720)), QFont::Bold);
    const QFontMetricsF metrics(font);
    const QRectF bounds = metrics.boundingRect(canvas, Qt::AlignCenter, QString::fromStdString(clip.textContent));
    const auto state = textDrawState(clip, localSeconds, canvas.width(), canvas.height());
    QTransform transform;
    transform.translate(canvas.center().x() + state.dx + clip.positionX * canvas.width() / std::max(1, referenceSize.width()),
                        canvas.center().y() + state.dy + clip.positionY * canvas.height() / std::max(1, referenceSize.height()));
    transform.scale(state.scale * clip.scale, state.scale * clip.scale);
    transform.translate(-canvas.width() * 0.5, -canvas.height() * 0.5);
    return transform.mapRect(bounds);
}

void TimelineCompositor::overlayTextLayers(QImage& canvas,
                                           const timeline::Project& project,
                                           const core::RationalTime& time) {
    auto layers = collectVideoLayers(project, time);
    bool hasText = false;
    for (const auto& l : layers) {
        if (l.clip && l.clip->isText) {
            hasText = true;
            break;
        }
    }
    if (!hasText) return;
    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    for (const auto& l : layers) {
        const auto* cl = l.clip;
        if (!cl || !cl->isText) continue;
        const double op = cl->opacityAt(time);
        if (op <= 0.001) continue;
        const double localSec = (time - cl->timelineStart).toSeconds();
        const auto& seq = project.activeSequence();
        drawTextClip(p, canvas.rect(), *cl, localSec, op, QSize(seq.width, seq.height));
    }
    p.end();
}

QImage TimelineCompositor::compositeVideoLayers(
    const timeline::Project& project,
    const core::RationalTime& time,
    int targetW, int targetH,
    const std::vector<std::pair<std::string, QImage>>& decodedFrames, QImage* background) {
    QImage canvas(targetW, targetH, QImage::Format_RGBA8888);
    canvas.fill(Qt::black);
    auto layers = collectVideoLayers(project, time);
    if (layers.empty()) {
        return canvas;
    }
    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    for (const auto& l : layers) {
        const auto* cl = l.clip;
        if (!cl || cl->isText) continue;  
        if (!l.asset || !l.asset->hasVideo) continue;
        auto it = std::find_if(decodedFrames.begin(), decodedFrames.end(),
                               [&](const auto& kv) { return kv.first == cl->id; });
        if (it == decodedFrames.end() || it->second.isNull()) continue;
        const double op = cl->opacityAt(time);
        if (op <= 0.001) continue;
        const QImage colorAdjusted = applyColorAdjustments(it->second, *cl);
        const QSize fit = fitInside(colorAdjusted.width(), colorAdjusted.height(), targetW, targetH);
        const QRectF picture((targetW - fit.width()) * 0.5, (targetH - fit.height()) * 0.5,
                             fit.width(), fit.height());
        p.save();
        p.setOpacity(op);
        const auto& sequence = project.activeSequence();
        const double offsetX = cl->positionX * targetW / std::max(1, sequence.width);
        const double offsetY = cl->positionY * targetH / std::max(1, sequence.height);
        p.translate(targetW * 0.5 + offsetX, targetH * 0.5 + offsetY);
        p.rotate(cl->rotationDegrees);
        const double visualScale = cl->scaleAt(time);
        p.scale(visualScale, visualScale);
        p.scale(cl->flipHorizontal ? -1.0 : 1.0, cl->flipVertical ? -1.0 : 1.0);
        p.translate(-targetW * 0.5, -targetH * 0.5);
        const qreal cropX = picture.x() + picture.width() * cl->cropLeft;
        const qreal cropY = picture.y() + picture.height() * cl->cropTop;
        const qreal cropW = picture.width() * (1.0 - cl->cropLeft - cl->cropRight);
        const qreal cropH = picture.height() * (1.0 - cl->cropTop - cl->cropBottom);
        p.setClipRect(QRectF(cropX, cropY, cropW, cropH), Qt::IntersectClip);
        p.drawImage(picture, colorAdjusted);
        p.restore();
    }
    p.end();
    if (background) *background = canvas;
    overlayTextLayers(canvas, project, time);
    return canvas;
}

bool TimelineCompositor::hasLinkedAudioCounterpart(
    const timeline::Project& project, const timeline::ClipInstance& clip,
    const core::RationalTime& time) {
    if (clip.linkId.empty() || clip.isText) return false;
    const auto& seq = project.activeSequence();
    for (const auto& trk : seq.tracks) {
        if (trk.type != timeline::TrackType::Audio) continue;
        for (const auto& c : trk.clips) {
             
             
            if (c.id != clip.id && c.linkId == clip.linkId && c.contains(time)) {
                return true;
            }
        }
    }
    return false;
}

QString TimelineCompositor::signatureOfActiveAudio(
    const timeline::Project& project, const core::RationalTime& time) {
    const auto& seq = project.activeSequence();
    QString sig;
    for (const auto& trk : seq.tracks) {
        if (trk.muted) continue;
        for (const auto& cl : trk.clips) {
            if (!cl.contains(time) || cl.isText) continue;
            if (trk.type != timeline::TrackType::Audio &&
                hasLinkedAudioCounterpart(project, cl, time)) {
                continue;
            }
            const auto* asset = project.findAsset(cl.assetId);
            if (asset && asset->hasAudio) {
                sig += QString::fromStdString(cl.id) + "|";
            }
        }
    }
    return sig;
}

}
