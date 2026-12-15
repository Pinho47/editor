// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "media/AudioWaveform.h"
#include "media/MediaOrigin.h"
#include "media/LocalInput.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libswresample/swresample.h>
}

namespace editor::media {

namespace {

std::string avError(int code) {
    char message[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(code, message, sizeof(message));
    return message;
}

int interruptIo(void* opaque) {
    const auto* cancellation = static_cast<const std::atomic_bool*>(opaque);
    return cancellation && cancellation->load() ? 1 : 0;
}

struct DecodeResources {
    AVFormatContext* format{nullptr};
    AVCodecContext* codec{nullptr};
    AVPacket* packet{nullptr};
    AVFrame* frame{nullptr};
    SwrContext* resampler{nullptr};
    AVChannelLayout inputLayout{};
    bool hasInputLayout{false};

    ~DecodeResources() {
        if (resampler) swr_free(&resampler);
        if (frame) av_frame_free(&frame);
        if (packet) av_packet_free(&packet);
        if (codec) avcodec_free_context(&codec);
        if (format) avformat_close_input(&format);
        if (hasInputLayout) av_channel_layout_uninit(&inputLayout);
    }
};

}  

core::Result<std::vector<float>> analyzeAudioWaveform(
    const std::filesystem::path& filePath,
    int bins,
    double durationSeconds,
    const std::atomic_bool* cancellation) {
    if (bins <= 0 || bins > 8192) {
        return core::Result<std::vector<float>>::error("Invalid waveform bin count");
    }
    if (!std::isfinite(durationSeconds) || durationSeconds <= 0.0) {
        return core::Result<std::vector<float>>::error("Invalid waveform duration");
    }
    if (cancellation && cancellation->load()) {
        return core::Result<std::vector<float>>::error("Waveform analysis cancelled");
    }

    DecodeResources resources;
    resources.format = avformat_alloc_context();
    if (!resources.format) {
        return core::Result<std::vector<float>>::error("Could not allocate media context");
    }
    if (cancellation) {
        resources.format->interrupt_callback.callback = interruptIo;
        resources.format->interrupt_callback.opaque = const_cast<std::atomic_bool*>(cancellation);
    }

    const auto utf8Path = filePath.u8string();
    const std::string path(utf8Path.begin(), utf8Path.end());
    int ret = openLocalMediaInput(&resources.format, path.c_str());
    if (ret < 0 || !resources.format) {
        return core::Result<std::vector<float>>::error(
            "Could not open audio source: " + avError(ret));
    }
    ret = avformat_find_stream_info(resources.format, nullptr);
    if (ret < 0) {
        return core::Result<std::vector<float>>::error(
            "Could not read audio stream information: " + avError(ret));
    }

    const AVCodec* decoder = nullptr;
    const int streamIndex = av_find_best_stream(resources.format, AVMEDIA_TYPE_AUDIO,
                                                 -1, -1, &decoder, 0);
    if (streamIndex < 0 || !decoder) {
        return core::Result<std::vector<float>>::error("No audio stream found");
    }

    AVStream* stream = resources.format->streams[streamIndex];
    resources.codec = avcodec_alloc_context3(decoder);
    if (!resources.codec) {
        return core::Result<std::vector<float>>::error("Could not allocate audio decoder");
    }
    ret = avcodec_parameters_to_context(resources.codec, stream->codecpar);
    if (ret < 0) {
        return core::Result<std::vector<float>>::error(
            "Could not configure audio decoder: " + avError(ret));
    }
    ret = avcodec_open2(resources.codec, decoder, nullptr);
    if (ret < 0) {
        return core::Result<std::vector<float>>::error(
            "Could not open audio decoder: " + avError(ret));
    }
    if (resources.codec->sample_rate <= 0) {
        return core::Result<std::vector<float>>::error("Audio stream has an invalid sample rate");
    }

    if (av_channel_layout_copy(&resources.inputLayout, &resources.codec->ch_layout) < 0 ||
        resources.inputLayout.nb_channels <= 0) {
        if (resources.inputLayout.nb_channels > 0) {
            av_channel_layout_uninit(&resources.inputLayout);
        }
        av_channel_layout_default(&resources.inputLayout, 2);
    }
    resources.hasInputLayout = true;

    const int outputRate = std::max(8000, resources.codec->sample_rate);
    AVChannelLayout outputLayout = AV_CHANNEL_LAYOUT_MONO;
    ret = swr_alloc_set_opts2(&resources.resampler,
                              &outputLayout,
                              AV_SAMPLE_FMT_FLT,
                              outputRate,
                              &resources.inputLayout,
                              resources.codec->sample_fmt,
                              resources.codec->sample_rate,
                              0,
                              nullptr);
    if (ret < 0 || !resources.resampler || swr_init(resources.resampler) < 0) {
        return core::Result<std::vector<float>>::error("Could not initialize audio resampler");
    }

    resources.packet = av_packet_alloc();
    resources.frame = av_frame_alloc();
    if (!resources.packet || !resources.frame) {
        return core::Result<std::vector<float>>::error("Could not allocate audio decode buffers");
    }

    std::vector<float> peaks(static_cast<size_t>(bins), 0.0f);
    const double originSeconds = mediaOriginSeconds(resources.format);
    int64_t decodedSamples = 0;
    double fallbackTime = 0.0;
    std::vector<float> mono;

    auto consumeFrame = [&]() -> core::Result<void> {
        const int maxOutput = swr_get_out_samples(resources.resampler,
                                                 resources.frame->nb_samples);
        if (maxOutput < 0) {
            return core::Result<void>::error("Could not size converted audio samples");
        }
        mono.resize(static_cast<size_t>(std::max(1, maxOutput)));
        uint8_t* outputData[] = {reinterpret_cast<uint8_t*>(mono.data())};
        ret = swr_convert(resources.resampler,
                          outputData,
                          maxOutput,
                          const_cast<const uint8_t**>(resources.frame->extended_data),
                          resources.frame->nb_samples);
        if (ret < 0) {
            return core::Result<void>::error("Could not convert audio samples: " + avError(ret));
        }

        double frameStart = fallbackTime;
        const int64_t timestamp = resources.frame->best_effort_timestamp != AV_NOPTS_VALUE
                                      ? resources.frame->best_effort_timestamp
                                      : resources.frame->pts;
        if (timestamp != AV_NOPTS_VALUE) {
            frameStart = timestamp * av_q2d(stream->time_base) - originSeconds;
        }

        for (int sample = 0; sample < ret; ++sample) {
            const double sampleTime = frameStart + static_cast<double>(sample) / outputRate;
            if (sampleTime < 0.0 || sampleTime >= durationSeconds) continue;
            const size_t bin = std::min(
                static_cast<size_t>(bins - 1),
                static_cast<size_t>(sampleTime / durationSeconds * bins));
            const float amplitude = std::clamp(std::abs(mono[static_cast<size_t>(sample)]), 0.0f, 1.0f);
            peaks[bin] = std::max(peaks[bin], amplitude);
        }

        decodedSamples += ret;
        fallbackTime = frameStart + static_cast<double>(ret) / outputRate;
        av_frame_unref(resources.frame);
        return core::Result<void>::ok();
    };

    auto receiveFrames = [&]() -> core::Result<void> {
        while (true) {
            ret = avcodec_receive_frame(resources.codec, resources.frame);
            if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
                return core::Result<void>::ok();
            }
            if (ret < 0) {
                return core::Result<void>::error("Could not decode audio frame: " + avError(ret));
            }
            auto consumed = consumeFrame();
            if (!consumed.isOk()) return consumed;
            if (cancellation && cancellation->load()) {
                return core::Result<void>::error("Waveform analysis cancelled");
            }
        }
    };

