// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "timeline/MediaAsset.h"
#include "timeline/Sequence.h"
#include "core/Result.h"
#include <string>
#include <vector>
#include <filesystem>

namespace editor::timeline {

class Project {
public:
    Project();
    explicit Project(std::string name);

    [[nodiscard]] int schemaVersion() const noexcept { return m_schemaVersion; }
    [[nodiscard]] const std::string& name() const noexcept { return m_name; }
    void setName(std::string name) { m_name = std::move(name); }

    [[nodiscard]] const std::vector<MediaAsset>& assets() const noexcept { return m_assets; }
    [[nodiscard]] std::vector<MediaAsset>& assets() noexcept { return m_assets; }

    [[nodiscard]] const std::vector<Sequence>& sequences() const noexcept { return m_sequences; }
    [[nodiscard]] std::vector<Sequence>& sequences() noexcept { return m_sequences; }

    [[nodiscard]] Sequence& activeSequence();
    [[nodiscard]] const Sequence& activeSequence() const;

    void addAsset(MediaAsset asset);
    [[nodiscard]] const MediaAsset* findAsset(const std::string& id) const;

    core::Result<void> addClipToTrack(size_t trackIndex, ClipInstance clip);
    core::Result<void> splitClip(size_t trackIndex, const std::string& clipId, const core::RationalTime& splitTime);

    [[nodiscard]] std::string toJson() const;
    static core::Result<Project> fromJson(const std::string& jsonStr);

    core::Result<void> saveToFile(const std::filesystem::path& path) const;
    static core::Result<Project> loadFromFile(const std::filesystem::path& path);

private:
    int m_schemaVersion{1};
    std::string m_name{"Novo Projeto"};
    std::vector<MediaAsset> m_assets;
    std::vector<Sequence> m_sequences;
};

}
