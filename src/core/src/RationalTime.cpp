// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/RationalTime.h"
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace editor::core {

namespace {

int64_t divRound(int64_t num, int64_t den, RoundMode mode) {
    if (den == 0) throw std::invalid_argument("Division by zero in divRound");
    if (den < 0) {
        num = -num;
        den = -den;
    }
    switch (mode) {
    case RoundMode::Floor:
        if (num >= 0) return num / den;
        return (num - den + 1) / den;
    case RoundMode::Ceil:
        if (num >= 0) return (num + den - 1) / den;
        return num / den;
    case RoundMode::Nearest:
    default:
        if (num >= 0) return (num + den / 2) / den;
        return (num - den / 2) / den;
    }
}

inline uint64_t absU64(int64_t v) noexcept {
    return v < 0 ? (v == INT64_MIN ? (static_cast<uint64_t>(1) << 63)
                                  : static_cast<uint64_t>(-v))
                 : static_cast<uint64_t>(v);
}

inline bool mulWouldOverflow(int64_t a, int64_t b) noexcept {
    if (a == 0 || b == 0) return false;
    uint64_t aa = absU64(a);
    uint64_t bb = absU64(b);
    return aa > static_cast<uint64_t>(INT64_MAX) / bb;
}

 
 
 
int64_t mulDivRound(int64_t ticks, int64_t num, int64_t den, RoundMode mode) {
     
    if (num == 0 || ticks == 0) return 0;
    if (num == den) return ticks;
    int64_t q = ticks / den;
    int64_t r = ticks % den;
     
    if (mulWouldOverflow(q, num)) {
        long double approx = static_cast<long double>(ticks) *
                             static_cast<long double>(num) /
                             static_cast<long double>(den);
        if (mode == RoundMode::Floor) return static_cast<int64_t>(std::floor(approx));
        if (mode == RoundMode::Ceil) return static_cast<int64_t>(std::ceil(approx));
        return static_cast<int64_t>(std::llround(approx));
    }
    int64_t base = q * num;
     
    if (mulWouldOverflow(r, num)) {
        long double approx = static_cast<long double>(ticks) *
                             static_cast<long double>(num) /
                             static_cast<long double>(den);
        if (mode == RoundMode::Floor) return static_cast<int64_t>(std::floor(approx));
        if (mode == RoundMode::Ceil) return static_cast<int64_t>(std::ceil(approx));
        return static_cast<int64_t>(std::llround(approx));
    }
    int64_t rn = r * num;
    int64_t frac = divRound(rn, den, mode);
     
    if ((frac > 0 && base > INT64_MAX - frac) ||
        (frac < 0 && base < INT64_MIN - frac)) {
        long double approx = static_cast<long double>(ticks) *
                             static_cast<long double>(num) /
                             static_cast<long double>(den);
        if (mode == RoundMode::Floor) return static_cast<int64_t>(std::floor(approx));
        if (mode == RoundMode::Ceil) return static_cast<int64_t>(std::ceil(approx));
        return static_cast<int64_t>(std::llround(approx));
    }
    return base + frac;
}

}

RationalTime RationalTime::rescaledTo(const Rational& newTimeBase, RoundMode mode) const {
    if (m_timeBase == newTimeBase) {
        return *this;
    }

    Rational ratio = m_timeBase * newTimeBase.inverted();
    int64_t newTicks = mulDivRound(m_ticks, ratio.num(), ratio.den(), mode);
    return RationalTime(newTicks, newTimeBase);
}

int64_t RationalTime::toFrameIndex(const Rational& frameRate, RoundMode mode) const {

    Rational frameDuration = frameRate.inverted();
    return rescaledTo(frameDuration, mode).ticks();
}

std::string RationalTime::toTimecode(const Rational& frameRate, bool dropFrame) const {
    int64_t totalFrames = toFrameIndex(frameRate, RoundMode::Nearest);
    if (totalFrames < 0) totalFrames = 0;

    int fpsInt = static_cast<int>(std::round(frameRate.toDouble()));
    if (fpsInt <= 0) fpsInt = 30;

    if (dropFrame && (fpsInt == 30 || fpsInt == 60)) {

        int dropFrames = (fpsInt == 30) ? 2 : 4;
        int framesPer10Min = fpsInt * 60 * 10 - dropFrames * 9;
        int framesPerMinute = fpsInt * 60 - dropFrames;

        int64_t d = totalFrames / framesPer10Min;
        int64_t m = totalFrames % framesPer10Min;

        int64_t frameNumber = totalFrames;
        if (m > dropFrames) {
            frameNumber += dropFrames * 9 * d + dropFrames * ((m - dropFrames) / framesPerMinute);
        } else {
            frameNumber += dropFrames * 9 * d;
        }

        int ff = static_cast<int>(frameNumber % fpsInt);
        int ss = static_cast<int>((frameNumber / fpsInt) % 60);
        int mm = static_cast<int>(((frameNumber / fpsInt) / 60) % 60);
        int hh = static_cast<int>(((frameNumber / fpsInt) / 60) / 60);

        std::ostringstream oss;
        oss << std::setfill('0')
            << std::setw(2) << hh << ":"
            << std::setw(2) << mm << ":"
            << std::setw(2) << ss << ";"
            << std::setw(2) << ff;
        return oss.str();
    }

    int ff = static_cast<int>(totalFrames % fpsInt);
    int ss = static_cast<int>((totalFrames / fpsInt) % 60);
    int mm = static_cast<int>(((totalFrames / fpsInt) / 60) % 60);
    int hh = static_cast<int>(((totalFrames / fpsInt) / 60) / 60);

    std::ostringstream oss;
    oss << std::setfill('0')
        << std::setw(2) << hh << ":"
        << std::setw(2) << mm << ":"
        << std::setw(2) << ss << ":"
        << std::setw(2) << ff;
    return oss.str();
}

RationalTime RationalTime::fromSeconds(double seconds, const Rational& timeBase) {
    if (timeBase.num() == 0 || timeBase.den() == 0) throw std::invalid_argument("Invalid timeBase");
    if (std::isnan(seconds)) {
        return RationalTime(0, timeBase);
    }
    double ticksF = seconds / timeBase.toDouble();
    int64_t ticks;
    if (!std::isfinite(ticksF) || ticksF >= static_cast<double>(INT64_MAX)) {
        ticks = INT64_MAX;
    } else if (ticksF <= static_cast<double>(INT64_MIN)) {
        ticks = INT64_MIN;
    } else {
        ticks = static_cast<int64_t>(std::round(ticksF));
    }
    return RationalTime(ticks, timeBase);
}

RationalTime RationalTime::fromFrames(int64_t frames, const Rational& frameRate) {
    return RationalTime(frames, frameRate.inverted());
}

RationalTime RationalTime::operator+(const RationalTime& other) const {
    RationalTime otherRescaled = other.rescaledTo(m_timeBase, RoundMode::Nearest);
    return RationalTime(m_ticks + otherRescaled.ticks(), m_timeBase);
}

RationalTime RationalTime::operator-(const RationalTime& other) const {
    RationalTime otherRescaled = other.rescaledTo(m_timeBase, RoundMode::Nearest);
    return RationalTime(m_ticks - otherRescaled.ticks(), m_timeBase);
}

RationalTime& RationalTime::operator+=(const RationalTime& other) {
    *this = *this + other;
    return *this;
}

RationalTime& RationalTime::operator-=(const RationalTime& other) {
    *this = *this - other;
    return *this;
}

bool RationalTime::operator==(const RationalTime& other) const {
    if (m_timeBase == other.m_timeBase) {
        return m_ticks == other.m_ticks;
    }
    Rational ratio = m_timeBase * other.m_timeBase.inverted();
    const int64_t rn = ratio.num();
    const int64_t rd = ratio.den();
     
    if (!mulWouldOverflow(m_ticks, rn) && !mulWouldOverflow(other.m_ticks, rd)) {
        return (m_ticks * rn) == (other.m_ticks * rd);
    }
     
     
    const long double s1 = static_cast<long double>(m_ticks) * static_cast<long double>(m_timeBase.num()) /
                           static_cast<long double>(m_timeBase.den());
    const long double s2 = static_cast<long double>(other.m_ticks) * static_cast<long double>(other.m_timeBase.num()) /
                           static_cast<long double>(other.m_timeBase.den());
    return s1 == s2;
}

std::strong_ordering RationalTime::operator<=>(const RationalTime& other) const {
    if (m_timeBase == other.m_timeBase) {
        return m_ticks <=> other.m_ticks;
    }
    Rational ratio = m_timeBase * other.m_timeBase.inverted();
    const int64_t rn = ratio.num();
    const int64_t rd = ratio.den();
    if (!mulWouldOverflow(m_ticks, rn) && !mulWouldOverflow(other.m_ticks, rd)) {
        int64_t lhs = m_ticks * rn;
        int64_t rhs = other.m_ticks * rd;
        return lhs <=> rhs;
    }
    const long double s1 = static_cast<long double>(m_ticks) * static_cast<long double>(m_timeBase.num()) /
                           static_cast<long double>(m_timeBase.den());
    const long double s2 = static_cast<long double>(other.m_ticks) * static_cast<long double>(other.m_timeBase.num()) /
                           static_cast<long double>(other.m_timeBase.den());
    if (s1 < s2) return std::strong_ordering::less;
    if (s1 > s2) return std::strong_ordering::greater;
    return std::strong_ordering::equal;
}

std::string RationalTime::toString() const {
    std::ostringstream oss;
    oss << m_ticks << " @ " << m_timeBase.toString();
    return oss.str();
}

std::ostream& operator<<(std::ostream& os, const RationalTime& rt) {
    return os << rt.toString();
}

}
