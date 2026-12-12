// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <QAbstractListModel>
#include <QVariantMap>
#include <QVariantList>
#include <QHash>
#include <QSet>
#include <cmath>
#include <algorithm>
#include <limits>
#include <unordered_map>
#include "timeline/Project.h"

namespace editor::app {
inline QVariantMap timelineClipMap(const timeline::ClipInstance& clip,timeline::TrackType trackType,const timeline::MediaAsset* asset) {
    const double speed=std::max(.001,clip.speed);
    const bool bounded=asset && !clip.isText;
    const bool still=asset && timeline::isStillImagePath(asset->filePath);
    return {{"id",QString::fromStdString(clip.id)},{"assetId",QString::fromStdString(clip.assetId)},
        {"assetDurationSeconds",asset?asset->duration.toSeconds():clip.duration.toSeconds()},
        {"name",QString::fromStdString(clip.name)},{"startSeconds",clip.timelineStart.toSeconds()},
        {"durationSeconds",clip.duration.toSeconds()},{"endSeconds",clip.timelineEnd().toSeconds()},
        {"sourceInSeconds",clip.sourceIn.toSeconds()},{"speed",clip.speed},
        {"trimLeadSeconds",bounded?clip.sourceIn.toSeconds()/speed:36000.0},
        {"trimTailSeconds",bounded&&!still?std::max(0.0,(asset->duration.toSeconds()-clip.sourceIn.toSeconds())/speed-clip.duration.toSeconds()):36000.0},
        {"opacity",clip.opacity},{"volume",clip.volume},{"fadeInSeconds",clip.fadeInSeconds},{"fadeOutSeconds",clip.fadeOutSeconds},
        {"transitionInSeconds",clip.transitionInSeconds},{"transitionOutSeconds",clip.transitionOutSeconds},
        {"transitionFromClipId",QString::fromStdString(clip.transitionFromClipId)},
        {"transitionToClipId",QString::fromStdString(clip.transitionToClipId)},{"isText",clip.isText},
        {"linkId",QString::fromStdString(clip.linkId)},{"textContent",QString::fromStdString(clip.textContent)},
        {"textFontSize",clip.textFontSize},{"type",clip.isText?"text":trackType==timeline::TrackType::Video?"video":"audio"}};
}
class StableTimelineRows : public QAbstractListModel {
public:
    explicit StableTimelineRows(QObject* parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex& index, int role) const override {
        return index.isValid() && index.row() < m_rows.size() && role == Qt::UserRole
            ? QVariant(m_rows[index.row()]) : QVariant{};
    }
    QHash<int,QByteArray> roleNames() const override { return {{Qt::UserRole, "modelData"}}; }
    void sync(const QVariantList& rows) {
        for (int i = 0; i < rows.size(); ++i) {
            const auto next = rows[i].toMap();
            const QString id = next.value("id").toString();
            if (i >= m_rows.size() || m_rows[i].value("id").toString() != id) {
                int found = i + 1;
                while (found < m_rows.size() && m_rows[found].value("id").toString() != id) ++found;
                if (found < m_rows.size()) {
                    beginMoveRows({}, found, found, {}, i);
                    m_rows.move(found, i);
                    endMoveRows();
                } else {
                    beginInsertRows({}, i, i); m_rows.insert(i, next); endInsertRows();
                }
            }
            if (m_rows[i] != next) { m_rows[i] = next; emit dataChanged(index(i), index(i), {Qt::UserRole}); }
        }
        if (m_rows.size() > rows.size()) {
            beginRemoveRows({}, rows.size(), m_rows.size() - 1);
            m_rows.erase(m_rows.begin() + rows.size(), m_rows.end()); endRemoveRows();
        }
    }
private:
    QList<QVariantMap> m_rows;
};

class TimelineTrackModel : public StableTimelineRows {
public:
    using StableTimelineRows::StableTimelineRows;
    void setViewport(double start, double end, QString selected, QString linked) {
        if (!std::isfinite(start) || !std::isfinite(end) || end < start) return;
        constexpr double pad = 4.0;
        if (m_hasViewport && selected == m_selected && linked == m_linked
            && start >= m_start + 1.0 && end <= m_end - 1.0
            && (start > 0.0 || m_start == 0.0)) {
            return;
        }
        m_hasViewport = true;
        m_start = std::max(0.0, start - pad); m_end = end + pad;
        m_selected = std::move(selected); m_linked = std::move(linked);
        if(m_project) synchronizeProject(*m_project,false); else syncTracks(m_tracks);
    }
    void synchronizeProject(const timeline::Project& project,bool rebuildAssets=true) {
        m_project=&project;
        if(rebuildAssets) {
            m_assetIndex.clear(); for(const auto& asset:project.assets()) m_assetIndex.emplace(asset.id,&asset);
            m_intervals.clear();
            for(const auto& track:project.activeSequence().tracks) {
                auto& intervals=m_intervals[track.id];
                for(size_t i=0;i<track.clips.size();++i) {
                    const auto& clip=track.clips[i]; intervals.entries.push_back({&clip,i}); intervals.byId.emplace(clip.id,&clip);
                }
                std::stable_sort(intervals.entries.begin(),intervals.entries.end(),[](const auto& a,const auto& b) { return a.clip->timelineStart<b.clip->timelineStart; });
                double maximum=0;
                for(const auto& entry:intervals.entries) { maximum=std::max(maximum,entry.clip->timelineEnd().toSeconds()); intervals.maximumEnds.push_back(maximum); }
            }
        }
        QVariantList rows; int index=0;
        const auto selected=m_selected.toStdString(),linked=m_linked.toStdString();
        for(const auto& track:project.activeSequence().tracks) {
            QVariantList clips;
            const auto& intervals=m_intervals[track.id];
            std::vector<Entry> visible;
            auto end=std::upper_bound(intervals.entries.begin(),intervals.entries.end(),m_end,
                [](double time,const Entry& entry) { return time<entry.clip->timelineStart.toSeconds(); });
            for(auto it=end;it!=intervals.entries.begin();) {
                --it; const size_t offset=it-intervals.entries.begin();
                if(intervals.maximumEnds[offset]<m_start) break;
                if(it->clip->timelineEnd().toSeconds()>=m_start) visible.push_back(*it);
            }
            for(const auto& id:{selected,linked}) {
                const auto found=intervals.byId.find(id);
                if(found!=intervals.byId.end() && std::none_of(visible.begin(),visible.end(),[&](const Entry& entry) { return entry.clip==found->second; }))
                    visible.push_back({found->second,static_cast<size_t>(found->second-track.clips.data())});
            }
            std::sort(visible.begin(),visible.end(),[](const Entry& a,const Entry& b) { return a.order<b.order; });
            for(const auto& entry:visible) {
                const auto& clip=*entry.clip;
                const auto found=m_assetIndex.find(clip.assetId);
                clips.append(timelineClipMap(clip,track.type,found==m_assetIndex.end()?nullptr:found->second));
            }
            rows.append(QVariantMap{{"id",QString::fromStdString(track.id)},{"index",index++},{"name",QString::fromStdString(track.name)},
                {"type",track.type==timeline::TrackType::Video?"video":"audio"},{"muted",track.muted},{"locked",track.locked},{"clips",clips}});
        }
        syncTracks(rows);
    }
    void syncTracks(const QVariantList& tracks) {
        m_tracks = tracks;
        QVariantList rows;
        QSet<QString> retained;
        for (const auto& entry : tracks) {
            auto track = entry.toMap(); const auto id = track["id"].toString();
            retained.insert(id);
            auto* model = m_clips.value(id, nullptr);
            if (!model) { model = new StableTimelineRows(this); m_clips.insert(id, model); }
            QVariantList visible;
            for (const auto& clip : track["clips"].toList()) {
                const auto map = clip.toMap(); const auto clipId = map["id"].toString();
                if (clipId == m_selected || clipId == m_linked
                    || (map["endSeconds"].toDouble() >= m_start && map["startSeconds"].toDouble() <= m_end))
                    visible.append(clip);
            }
            model->sync(visible);
            track.remove("clips");
            track["clipsModel"] = QVariant::fromValue(static_cast<QAbstractItemModel*>(model));
            rows.append(track);
        }
        sync(rows);
        for (auto it = m_clips.begin(); it != m_clips.end();) {
            if (!retained.contains(it.key())) { it.value()->deleteLater(); it = m_clips.erase(it); }
            else ++it;
        }
    }
private:
    struct Entry { const timeline::ClipInstance* clip; size_t order; };
    struct Intervals {
        std::vector<Entry> entries;
        std::vector<double> maximumEnds;
        std::unordered_map<std::string,const timeline::ClipInstance*> byId;
    };
    QVariantList m_tracks;
    QHash<QString, StableTimelineRows*> m_clips;
    double m_start{0}, m_end{60};
    bool m_hasViewport{false};
    QString m_selected, m_linked;
    const timeline::Project* m_project{};
    std::unordered_map<std::string,const timeline::MediaAsset*> m_assetIndex;
    std::unordered_map<std::string,Intervals> m_intervals;
};
}
