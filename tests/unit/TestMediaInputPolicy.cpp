// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "media/LocalInput.h"
#include "../TestMediaFixture.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

std::string capturedFfmpegLog;

void captureFfmpegLog(void*, int, const char* format, va_list arguments) {
    char message[2048]{};
    const int length = std::vsnprintf(message, sizeof(message), format, arguments);
    if (length > 0) {
        capturedFfmpegLog.append(message, static_cast<size_t>(
            std::min(length, static_cast<int>(sizeof(message) - 1))));
    }
}

}  

int main() {
    const auto fixture = test_support::ensureVideoFixture();
    if (fixture.empty()) {
        std::cerr << "[TestMediaInputPolicy] Could not create local media fixture\n";
        return 1;
    }

    AVFormatContext* localContext = nullptr;
    const std::string localPath = fixture.string();
    int result = editor::media::openLocalMediaInput(&localContext, localPath.c_str());
    if (result < 0 || !localContext) {
        char error[AV_ERROR_MAX_STRING_SIZE]{};
        av_strerror(result, error, sizeof(error));
        std::cerr << "[TestMediaInputPolicy] Local media was rejected: " << error << '\n';
        if (localContext) avformat_close_input(&localContext);
        return 1;
    }
    if (avformat_find_stream_info(localContext, nullptr) < 0) {
        std::cerr << "[TestMediaInputPolicy] Local media could not be inspected\n";
        avformat_close_input(&localContext);
        return 1;
    }
    avformat_close_input(&localContext);

    AVFormatContext* remoteContext = nullptr;
    result = editor::media::openLocalMediaInput(
        &remoteContext, "http://127.0.0.1:9/blocked-by-local-input-policy.mp4");
    if (result >= 0 || remoteContext) {
        std::cerr << "[TestMediaInputPolicy] Network media was not rejected\n";
        if (remoteContext) avformat_close_input(&remoteContext);
        return 1;
    }

    const auto playlistPath = std::filesystem::temp_directory_path()
        / "editor_test_media_remote_segment.m3u8";
    {
        std::ofstream playlist(playlistPath, std::ios::binary | std::ios::trunc);
        playlist << "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:1\n"
                    "#EXT-X-MEDIA-SEQUENCE:0\n#EXTINF:1.0,\n"
                    "http://127.0.0.1:9/blocked.ts\n#EXT-X-ENDLIST\n";
        if (!playlist) {
            std::cerr << "[TestMediaInputPolicy] Could not write the nested-protocol fixture\n";
            std::error_code removeError;
            std::filesystem::remove(playlistPath, removeError);
            return 1;
        }
    }

    capturedFfmpegLog.clear();
    av_log_set_callback(captureFfmpegLog);
    AVFormatContext* playlistContext = nullptr;
    const std::string playlistPathString = playlistPath.string();
    result = editor::media::openLocalMediaInput(&playlistContext, playlistPathString.c_str());
    if (result >= 0 && playlistContext) {
        result = avformat_find_stream_info(playlistContext, nullptr);
    }
    if (playlistContext) avformat_close_input(&playlistContext);
    av_log_set_callback(av_log_default_callback);
    std::error_code removeError;
    std::filesystem::remove(playlistPath, removeError);

    if (capturedFfmpegLog.find("not on whitelist") == std::string::npos) {
        std::cerr << "[TestMediaInputPolicy] A local playlist did not report its remote segment as blocked\n"
                  << "result=" << result << " demuxer="
                  << (playlistContext && playlistContext->iformat
                      ? playlistContext->iformat->name : "none") << '\n'
                  << capturedFfmpegLog;
        return 1;
    }

    std::cout << "[TestMediaInputPolicy] Local media opens; direct and nested HTTP input are rejected\n";
    return 0;
}
