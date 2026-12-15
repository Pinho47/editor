// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "timeline/Project.h"
#include "core/Uuid.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <unordered_set>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace editor::timeline {

namespace {

std::string pathToUtf8(const std::filesystem::path& path) {
    const auto encoded = path.u8string();
    return std::string(encoded.begin(), encoded.end());
}

constexpr int kCurrentSchemaVersion = 1;

bool migrateProjectSchema(QJsonObject& root, int& version) {
    switch (version) {
    case 0:
        root["schemaVersion"] = 1;
        version = 1;
        return true;
    default:
        return false;
    }
}

core::Rational safeRational(int64_t num, int64_t den, bool isTimeBase = false) {
    if (den <= 0) den = 1;
    if (num <= 0 && isTimeBase) num = 1;
    return core::Rational(num, den);
}

core::Rational safeFrameRate(int64_t num, int64_t den) {
    if (num <= 0 || den <= 0) return core::Rational(30, 1);
    const double rate = static_cast<double>(num) / static_cast<double>(den);
    if (!std::isfinite(rate) || rate < 1.0 || rate > 1000.0) return core::Rational(30, 1);
    return core::Rational(num, den);
}

double finiteOr(double value, double fallback) {
    return std::isfinite(value) ? value : fallback;
}


void dropSplitTransitions(Project& project, ClipInstance& clip, double splitSeconds) {
    auto& tracks = project.activeSequence().tracks;
    const double start = clip.timelineStart.toSeconds();
    const double end = clip.timelineEnd().toSeconds();
    const bool cutsIncoming = !clip.transitionFromClipId.empty()
        && splitSeconds < start + clip.transitionInSeconds + 1e-6;
    const bool cutsOutgoing = !clip.transitionToClipId.empty()
        && splitSeconds > end - clip.transitionOutSeconds - 1e-6;
    for (auto& track : tracks) {
        for (auto& other : track.clips) {
            if (cutsIncoming && other.id == clip.transitionFromClipId && other.transitionToClipId == clip.id) {
                other.transitionToClipId.clear();
                other.transitionOutSeconds = 0.0;
            }
            if (cutsOutgoing && other.id == clip.transitionToClipId && other.transitionFromClipId == clip.id) {
                other.transitionFromClipId.clear();
                other.transitionInSeconds = 0.0;
            }
        }
    }
    if (cutsIncoming) {
        clip.transitionFromClipId.clear();
        clip.transitionInSeconds = 0.0;
    }
    if (cutsOutgoing) {
        clip.transitionToClipId.clear();
        clip.transitionOutSeconds = 0.0;
    }
}

}

Project::Project() : Project("Novo Projeto") {}

Project::Project(std::string name)
    : m_name(std::move(name)) {
    Sequence defaultSeq;
    defaultSeq.id = core::Uuid::generate();
    defaultSeq.name = "Sequencia 1";
    defaultSeq.width = 1920;
    defaultSeq.height = 1080;
    defaultSeq.fps = core::Rational(30, 1);
    defaultSeq.timeBase = core::Rational(1, 30);

    defaultSeq.defaultBitrateMbps = 50;

    Track videoTrack;
    videoTrack.id = core::Uuid::generate();
    videoTrack.name = "Vídeo 1";
    videoTrack.type = TrackType::Video;
    defaultSeq.tracks.push_back(std::move(videoTrack));

    Track audioTrack;
    audioTrack.id = core::Uuid::generate();
    audioTrack.name = "Áudio 1";
    audioTrack.type = TrackType::Audio;
    defaultSeq.tracks.push_back(std::move(audioTrack));

    m_sequences.push_back(std::move(defaultSeq));
}

Sequence& Project::activeSequence() {
    if (m_sequences.empty()) {
        m_sequences.emplace_back();
    }
    return m_sequences.front();
}

const Sequence& Project::activeSequence() const {
    if (m_sequences.empty()) {
        static const Sequence emptySeq;
        return emptySeq;
    }
    return m_sequences.front();
}

void Project::addAsset(MediaAsset asset) {
    if (asset.id.empty()) {
        asset.id = core::Uuid::generate();
    }
    m_assets.push_back(std::move(asset));
}

