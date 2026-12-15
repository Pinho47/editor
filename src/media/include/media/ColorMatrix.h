// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

extern "C" {
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>
}

namespace editor::media {

inline bool usesBt709Matrix(AVColorSpace colorspace, int width, int height) {
    switch (colorspace) {
    case AVCOL_SPC_BT709:
    case AVCOL_SPC_BT2020_NCL:
    case AVCOL_SPC_BT2020_CL:
        return true;
    case AVCOL_SPC_SMPTE170M:
    case AVCOL_SPC_BT470BG:
    case AVCOL_SPC_FCC:
        return false;
    default:
        return width >= 1280 || height >= 720;
    }
}

inline int swsColorspace(AVColorSpace colorspace, int width, int height) {
    if (colorspace == AVCOL_SPC_BT2020_NCL || colorspace == AVCOL_SPC_BT2020_CL) return SWS_CS_BT2020;
    return usesBt709Matrix(colorspace, width, height) ? SWS_CS_ITU709 : SWS_CS_ITU601;
}

}
