// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <algorithm>

namespace editor::core {
struct PerformanceSamples {
    uint64_t count{0}; double totalMs{0}, maxMs{0};
    std::array<double,512> recent{};
    double percentile(double fraction) const {
        const auto size=std::min<uint64_t>(count,recent.size()); if(!size) return 0;
        auto ordered=recent; std::sort(ordered.begin(),ordered.begin()+size);
        return ordered[std::min<size_t>(size-1,static_cast<size_t>(fraction*size))];
    }
};
class Performance {
    std::mutex m_mutex;
    std::unordered_map<std::string,PerformanceSamples> m_samples;
public:
    static Performance& instance() { static Performance registry; return registry; }
    void record(const char* name,double ms) {
        std::lock_guard lock(m_mutex); auto& samples=m_samples[name];
        samples.recent[samples.count%samples.recent.size()]=ms; ++samples.count;
        samples.totalMs+=ms; samples.maxMs=std::max(ms,samples.maxMs);
    }
    std::unordered_map<std::string,PerformanceSamples> snapshot() {
        std::lock_guard lock(m_mutex); return m_samples;
    }
};
class PerformanceSpan {
    const char* m_name;
    std::chrono::steady_clock::time_point m_start{std::chrono::steady_clock::now()};
public:
    explicit PerformanceSpan(const char* name) : m_name(name) {}
    ~PerformanceSpan() { Performance::instance().record(m_name,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-m_start).count()); }
};
}
