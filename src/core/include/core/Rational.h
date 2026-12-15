// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <numeric>
#include <string>
#include <stdexcept>
#include <compare>
#include <iosfwd>

namespace editor::core {

class Rational {
public:
    constexpr Rational() noexcept : m_num(0), m_den(1) {}
    constexpr Rational(int64_t num) noexcept : m_num(num), m_den(1) {}
    constexpr Rational(int64_t num, int64_t den) {
        if (den == 0) {
            throw std::invalid_argument("Rational denominator cannot be zero");
        }
        if (den < 0) {
            num = (num == INT64_MIN) ? INT64_MAX : -num;
            den = (den == INT64_MIN) ? INT64_MAX : -den;
        }
         
        uint64_t absNum = (num == INT64_MIN) ? (static_cast<uint64_t>(1) << 63)
                                             : static_cast<uint64_t>(num >= 0 ? num : -num);
        uint64_t g = std::gcd(absNum, static_cast<uint64_t>(den));
        if (g > 1) {
            num /= static_cast<int64_t>(g);
            den /= static_cast<int64_t>(g);
        }
        m_num = num;
        m_den = den;
    }

    [[nodiscard]] constexpr int64_t num() const noexcept { return m_num; }
    [[nodiscard]] constexpr int64_t den() const noexcept { return m_den; }

    [[nodiscard]] constexpr double toDouble() const noexcept {
        return static_cast<double>(m_num) / static_cast<double>(m_den);
    }

    [[nodiscard]] constexpr Rational inverted() const {
        if (m_num == 0) {
            throw std::domain_error("Cannot invert zero Rational");
        }
        return Rational(m_den, m_num);
    }

    [[nodiscard]] std::string toString() const;

    constexpr Rational operator+() const noexcept { return *this; }
    constexpr Rational operator-() const noexcept { return Rational(safeNeg(m_num), m_den); }

    constexpr Rational operator+(const Rational& other) const {
        int64_t g = std::gcd(m_den, other.m_den);
        int64_t denA = other.m_den / g;
        int64_t denB = m_den / g;
         
        int64_t n = satAdd(satMul(m_num, denA), satMul(other.m_num, denB));
        int64_t d = satMul(denB, other.m_den);
        if (d <= 0) d = 1;
        return Rational(n, d);
    }

    constexpr Rational operator-(const Rational& other) const {
        return *this + (-other);
    }

    constexpr Rational operator*(const Rational& other) const {
        int64_t g1 = std::gcd(safeAbs(m_num), other.m_den);
        int64_t g2 = std::gcd(safeAbs(other.m_num), m_den);
        int64_t n = satMul(m_num / g1, other.m_num / g2);
        int64_t d = satMul(m_den / g2, other.m_den / g1);
        if (d <= 0) d = 1;
        return Rational(n, d);
    }

    constexpr Rational operator/(const Rational& other) const {
        return *this * other.inverted();
    }

    constexpr Rational& operator+=(const Rational& other) {
        *this = *this + other;
        return *this;
    }

    constexpr Rational& operator-=(const Rational& other) {
        *this = *this - other;
        return *this;
    }

    constexpr Rational& operator*=(const Rational& other) {
        *this = *this * other;
        return *this;
    }

    constexpr Rational& operator/=(const Rational& other) {
        *this = *this / other;
        return *this;
    }

    constexpr auto operator<=>(const Rational& other) const noexcept {
         
         
        if (m_num == other.m_num && m_den == other.m_den) {
            return std::strong_ordering::equal;
        }
         
        const bool neg1 = m_num < 0;
        const bool neg2 = other.m_num < 0;
        if (neg1 != neg2) {
            return neg1 ? std::strong_ordering::less : std::strong_ordering::greater;
        }
         
         
        auto absU64 = [](int64_t v) noexcept -> uint64_t {
            return v < 0 ? (v == INT64_MIN ? (static_cast<uint64_t>(1) << 63)
                                           : static_cast<uint64_t>(-v))
                         : static_cast<uint64_t>(v);
        };
        const uint64_t aAbs = absU64(m_num);
        const uint64_t cAbs = absU64(other.m_num);
        const uint64_t bU = static_cast<uint64_t>(m_den);
        const uint64_t dU = static_cast<uint64_t>(other.m_den);
        constexpr uint64_t kMax = static_cast<uint64_t>(INT64_MAX);
        const bool overflowLeft = (aAbs != 0 && dU > kMax / aAbs);
        const bool overflowRight = (cAbs != 0 && bU > kMax / cAbs);
        if (!overflowLeft && !overflowRight) {
            const int64_t left = m_num * other.m_den;
            const int64_t right = other.m_num * m_den;
            if (left < right) return std::strong_ordering::less;
            if (left > right) return std::strong_ordering::greater;
            return std::strong_ordering::equal;
        }
         
         
        const long double d1 = static_cast<long double>(m_num) / static_cast<long double>(m_den);
        const long double d2 = static_cast<long double>(other.m_num) / static_cast<long double>(other.m_den);
        if (d1 < d2) return std::strong_ordering::less;
        if (d1 > d2) return std::strong_ordering::greater;
        return std::strong_ordering::equal;
    }

    constexpr bool operator==(const Rational& other) const noexcept {
        return m_num == other.m_num && m_den == other.m_den;
    }

private:
     
    [[nodiscard]] static constexpr int64_t safeAbs(int64_t v) noexcept {
        if (v >= 0) return v;
        return (v == INT64_MIN) ? INT64_MAX : -v;
    }
    [[nodiscard]] static constexpr int64_t safeNeg(int64_t v) noexcept {
        return (v == INT64_MIN) ? INT64_MAX : -v;
    }
    [[nodiscard]] static constexpr int64_t satAdd(int64_t a, int64_t b) noexcept {
        if (b > 0 && a > INT64_MAX - b) return INT64_MAX;
        if (b < 0 && a < INT64_MIN - b) return INT64_MIN;
        return a + b;
    }
    [[nodiscard]] static constexpr int64_t satMul(int64_t a, int64_t b) noexcept {
        if (a == 0 || b == 0) return 0;
        if (a == -1 && b == INT64_MIN) return INT64_MAX;
        if (b == -1 && a == INT64_MIN) return INT64_MAX;
        if (a > 0) {
            if (b > 0) {
                if (a > INT64_MAX / b) return INT64_MAX;
            } else {
                if (b < INT64_MIN / a) return INT64_MIN;
            }
        } else {
            if (b > 0) {
                if (a < INT64_MIN / b) return INT64_MIN;
            } else {
                if (a < INT64_MAX / b) return INT64_MAX;
            }
        }
        return a * b;
    }

    int64_t m_num;
    int64_t m_den;
};

std::ostream& operator<<(std::ostream& os, const Rational& r);

}
