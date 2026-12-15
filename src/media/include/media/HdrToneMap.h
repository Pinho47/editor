// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

extern "C" {
#include <libavutil/pixfmt.h>
}

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace editor::media {

inline bool isHdrTransfer(AVColorTransferCharacteristic transfer) {
    return transfer == AVCOL_TRC_SMPTE2084 || transfer == AVCOL_TRC_ARIB_STD_B67;
}

namespace detail {

constexpr double kReferenceWhiteNits = 203.0;

inline const std::vector<float>& linearizationTable(AVColorTransferCharacteristic transfer) {
    static const std::vector<float> pq = [] {
        std::vector<float> table(65536);
        constexpr double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0;
        constexpr double c1 = 3424.0 / 4096.0, c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
        for (size_t i = 0; i < table.size(); ++i) {
            const double encoded = static_cast<double>(i) / 65535.0;
            const double power = std::pow(encoded, 1.0 / m2);
            const double nits = 10000.0 * std::pow(std::max(power - c1, 0.0) / (c2 - c3 * power), 1.0 / m1);
            table[i] = static_cast<float>(nits / kReferenceWhiteNits);
        }
        return table;
    }();
    static const std::vector<float> hlg = [] {
        std::vector<float> table(65536);
        constexpr double a = 0.17883277, b = 0.28466892, c = 0.55991073;
        for (size_t i = 0; i < table.size(); ++i) {
            const double encoded = static_cast<double>(i) / 65535.0;
            const double scene = encoded <= 0.5 ? encoded * encoded / 3.0 : (std::exp((encoded - c) / a) + b) / 12.0;
            table[i] = static_cast<float>(std::pow(scene, 1.2) * 1000.0 / kReferenceWhiteNits);
        }
        return table;
    }();
    return transfer == AVCOL_TRC_ARIB_STD_B67 ? hlg : pq;
}

inline const std::vector<uint8_t>& displayEncodingTable() {
    static const std::vector<uint8_t> table = [] {
        std::vector<uint8_t> values(4096);
        for (size_t i = 0; i < values.size(); ++i) {
            const double linear = static_cast<double>(i) / 4095.0;
            values[i] = static_cast<uint8_t>(std::lround(std::pow(linear, 1.0 / 2.4) * 255.0));
        }
        return values;
    }();
    return table;
}

}

inline void toneMapHdrRgba64(const uint16_t* source, int width, int height, int sourceStrideBytes,
                             uint8_t* target, int targetStrideBytes, AVColorTransferCharacteristic transfer) {
    const auto& linear = detail::linearizationTable(transfer);
    const auto& encode = detail::displayEncodingTable();
    constexpr float knee = 0.8f;
    for (int y = 0; y < height; ++y) {
        const auto* in = reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(source)
                                                           + static_cast<size_t>(y) * sourceStrideBytes);
        uint8_t* out = target + static_cast<size_t>(y) * targetStrideBytes;
        for (int x = 0; x < width; ++x, in += 4, out += 4) {
            const float r2020 = linear[in[0]], g2020 = linear[in[1]], b2020 = linear[in[2]];
            float r = 1.6605f * r2020 - 0.5876f * g2020 - 0.0728f * b2020;
            float g = -0.1246f * r2020 + 1.1329f * g2020 - 0.0083f * b2020;
            float b = -0.0182f * r2020 - 0.1006f * g2020 + 1.1187f * b2020;
            r = std::max(r, 0.0f); g = std::max(g, 0.0f); b = std::max(b, 0.0f);
            const float luminance = 0.2126f * r + 0.7152f * g + 0.0722f * b;
            if (luminance > knee) {
                const float over = (luminance - knee) / (1.0f - knee);
                const float mapped = knee + (1.0f - knee) * over / (1.0f + over);
                const float scale = mapped / luminance;
                r *= scale; g *= scale; b *= scale;
            }
            out[0] = encode[static_cast<size_t>(std::clamp(r, 0.0f, 1.0f) * 4095.0f + 0.5f)];
            out[1] = encode[static_cast<size_t>(std::clamp(g, 0.0f, 1.0f) * 4095.0f + 0.5f)];
            out[2] = encode[static_cast<size_t>(std::clamp(b, 0.0f, 1.0f) * 4095.0f + 0.5f)];
            out[3] = 255;
        }
    }
}

}
