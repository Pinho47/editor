// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

extern "C" {
#include <libavcodec/codec_par.h>
#include <libavcodec/packet.h>
#include <libavutil/display.h>
#include <libavutil/frame.h>
}

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace editor::media {

inline int rotationFromDisplayMatrix(const int32_t* matrix) {
    if (!matrix) return 0;
    const double counterClockwise = av_display_rotation_get(matrix);
    if (!std::isfinite(counterClockwise)) return 0;
    int clockwise = static_cast<int>(std::lround(-counterClockwise / 90.0)) * 90;
    clockwise %= 360;
    if (clockwise < 0) clockwise += 360;
    return clockwise;
}

inline int streamRotation(const AVCodecParameters* parameters) {
    if (!parameters) return 0;
    const AVPacketSideData* data = av_packet_side_data_get(
        parameters->coded_side_data, parameters->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    if (!data || data->size < 9 * sizeof(int32_t)) return 0;
    return rotationFromDisplayMatrix(reinterpret_cast<const int32_t*>(data->data));
}

inline int frameRotation(const AVFrame* frame) {
    if (!frame) return 0;
    const AVFrameSideData* data = av_frame_get_side_data(frame, AV_FRAME_DATA_DISPLAYMATRIX);
    if (!data || data->size < 9 * sizeof(int32_t)) return 0;
    return rotationFromDisplayMatrix(reinterpret_cast<const int32_t*>(data->data));
}

inline void stampFrameRotation(AVFrame* frame, int clockwiseRotation) {
    if (!frame || clockwiseRotation == 0 || av_frame_get_side_data(frame, AV_FRAME_DATA_DISPLAYMATRIX)) return;
    AVFrameSideData* data = av_frame_new_side_data(frame, AV_FRAME_DATA_DISPLAYMATRIX, 9 * sizeof(int32_t));
    if (!data) return;
    av_display_rotation_set(reinterpret_cast<int32_t*>(data->data), static_cast<double>(clockwiseRotation));
}

inline bool swapsAxes(int clockwiseRotation) {
    return clockwiseRotation == 90 || clockwiseRotation == 270;
}

inline void displayDimensions(int codedWidth, int codedHeight, AVRational sampleAspect,
                              int clockwiseRotation, int& width, int& height) {
    width = codedWidth;
    height = codedHeight;
    if (sampleAspect.num > 0 && sampleAspect.den > 0 && sampleAspect.num != sampleAspect.den) {
        width = static_cast<int>(std::lround(static_cast<double>(codedWidth) * sampleAspect.num / sampleAspect.den));
        width = (width + 1) & ~1;
    }
    if (swapsAxes(clockwiseRotation)) {
        const int swapped = width;
        width = height;
        height = swapped;
    }
}

inline void rotateRgba(const uint8_t* source, int sourceWidth, int sourceHeight, int sourceStride,
                       uint8_t* target, int targetStride, int clockwiseRotation) {
    for (int y = 0; y < sourceHeight; ++y) {
        const uint8_t* row = source + static_cast<size_t>(y) * sourceStride;
        for (int x = 0; x < sourceWidth; ++x) {
            int tx = x, ty = y;
            if (clockwiseRotation == 90) { tx = sourceHeight - 1 - y; ty = x; }
            else if (clockwiseRotation == 180) { tx = sourceWidth - 1 - x; ty = sourceHeight - 1 - y; }
            else if (clockwiseRotation == 270) { tx = y; ty = sourceWidth - 1 - x; }
            std::memcpy(target + static_cast<size_t>(ty) * targetStride + static_cast<size_t>(tx) * 4,
                        row + static_cast<size_t>(x) * 4, 4);
        }
    }
}

inline void blendInterlacedRgba(uint8_t* data, int width, int height, int stride) {
    if (!data || width <= 0 || height < 3) return;
    const size_t rowBytes = static_cast<size_t>(width) * 4;
    std::vector<uint8_t> previous(data, data + rowBytes);
    std::vector<uint8_t> current(rowBytes);
    for (int y = 1; y < height - 1; ++y) {
        uint8_t* row = data + static_cast<size_t>(y) * stride;
        const uint8_t* below = row + stride;
        std::memcpy(current.data(), row, rowBytes);
        for (size_t i = 0; i < rowBytes; ++i) {
            row[i] = static_cast<uint8_t>((previous[i] + 2 * current[i] + below[i] + 2) / 4);
        }
        previous.swap(current);
    }
}

}