const MediaAsset* Project::findAsset(const std::string& id) const {
    for (const auto& a : m_assets) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

core::Result<void> Project::addClipToTrack(size_t trackIndex, ClipInstance clip) {
    auto& seq = activeSequence();
    if (trackIndex >= seq.tracks.size()) {
        return core::Result<void>::error("Indice de trilha invalido");
    }
    if (clip.id.empty()) {
        clip.id = core::Uuid::generate();
    }
    seq.tracks[trackIndex].clips.push_back(std::move(clip));
    return core::Result<void>::ok();
}

core::Result<void> Project::splitClip(size_t trackIndex, const std::string& clipId, const core::RationalTime& splitTime) {
    auto& seq = activeSequence();
    if (trackIndex >= seq.tracks.size()) {
        return core::Result<void>::error("Indice de trilha invalido");
    }

    auto& clips = seq.tracks[trackIndex].clips;
    for (auto it = clips.begin(); it != clips.end(); ++it) {
        if (it->id == clipId) {
            if (splitTime <= it->timelineStart || splitTime >= it->timelineEnd()) {
                return core::Result<void>::error("Instante de corte fora dos limites do clipe");
            }

            dropSplitTransitions(*this, *it, splitTime.toSeconds());

            core::RationalTime firstDuration = splitTime - it->timelineStart;
            core::RationalTime secondDuration = it->timelineEnd() - splitTime;

            ClipInstance secondPart = *it;
            secondPart.id = core::Uuid::generate();
            secondPart.timelineStart = splitTime;
            secondPart.duration = secondDuration;
            double speed = (it->speed > 1e-3) ? it->speed : 1.0;
            double sourceAdvanceSec = firstDuration.toSeconds() * speed;
            secondPart.sourceIn = it->sourceIn +
                core::RationalTime::fromSeconds(sourceAdvanceSec, it->sourceIn.timeBase());

            secondPart.transitionFromClipId.clear();
            secondPart.transitionInSeconds = 0.0;
            if (!secondPart.transitionToClipId.empty()) {
                for (auto& track : seq.tracks) {
                    for (auto& other : track.clips) {
                        if (other.id == secondPart.transitionToClipId
                            && other.transitionFromClipId == it->id) {
                            other.transitionFromClipId = secondPart.id;
                        }
                    }
                }
            }
            it->transitionToClipId.clear();
            it->transitionOutSeconds = 0.0;

            const double firstDurSec = firstDuration.toSeconds();
            const double secondDurSec = secondDuration.toSeconds();
            const double originalFadeIn = it->fadeInSeconds;
            const double originalFadeOut = it->fadeOutSeconds;
            it->fadeInSeconds = std::min(originalFadeIn, firstDurSec);
            it->fadeOutSeconds = std::clamp(originalFadeOut - secondDurSec, 0.0, firstDurSec);
            secondPart.fadeInSeconds = std::clamp(originalFadeIn - firstDurSec, 0.0, secondDurSec);
            secondPart.fadeOutSeconds = std::min(originalFadeOut, secondDurSec);

            it->duration = firstDuration;

            clips.insert(it + 1, secondPart);
            return core::Result<void>::ok();
        }
    }

    return core::Result<void>::error("Clipe nao encontrado na trilha informada");
}

std::string Project::toJson() const {
    QJsonObject root;
    root["schemaVersion"] = m_schemaVersion;
    root["name"] = QString::fromStdString(m_name);

    QJsonArray assetsArr;
    for (const auto& a : m_assets) {
        QJsonObject obj;
        obj["id"] = QString::fromStdString(a.id);
        obj["filePath"] = QString::fromStdString(a.filePath);
        obj["fileName"] = QString::fromStdString(a.fileName);
        obj["durationTicks"] = static_cast<qint64>(a.duration.ticks());
        obj["durationTbNum"] = static_cast<qint64>(a.duration.timeBase().num());
        obj["durationTbDen"] = static_cast<qint64>(a.duration.timeBase().den());
        obj["hasVideo"] = a.hasVideo;
        obj["hasAudio"] = a.hasAudio;
        obj["width"] = a.width;
        obj["height"] = a.height;
        obj["fpsNum"] = static_cast<qint64>(a.fps.num());
        obj["fpsDen"] = static_cast<qint64>(a.fps.den());
        obj["videoCodec"] = QString::fromStdString(a.videoCodec);
        obj["audioCodec"] = QString::fromStdString(a.audioCodec);
        obj["sampleRate"] = a.sampleRate;
        obj["audioChannels"] = a.audioChannels;
        assetsArr.append(obj);
    }
    root["assets"] = assetsArr;

    QJsonArray seqsArr;
    for (const auto& s : m_sequences) {
        QJsonObject seqObj;
        seqObj["id"] = QString::fromStdString(s.id);
        seqObj["name"] = QString::fromStdString(s.name);
        seqObj["width"] = s.width;
        seqObj["height"] = s.height;
        seqObj["fpsNum"] = static_cast<qint64>(s.fps.num());
        seqObj["fpsDen"] = static_cast<qint64>(s.fps.den());
        seqObj["timeBaseNum"] = static_cast<qint64>(s.timeBase.num());
        seqObj["timeBaseDen"] = static_cast<qint64>(s.timeBase.den());

        seqObj["defaultBitrateMbps"] = s.defaultBitrateMbps;

        QJsonArray tracksArr;
        for (const auto& t : s.tracks) {
            QJsonObject trackObj;
            trackObj["id"] = QString::fromStdString(t.id);
            trackObj["name"] = QString::fromStdString(t.name);
            trackObj["type"] = (t.type == TrackType::Video) ? "video" : "audio";
            trackObj["muted"] = t.muted;
            trackObj["locked"] = t.locked;
            trackObj["volume"] = t.volume;

            QJsonArray clipsArr;
            for (const auto& c : t.clips) {
                QJsonObject clipObj;
                clipObj["id"] = QString::fromStdString(c.id);
                clipObj["assetId"] = QString::fromStdString(c.assetId);
                clipObj["name"] = QString::fromStdString(c.name);
                clipObj["linkId"] = QString::fromStdString(c.linkId);
                clipObj["timelineStartTicks"] = static_cast<qint64>(c.timelineStart.ticks());
                clipObj["timelineStartNum"] = static_cast<qint64>(c.timelineStart.timeBase().num());
                clipObj["timelineStartDen"] = static_cast<qint64>(c.timelineStart.timeBase().den());
                clipObj["durationTicks"] = static_cast<qint64>(c.duration.ticks());
                clipObj["durationNum"] = static_cast<qint64>(c.duration.timeBase().num());
                clipObj["durationDen"] = static_cast<qint64>(c.duration.timeBase().den());
                clipObj["sourceInTicks"] = static_cast<qint64>(c.sourceIn.ticks());
                clipObj["sourceInNum"] = static_cast<qint64>(c.sourceIn.timeBase().num());
                clipObj["sourceInDen"] = static_cast<qint64>(c.sourceIn.timeBase().den());
                clipObj["speed"] = c.speed;
                clipObj["volume"] = c.volume;
                clipObj["opacity"] = c.opacity;
                clipObj["positionX"] = c.positionX;
                clipObj["positionY"] = c.positionY;
                clipObj["scale"] = c.scale;
                clipObj["zoomStart"] = c.zoomStart;
                clipObj["zoomEnd"] = c.zoomEnd;
                clipObj["zoomEasing"] = c.zoomEasing;
                clipObj["effectPreset"] = c.effectPreset;
                clipObj["vignette"] = c.vignette;
                clipObj["rotationDegrees"] = c.rotationDegrees;
                clipObj["cropLeft"] = c.cropLeft;
                clipObj["cropTop"] = c.cropTop;
                clipObj["cropRight"] = c.cropRight;
                clipObj["cropBottom"] = c.cropBottom;
                clipObj["flipHorizontal"] = c.flipHorizontal;
                clipObj["flipVertical"] = c.flipVertical;
                clipObj["colorExposure"] = c.colorExposure;
                clipObj["colorContrast"] = c.colorContrast;
                clipObj["colorSaturation"] = c.colorSaturation;
                clipObj["colorTemperature"] = c.colorTemperature;
                clipObj["fadeInSeconds"] = c.fadeInSeconds;
                clipObj["fadeOutSeconds"] = c.fadeOutSeconds;
                clipObj["transitionFromClipId"] = QString::fromStdString(c.transitionFromClipId);
                clipObj["transitionToClipId"] = QString::fromStdString(c.transitionToClipId);
                clipObj["transitionInSeconds"] = c.transitionInSeconds;
                clipObj["transitionOutSeconds"] = c.transitionOutSeconds;
                clipObj["isText"] = c.isText;
                clipObj["textContent"] = QString::fromStdString(c.textContent);
                clipObj["textFontSize"] = c.textFontSize;
                clipObj["textColor"] = QString::fromStdString(c.textColor);
                clipObj["textFontFamily"] = QString::fromStdString(c.textFontFamily);
                clipObj["textInAnimation"] = c.textInAnimation;
                clipObj["textOutAnimation"] = c.textOutAnimation;
                clipsArr.append(clipObj);
            }
            trackObj["clips"] = clipsArr;
            tracksArr.append(trackObj);
        }
        seqObj["tracks"] = tracksArr;
        seqsArr.append(seqObj);
    }
    root["sequences"] = seqsArr;

    QJsonDocument doc(root);
    return doc.toJson(QJsonDocument::Indented).toStdString();
}

core::Result<Project> Project::fromJson(const std::string& jsonStr) {
    QJsonParseError parseError{};
    QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(jsonStr), &parseError);
    if (doc.isNull() || !doc.isObject()) {
        std::string msg = "Falha ao analisar JSON do projeto";
        if (parseError.error != QJsonParseError::NoError) {
            msg += ": " + parseError.errorString().toStdString();
        }
        return core::Result<Project>::error(msg);
    }

    try {
        QJsonObject root = doc.object();
        int version = root["schemaVersion"].toInt(1);
        if (version > kCurrentSchemaVersion) {
            return core::Result<Project>::error("Projeto criado por uma versão mais nova do Editor (schema "
                + std::to_string(version) + "). Atualize o Editor para abri-lo.");
        }
        while (version < kCurrentSchemaVersion) {
            if (!migrateProjectSchema(root, version)) {
                return core::Result<Project>::error("Versao de schema nao suportada: " + std::to_string(version));
            }
        }

        Project p(root["name"].toString("Sem Titulo").toStdString());
        p.m_schemaVersion = version;
        p.m_sequences.clear();
        p.m_assets.clear();

        QJsonArray assetsArr = root["assets"].toArray();
        for (const auto& val : assetsArr) {
            QJsonObject obj = val.toObject();
            MediaAsset a;
            a.id = obj["id"].toString().toStdString();
            if (a.id.empty()) a.id = core::Uuid::generate();
            a.filePath = obj["filePath"].toString().toStdString();
            a.fileName = obj["fileName"].toString().toStdString();
            a.duration = core::RationalTime(
                obj["durationTicks"].toInteger(),
                safeRational(obj["durationTbNum"].toInteger(1), obj["durationTbDen"].toInteger(1), true)
            );
            a.hasVideo = obj["hasVideo"].toBool();
            a.hasAudio = obj["hasAudio"].toBool();
            a.width = obj["width"].toInt();
            a.height = obj["height"].toInt();
            a.fps = safeFrameRate(obj["fpsNum"].toInteger(30), obj["fpsDen"].toInteger(1));
            a.videoCodec = obj["videoCodec"].toString().toStdString();
            a.audioCodec = obj["audioCodec"].toString().toStdString();
            a.sampleRate = obj["sampleRate"].toInt();
            a.audioChannels = obj["audioChannels"].toInt();
            p.m_assets.push_back(std::move(a));
        }

        QJsonArray seqsArr = root["sequences"].toArray();
        std::unordered_set<std::string> seenClipIds;
        for (const auto& sVal : seqsArr) {
            QJsonObject sObj = sVal.toObject();
            Sequence seq;
            seq.id = sObj["id"].toString().toStdString();
            if (seq.id.empty()) seq.id = core::Uuid::generate();
            seq.name = sObj["name"].toString().toStdString();
            seq.width = std::clamp(sObj["width"].toInt(1920), 16, 16384);
            seq.height = std::clamp(sObj["height"].toInt(1080), 16, 16384);
            seq.fps = safeFrameRate(sObj["fpsNum"].toInteger(30), sObj["fpsDen"].toInteger(1));
            seq.timeBase = safeRational(sObj["timeBaseNum"].toInteger(1), sObj["timeBaseDen"].toInteger(30), true);

            seq.defaultBitrateMbps = sObj["defaultBitrateMbps"].toInt(50);

            QJsonArray tracksArr = sObj["tracks"].toArray();
            for (const auto& tVal : tracksArr) {
                QJsonObject tObj = tVal.toObject();
                Track tr;
                tr.id = tObj["id"].toString().toStdString();
                if (tr.id.empty()) tr.id = core::Uuid::generate();
                tr.name = tObj["name"].toString().toStdString();
                tr.type = (tObj["type"].toString() == "audio") ? TrackType::Audio : TrackType::Video;
                tr.muted = tObj["muted"].toBool();
                tr.locked = tObj["locked"].toBool();
                tr.volume = std::clamp(finiteOr(tObj["volume"].toDouble(1.0), 1.0), 0.0, 2.0);

                QJsonArray clipsArr = tObj["clips"].toArray();
                for (const auto& cVal : clipsArr) {
                    QJsonObject cObj = cVal.toObject();
                    ClipInstance cl;
                    cl.id = cObj["id"].toString().toStdString();
                    if (cl.id.empty()) cl.id = core::Uuid::generate();
                    cl.assetId = cObj["assetId"].toString().toStdString();
                    cl.name = cObj["name"].toString().toStdString();
                    cl.linkId = cObj["linkId"].toString("").toStdString();
                    cl.timelineStart = core::RationalTime(
                        cObj["timelineStartTicks"].toInteger(),
                        safeRational(cObj["timelineStartNum"].toInteger(1), cObj["timelineStartDen"].toInteger(1), true)
                    );
                    cl.duration = core::RationalTime(
                        cObj["durationTicks"].toInteger(),
                        safeRational(cObj["durationNum"].toInteger(1), cObj["durationDen"].toInteger(1), true)
                    );
                    cl.sourceIn = core::RationalTime(
                        cObj["sourceInTicks"].toInteger(),
                        safeRational(cObj["sourceInNum"].toInteger(1), cObj["sourceInDen"].toInteger(1), true)
                    );
                    if (cl.timelineStart.toSeconds() < 0.0 || !std::isfinite(cl.timelineStart.toSeconds())) {
                        cl.timelineStart = core::RationalTime(0, cl.timelineStart.timeBase());
                    }
                    if (cl.sourceIn.toSeconds() < 0.0 || !std::isfinite(cl.sourceIn.toSeconds())) {
                        cl.sourceIn = core::RationalTime(0, cl.sourceIn.timeBase());
                    }
                    if (!(cl.duration.toSeconds() >= 0.01) || !std::isfinite(cl.duration.toSeconds())) {
                        cl.duration = core::RationalTime::fromSeconds(0.1, core::Rational(1, 120000));
                    }
                    cl.speed = std::clamp(finiteOr(cObj["speed"].toDouble(1.0), 1.0), 0.25, 4.0);
                    cl.volume = std::clamp(finiteOr(cObj["volume"].toDouble(1.0), 1.0), 0.0, 2.0);
                    cl.opacity = std::clamp(finiteOr(cObj["opacity"].toDouble(1.0), 1.0), 0.0, 1.0);
                    cl.positionX = std::clamp(cObj["positionX"].toDouble(0.0), -10000.0, 10000.0);
                    cl.positionY = std::clamp(cObj["positionY"].toDouble(0.0), -10000.0, 10000.0);
                    cl.scale = std::clamp(cObj["scale"].toDouble(1.0), 0.05, 10.0);
                    cl.zoomStart = std::clamp(cObj["zoomStart"].toDouble(1.0), 0.05, 10.0);
                    cl.zoomEnd = std::clamp(cObj["zoomEnd"].toDouble(1.0), 0.05, 10.0);
                    cl.zoomEasing = std::clamp(cObj["zoomEasing"].toInt(1), 0, 1);
                    cl.effectPreset = std::clamp(cObj["effectPreset"].toInt(0), 0, 3);
                    cl.vignette = std::clamp(cObj["vignette"].toDouble(0.0), 0.0, 1.0);
                    cl.rotationDegrees = std::clamp(cObj["rotationDegrees"].toDouble(0.0), -360.0, 360.0);
                    cl.cropLeft = std::clamp(cObj["cropLeft"].toDouble(0.0), 0.0, 0.45);
                    cl.cropTop = std::clamp(cObj["cropTop"].toDouble(0.0), 0.0, 0.45);
                    cl.cropRight = std::clamp(cObj["cropRight"].toDouble(0.0), 0.0, 0.45);
                    cl.cropBottom = std::clamp(cObj["cropBottom"].toDouble(0.0), 0.0, 0.45);
                    cl.flipHorizontal = cObj["flipHorizontal"].toBool(false);
                    cl.flipVertical = cObj["flipVertical"].toBool(false);
                    cl.colorExposure = std::clamp(cObj["colorExposure"].toDouble(0.0), -2.0, 2.0);
                    cl.colorContrast = std::clamp(cObj["colorContrast"].toDouble(0.0), -1.0, 1.0);
                    cl.colorSaturation = std::clamp(cObj["colorSaturation"].toDouble(0.0), -1.0, 1.0);
                    cl.colorTemperature = std::clamp(cObj["colorTemperature"].toDouble(0.0), -1.0, 1.0);
                    cl.fadeInSeconds = std::clamp(finiteOr(cObj["fadeInSeconds"].toDouble(0.0), 0.0), 0.0, cl.duration.toSeconds());
                    cl.fadeOutSeconds = std::clamp(finiteOr(cObj["fadeOutSeconds"].toDouble(0.0), 0.0), 0.0, cl.duration.toSeconds());
                    cl.transitionFromClipId = cObj["transitionFromClipId"].toString().toStdString();
                    cl.transitionToClipId = cObj["transitionToClipId"].toString().toStdString();
                    cl.transitionInSeconds = std::max(0.0, finiteOr(cObj["transitionInSeconds"].toDouble(0.0), 0.0));
                    cl.transitionOutSeconds = std::max(0.0, finiteOr(cObj["transitionOutSeconds"].toDouble(0.0), 0.0));
                    cl.isText = cObj["isText"].toBool(false);
                    cl.textContent = cObj["textContent"].toString().toStdString();
                    cl.textFontSize = std::clamp(cObj["textFontSize"].toInt(48), 12, 200);
                    cl.textColor = cObj["textColor"].toString("#FFFFFF").toStdString();
                    cl.textFontFamily = cObj["textFontFamily"].toString("Segoe UI").toStdString();
                    cl.textInAnimation = std::clamp(cObj["textInAnimation"].toInt(0), 0, 6);
                    cl.textOutAnimation = std::clamp(cObj["textOutAnimation"].toInt(0), 0, 6);
                    if (!seenClipIds.insert(cl.id).second) cl.id = core::Uuid::generate();
                    tr.clips.push_back(std::move(cl));
                }
                seq.tracks.push_back(std::move(tr));
            }
            p.m_sequences.push_back(std::move(seq));
        }

        if (p.m_sequences.empty()) {
             
            Project defaults;
            p.m_sequences = std::move(defaults.m_sequences);
        }

        return core::Result<Project>::ok(std::move(p));
    } catch (const std::exception& e) {
        return core::Result<Project>::error(std::string("Erro ao carregar projeto: ") + e.what());
    }
}

