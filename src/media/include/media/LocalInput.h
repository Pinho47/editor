// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cerrno>

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
}

namespace editor::media {

 
 
inline int openLocalMediaInput(AVFormatContext** context, const char* path) {
    if (!context || !path) return AVERROR(EINVAL);

    AVDictionary* options = nullptr;
    const int optionResult = av_dict_set(&options, "protocol_whitelist", "file", 0);
    if (optionResult < 0) {
        av_dict_free(&options);
        return optionResult;
    }
    const int result = avformat_open_input(context, path, nullptr, &options);
    av_dict_free(&options);
    return result;
}

}  