    while (!cancellation || !cancellation->load()) {
        ret = av_read_frame(resources.format, resources.packet);
        if (ret < 0) break;
        if (resources.packet->stream_index == streamIndex) {
            ret = avcodec_send_packet(resources.codec, resources.packet);
            if (ret == AVERROR(EAGAIN)) {
                auto drained = receiveFrames();
                if (!drained.isOk()) return core::Result<std::vector<float>>::error(drained.error());
                ret = avcodec_send_packet(resources.codec, resources.packet);
            }
            av_packet_unref(resources.packet);
            if (ret < 0 && ret != AVERROR(EAGAIN)) {
                return core::Result<std::vector<float>>::error(
                    "Could not submit audio packet: " + avError(ret));
            }
            auto received = receiveFrames();
            if (!received.isOk()) {
                return core::Result<std::vector<float>>::error(received.error());
            }
        } else {
            av_packet_unref(resources.packet);
        }
    }

    if (cancellation && cancellation->load()) {
        return core::Result<std::vector<float>>::error("Waveform analysis cancelled");
    }

    ret = avcodec_send_packet(resources.codec, nullptr);
    if (ret >= 0 || ret == AVERROR_EOF || ret == AVERROR(EAGAIN)) {
        auto received = receiveFrames();
        if (!received.isOk()) {
            return core::Result<std::vector<float>>::error(received.error());
        }
    }

    int flushSamples = swr_get_out_samples(resources.resampler, 0);
    if (flushSamples > 0) {
        std::vector<float> tail(static_cast<size_t>(flushSamples));
        uint8_t* outputData[] = {reinterpret_cast<uint8_t*>(tail.data())};
        const int converted = swr_convert(resources.resampler, outputData, flushSamples, nullptr, 0);
        for (int sample = 0; sample < converted; ++sample) {
            const double sampleTime = fallbackTime + static_cast<double>(sample) / outputRate;
            if (sampleTime < 0.0 || sampleTime >= durationSeconds) continue;
            const size_t bin = std::min(
                static_cast<size_t>(bins - 1),
                static_cast<size_t>(sampleTime / durationSeconds * bins));
            peaks[bin] = std::max(peaks[bin],
                                  std::clamp(std::abs(tail[static_cast<size_t>(sample)]), 0.0f, 1.0f));
        }
    }

    if (decodedSamples == 0) {
        return core::Result<std::vector<float>>::error("Audio stream contains no decodable samples");
    }
    return core::Result<std::vector<float>>::ok(std::move(peaks));
}

}  