core::Result<void> Project::saveToFile(const std::filesystem::path& path) const {
    std::filesystem::path tempPath = path;
    tempPath += ".tmp";

    std::string jsonStr = toJson();
    std::ofstream out(tempPath, std::ios::binary);
    if (!out.is_open()) {
        return core::Result<void>::error("Falha ao abrir arquivo temporario para escrita: " + pathToUtf8(tempPath));
    }

    out.write(jsonStr.data(), static_cast<std::streamsize>(jsonStr.size()));
    std::error_code ec;
    if (!out.good()) {
        out.close();
        std::filesystem::remove(tempPath, ec);
        return core::Result<void>::error("Falha ao gravar arquivo temporario: " + pathToUtf8(tempPath));
    }
    out.close();
    if (out.fail()) {
        std::filesystem::remove(tempPath, ec);
        return core::Result<void>::error("Falha ao fechar arquivo temporario: " + pathToUtf8(tempPath));
    }

#ifdef _WIN32
     
     
     
    if (!MoveFileExW(tempPath.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const auto winErr = GetLastError();
        std::filesystem::remove(tempPath, ec);
        return core::Result<void>::error(
            "Falha ao substituir arquivo de projeto atomicamente (Win32 " +
            std::to_string(winErr) + ")");
    }
#else
    std::filesystem::rename(tempPath, path, ec);
    if (ec) {
        const std::string renameError = ec.message();
        std::error_code cleanupError;
        std::filesystem::remove(tempPath, cleanupError);
        return core::Result<void>::error(
            "Falha ao substituir arquivo de projeto atomicamente: " + renameError);
    }
#endif

    return core::Result<void>::ok();
}

core::Result<Project> Project::loadFromFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return core::Result<Project>::error("Falha ao abrir arquivo de projeto: " + pathToUtf8(path));
    }

    std::ostringstream ss;
    ss << in.rdbuf();
    if (in.bad() || in.fail()) {
        return core::Result<Project>::error("Falha ao ler arquivo de projeto: " + pathToUtf8(path));
    }
    return fromJson(ss.str());
}

}
