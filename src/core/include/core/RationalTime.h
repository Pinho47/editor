// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "core/Rational.h"
#include <cstdint>
#include <string>
#include <compare>

namespace editor::core {

enum class RoundMode {
    Nearest,
    Floor,
    Ceil
};

class RationalTime {
public:
    constexpr RationalTime() noexcept : m_ticks(0), m_timeBase(1, 1) {}
    constexpr RationalTime(int64_t ticks, const Rational& timeBase) noexcept
        : m_ticks(ticks), m_timeBase(timeBase) {}

    [[nodiscard]] constexpr int64_t ticks() const noexcept { return m_ticks; }
    [[nodiscard]] constexpr const Rational& timeBase() const noexcept { return m_timeBase; }

    [[nodiscard]] constexpr double toSeconds() const noexcept {
        return static_cast<double>(m_ticks) * m_timeBase.toDouble();
    }

    [[nodiscard]] RationalTime rescaledTo(const Rational& newTimeBase, RoundMode mode = RoundMode::Nearest) const;

    [[nodiscard]] int64_t toFrameIndex(const Rational& frameRate, RoundMode mode = RoundMode::Nearest) const;

    [[nodiscard]] std::string toTimecode(const Rational& frameRate, bool dropFrame = false) const;

    static RationalTime fromSeconds(double seconds, const Rational& timeBase);
    static RationalTime fromFrames(int64_t frames, const Rational& frameRate);

    constexpr RationalTime operator+() const noexcept { return *this; }
    constexpr RationalTime operator-() const noexcept { return RationalTime(-m_ticks, m_timeBase); }

    RationalTime operator+(const RationalTime& other) const;
    RationalTime operator-(const RationalTime& other) const;

    RationalTime& operator+=(const RationalTime& other);
    RationalTime& operator-=(const RationalTime& other);

    bool operator==(const RationalTime& other) const;
    std::strong_ordering operator<=>(const RationalTime& other) const;

    [[nodiscard]] std::string toString() const;

private:
    int64_t m_ticks;
    Rational m_timeBase;
};

std::ostream& operator<<(std::ostream& os, const RationalTime& rt);

}
