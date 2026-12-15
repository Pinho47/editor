// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

extern "C" {
#include <libavformat/avformat.h>
}

#include <cmath>

namespace editor::media {

inline int primaryVideoStreamIndex(AVFormatContext* format) {
    if (!format) return -1;
    const int best = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (best >= 0 && !(format->streams[best]->disposition & AV_DISPOSITION_ATTACHED_PIC)) return best;
    for (unsigned int i = 0; i < format->nb_streams; ++i) {
        const AVStream* stream = format->streams[i];
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO
            && !(stream->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

inline double mediaOriginSeconds(AVFormatContext* format) {
    const int video = primaryVideoStreamIndex(format);
    if (video < 0) return 0.0;
    const AVStream* stream = format->streams[video];
    if (stream->start_time == AV_NOPTS_VALUE) return 0.0;
    const double origin = static_cast<double>(stream->start_time) * av_q2d(stream->time_base);
    return std::isfinite(origin) ? origin : 0.0;
}

}
