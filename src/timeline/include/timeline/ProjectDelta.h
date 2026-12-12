// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "timeline/Project.h"
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace editor::timeline {
class ProjectDelta {
    struct ClipChange { std::string id; std::optional<ClipInstance> before, after; };
    struct TrackChange {
        std::string id;
        std::optional<Track> before, after;
        std::vector<ClipChange> clips;
        std::vector<std::string> beforeOrder, afterOrder;
    };
    std::optional<Project> m_before, m_after;
    std::vector<TrackChange> m_tracks;
    std::vector<std::string> m_beforeOrder, m_afterOrder;
    size_t m_bytes{sizeof(ProjectDelta)};
    static Track metadata(const Track& source) {
        Track result; result.id = source.id; result.name = source.name; result.type = source.type;
        result.muted = source.muted; result.locked = source.locked; result.volume = source.volume;
        return result;
    }
    static std::vector<std::string> order(const std::vector<Track>& tracks) {
        std::vector<std::string> result; for (const auto& track : tracks) result.push_back(track.id); return result;
    }
public:
    ProjectDelta(const Project& before, const Project& after) {
        const auto& a = before.activeSequence(); const auto& b = after.activeSequence();
        if (before.name() != after.name() || before.assets() != after.assets()
            || before.sequences().size() != after.sequences().size() || a.id != b.id
            || a.width != b.width || a.height != b.height || a.fps != b.fps
            || a.defaultBitrateMbps != b.defaultBitrateMbps || a.name != b.name) {
            m_before = before; m_after = after;
            m_bytes += before.toJson().size() + after.toJson().size();
            return;
        }
        m_beforeOrder = order(a.tracks); m_afterOrder = order(b.tracks);
        std::unordered_map<std::string, const Track*> oldTracks, newTracks;
        for (const auto& track : a.tracks) oldTracks.emplace(track.id, &track);
        for (const auto& track : b.tracks) newTracks.emplace(track.id, &track);
        std::unordered_set<std::string> ids;
        for (const auto& track : a.tracks) ids.insert(track.id);
        for (const auto& track : b.tracks) ids.insert(track.id);
        for (const auto& id : ids) {
            TrackChange change; change.id = id;
            const auto old = oldTracks.find(id), next = newTracks.find(id);
            if (old == oldTracks.end() || next == newTracks.end()) {
                if (old != oldTracks.end()) change.before = *old->second;
                if (next != newTracks.end()) change.after = *next->second;
            } else {
                change.before = metadata(*old->second); change.after = metadata(*next->second);
                std::unordered_map<std::string, const ClipInstance*> oldClips, newClips;
                for (const auto& clip : old->second->clips) { oldClips.emplace(clip.id, &clip); change.beforeOrder.push_back(clip.id); }
                for (const auto& clip : next->second->clips) { newClips.emplace(clip.id, &clip); change.afterOrder.push_back(clip.id); }
                for (const auto& [clipId, clip] : oldClips) {
                    const auto found = newClips.find(clipId);
                    if (found == newClips.end()) change.clips.push_back({clipId, *clip, {}});
                    else if (*clip != *found->second) change.clips.push_back({clipId, *clip, *found->second});
                }
                for (const auto& [clipId, clip] : newClips)
                    if (!oldClips.contains(clipId)) change.clips.push_back({clipId, {}, *clip});
                if (change.beforeOrder == change.afterOrder) { change.beforeOrder.clear(); change.afterOrder.clear(); }
                const auto& left = *change.before; const auto& right = *change.after;
                if (change.clips.empty() && change.beforeOrder.empty() && left.name == right.name
                    && left.type == right.type && left.muted == right.muted && left.locked == right.locked && left.volume == right.volume)
                    continue;
            }
            m_bytes += sizeof(TrackChange) + change.clips.size() * sizeof(ClipChange);
            for (const auto& c : change.clips) for (const auto* value : {&c.before, &c.after})
                if (*value) m_bytes += (**value).textContent.capacity() + (**value).name.capacity() + (**value).assetId.capacity();
            for (const auto* list : {&change.beforeOrder, &change.afterOrder})
                for (const auto& key : *list) m_bytes += sizeof(std::string) + key.capacity();
            for (const auto* track : {&change.before, &change.after})
                if (*track) m_bytes += (**track).clips.size() * sizeof(ClipInstance);
            m_tracks.push_back(std::move(change));
        }
    }
    size_t memoryCost() const { return m_bytes; }
    void apply(Project& project, bool forward) const {
        if (m_before) { project = forward ? *m_after : *m_before; return; }
        auto& tracks = project.activeSequence().tracks;
        for (const auto& change : m_tracks) {
            const auto& target = forward ? change.after : change.before;
            auto found = std::find_if(tracks.begin(), tracks.end(), [&](const auto& track) { return track.id == change.id; });
            if (!target) { if (found != tracks.end()) tracks.erase(found); continue; }
            if (!change.before || !change.after) {
                if (found == tracks.end()) tracks.push_back(*target); else *found = *target;
                continue;
            }
            if (found == tracks.end()) continue;
            auto clips = std::move(found->clips); *found = *target; found->clips = std::move(clips);
            for (const auto& c : change.clips) {
                const auto& value = forward ? c.after : c.before;
                auto clip = std::find_if(found->clips.begin(), found->clips.end(), [&](const auto& entry) { return entry.id == c.id; });
                if (!value) { if (clip != found->clips.end()) found->clips.erase(clip); }
                else if (clip == found->clips.end()) found->clips.push_back(*value); else *clip = *value;
            }
            const auto& clipOrder = forward ? change.afterOrder : change.beforeOrder;
            if (!clipOrder.empty()) {
                std::unordered_map<std::string, ClipInstance> indexed;
                for (auto& clip : found->clips) indexed.emplace(clip.id, std::move(clip));
                found->clips.clear();
                for (const auto& id : clipOrder) { auto entry = indexed.find(id); if (entry != indexed.end()) found->clips.push_back(std::move(entry->second)); }
            }
        }
        const auto& trackOrder = forward ? m_afterOrder : m_beforeOrder;
        std::unordered_map<std::string, Track> indexed;
        for (auto& track : tracks) indexed.emplace(track.id, std::move(track));
        tracks.clear();
        for (const auto& id : trackOrder) { auto found = indexed.find(id); if (found != indexed.end()) tracks.push_back(std::move(found->second)); }
    }
};
}
