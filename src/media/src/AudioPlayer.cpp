// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "media/AudioPlayer.h"
#include "media/MediaOrigin.h"
#include "media/AudioMixer.h"
#include "media/LocalInput.h"
#include <iostream>
#include <algorithm>
#include <cmath>
#include <thread>
#include <mutex>
#include <atomic>
#include <condition_variable>
#include <chrono>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmeapi.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#endif

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

namespace editor::media {

namespace {

constexpr int SAMPLE_RATE = 48000;
constexpr int CHANNELS = 2;
constexpr int BYTES_PER_SAMPLE = 2;
constexpr int FRAME_BYTES = CHANNELS * BYTES_PER_SAMPLE;
constexpr int BUFFER_MS = 50;
constexpr int SAMPLES_PER_BUFFER = (SAMPLE_RATE * BUFFER_MS) / 1000;
constexpr int BUFFER_BYTES = SAMPLES_PER_BUFFER * FRAME_BYTES;
constexpr int NUM_BUFFERS = 4;

struct AudioBuffer {
#ifdef _WIN32
    WAVEHDR hdr{};
#endif
    std::vector<uint8_t> data;
    bool prepared{false};
};

struct ActiveSource {
    AudioClipSource info;
    AVFormatContext* fmtCtx{nullptr};
    AVCodecContext* codecCtx{nullptr};
    SwrContext* swrCtx{nullptr};
    int streamIdx{-1};
    AVPacket* pkt{nullptr};
    AVFrame* frame{nullptr};
    std::vector<int16_t> sampleBuffer;
    size_t bufferReadPos{0};
    bool eof{false};
    double currentTimelineSec{0.0};
    double discardUntilSourceSec{-1.0};
    double originSec{0.0};

    void cleanup() {
        if (swrCtx) {
            swr_free(&swrCtx);
            swrCtx = nullptr;
        }
        if (frame) {
            av_frame_free(&frame);
            frame = nullptr;
        }
        if (pkt) {
            av_packet_free(&pkt);
            pkt = nullptr;
        }
        if (codecCtx) {
            avcodec_free_context(&codecCtx);
            codecCtx = nullptr;
        }
        if (fmtCtx) {
            avformat_close_input(&fmtCtx);
            fmtCtx = nullptr;
        }
        sampleBuffer.clear();
        bufferReadPos = 0;
        streamIdx = -1;
        eof = false;
        discardUntilSourceSec = -1.0;
    }

    ~ActiveSource() {
        cleanup();
    }
};

}

struct AudioPlayer::Impl {
    std::atomic<bool> m_running{true};
    std::atomic<bool> m_isPlaying{false};
    std::atomic<double> m_masterVolume{1.0};
    std::atomic<bool> m_isMuted{false};

    std::mutex m_stateMutex;
    std::mutex m_sourceMutex;
    std::vector<std::unique_ptr<ActiveSource>> m_sources;
    std::vector<std::unique_ptr<ActiveSource>> m_spareSources;
    double m_mixTimelineSec{0};
    std::atomic<bool> m_autoStart{true};
    std::atomic<bool> m_prepared{false};
    std::mutex m_envelopeMutex;
    std::vector<AudioClipSource> m_envelopeOverrides;
    bool m_hasEnvelopeOverrides{false};
    void applyEnvelopes() {
        std::lock_guard<std::mutex> lock(m_envelopeMutex);
        if(!m_hasEnvelopeOverrides) return;
        for (auto& source : m_sources) {
            if (!source) continue;
            source->info.volume=0;
            for (const auto& info : m_envelopeOverrides) {
                if (source->info.clipId == info.clipId
                    && source->info.filePath == info.filePath
                    && source->info.timelineStartSec == info.timelineStartSec
                    && source->info.sourceStartSec == info.sourceStartSec) {
                    source->info.fadeInSec = info.fadeInSec;
                    source->info.fadeOutSec = info.fadeOutSec;
                    source->info.volume = info.volume;
                    break;
                }
            }
        }
    }
    void updateEnvelopes(const std::vector<AudioClipSource>& clips) {
        std::lock_guard<std::mutex> lock(m_envelopeMutex);
        m_envelopeOverrides = clips;
        m_hasEnvelopeOverrides=true;
    }
    AudioMixer m_mixer;
    std::vector<int16_t> m_sourcePcm;
    std::atomic<double> m_playbackStartTimelineSec{0.0};
    std::atomic<std::chrono::steady_clock::rep> m_playbackStartTicks{0};

    std::mutex m_cvMutex;
    std::condition_variable m_cv;
    std::thread m_playbackThread;

     
     
    std::mutex m_openMutex;
    std::condition_variable m_cvOpen;
    std::thread m_openThread;
    bool m_hasOpenJob{false};
    bool m_openJobAppend{false};
    std::vector<AudioClipSource> m_openJobClips;
    double m_openJobTimelineSec{0.0};
    uint64_t m_openJobGen{0};
    std::atomic<uint64_t> m_playGeneration{0};
    std::atomic<double> m_latestRequestSec{0.0};

#ifdef _WIN32
    mutable std::mutex m_deviceMutex;
    HWAVEOUT m_hWaveOut{nullptr};
    HANDLE m_hAudioEvent{nullptr};
    AudioBuffer m_buffers[NUM_BUFFERS];
    bool m_deviceOpen{false};
    uint64_t m_deviceStartSample{0};
#endif

    Impl() {
        m_playbackThread = std::thread(&Impl::playbackLoop, this);
        m_openThread = std::thread(&Impl::openWorkerLoop, this);
    }

    ~Impl() {
        m_running.store(false);
        m_isPlaying.store(false);
        m_cv.notify_all();
        m_cvOpen.notify_all();

#ifdef _WIN32
        if (m_hAudioEvent) {
            SetEvent(m_hAudioEvent);
        }
#endif

        if (m_playbackThread.joinable()) {
            m_playbackThread.join();
        }
        if (m_openThread.joinable()) {
            m_openThread.join();
        }

        closeDevice();

        std::lock_guard<std::mutex> lock(m_sourceMutex);
        m_sources.clear();
    }

    void initDevice() {
#ifdef _WIN32
        WAVEFORMATEX wfx{};
        wfx.wFormatTag = WAVE_FORMAT_PCM;
        wfx.nChannels = CHANNELS;
        wfx.nSamplesPerSec = SAMPLE_RATE;
        wfx.wBitsPerSample = 16;
        wfx.nBlockAlign = FRAME_BYTES;
        wfx.nAvgBytesPerSec = SAMPLE_RATE * FRAME_BYTES;
        wfx.cbSize = 0;

        m_hAudioEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
        if (!m_hAudioEvent) {
            std::cerr << "[AudioPlayer] Falha ao criar evento de audio\n";
            return;
        }

        MMRESULT res = waveOutOpen(&m_hWaveOut,
                                   WAVE_MAPPER,
                                   &wfx,
                                   reinterpret_cast<DWORD_PTR>(m_hAudioEvent),
                                   0,
                                   CALLBACK_EVENT);

        if (res != MMSYSERR_NOERROR) {
            std::cerr << "[AudioPlayer] Falha ao abrir dispositivo waveOut (codigo: " << res << ")\n";
            CloseHandle(m_hAudioEvent);
            m_hAudioEvent = nullptr;
            m_hWaveOut = nullptr;
            return;
        }

        for (int i = 0; i < NUM_BUFFERS; ++i) {
            m_buffers[i].data.resize(BUFFER_BYTES, 0);
            m_buffers[i].hdr.lpData = reinterpret_cast<LPSTR>(m_buffers[i].data.data());
            m_buffers[i].hdr.dwBufferLength = BUFFER_BYTES;
            m_buffers[i].hdr.dwFlags = 0;
            m_buffers[i].prepared = false;
        }

        m_deviceOpen = true;
#endif
    }

    void ensureDeviceOpen() {
#ifdef _WIN32
        std::lock_guard<std::mutex> devLock(m_deviceMutex);
        if (m_deviceOpen) return;
        initDevice();
#endif
    }

    void closeDevice() {
#ifdef _WIN32
        std::lock_guard<std::mutex> devLock(m_deviceMutex);
        if (m_hWaveOut) {
            waveOutReset(m_hWaveOut);
            for (int i = 0; i < NUM_BUFFERS; ++i) {
                if (m_buffers[i].prepared) {
                    waveOutUnprepareHeader(m_hWaveOut, &m_buffers[i].hdr, sizeof(WAVEHDR));
                    m_buffers[i].prepared = false;
                }
            }
            waveOutClose(m_hWaveOut);
            m_hWaveOut = nullptr;
        }
        if (m_hAudioEvent) {
            CloseHandle(m_hAudioEvent);
            m_hAudioEvent = nullptr;
        }
        m_deviceOpen = false;
#endif
    }

#ifdef _WIN32
     
    uint64_t readDeviceSamplePos() const {
        if (m_hWaveOut) {
            MMTIME mmt{};
            mmt.wType = TIME_SAMPLES;
            if (waveOutGetPosition(m_hWaveOut, &mmt, sizeof(MMTIME)) == MMSYSERR_NOERROR &&
                mmt.wType == TIME_SAMPLES) {
                return mmt.u.sample;
            }
        }
        return 0;
    }
#endif

    bool createSwr(ActiveSource& src) {
        if (src.swrCtx) {
            swr_free(&src.swrCtx);
            src.swrCtx = nullptr;
        }

        AVChannelLayout outLayout = AV_CHANNEL_LAYOUT_STEREO;
        AVChannelLayout inLayout;
        if (av_channel_layout_copy(&inLayout, &src.codecCtx->ch_layout) < 0 ||
            inLayout.nb_channels <= 0) {
            av_channel_layout_uninit(&inLayout);
            av_channel_layout_default(&inLayout, 2);
        }

        int ret = swr_alloc_set_opts2(&src.swrCtx,
                                      &outLayout,
                                      AV_SAMPLE_FMT_S16,
                                      SAMPLE_RATE,
                                      &inLayout,
                                      src.codecCtx->sample_fmt,
                                      src.codecCtx->sample_rate,
                                      0,
                                      nullptr);
        av_channel_layout_uninit(&inLayout);
        if (ret < 0 || !src.swrCtx || swr_init(src.swrCtx) < 0) {
            if (src.swrCtx) {
                swr_free(&src.swrCtx);
            }
            return false;
        }
        return true;
    }

    bool openSource(ActiveSource& src, double currentTimelineSec) {
        src.cleanup();

        int ret = openLocalMediaInput(&src.fmtCtx, src.info.filePath.c_str());
        if (ret < 0 || !src.fmtCtx) return false;

        ret = avformat_find_stream_info(src.fmtCtx, nullptr);
        if (ret < 0) return false;

        const AVCodec* decoder = nullptr;
        src.streamIdx = av_find_best_stream(src.fmtCtx, AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
        if (src.streamIdx < 0 || !decoder) return false;

        AVStream* stream = src.fmtCtx->streams[src.streamIdx];
        src.codecCtx = avcodec_alloc_context3(decoder);
        if (!src.codecCtx) return false;

        if (avcodec_parameters_to_context(src.codecCtx, stream->codecpar) < 0) return false;
        src.codecCtx->pkt_timebase = stream->time_base;
        if (avcodec_open2(src.codecCtx, decoder, nullptr) < 0) return false;

        if (!createSwr(src)) return false;
        src.originSec = mediaOriginSeconds(src.fmtCtx);

        src.pkt = av_packet_alloc();
        src.frame = av_frame_alloc();
        if (!src.pkt || !src.frame) return false;

        seekSource(src, currentTimelineSec);
        return true;
    }

    void seekSource(ActiveSource& src, double targetTimelineSec) {
        if (!src.fmtCtx || src.streamIdx < 0) return;

        double offsetInClip = std::max(0.0, targetTimelineSec - src.info.timelineStartSec);
        double targetSourceSec = src.info.sourceStartSec + offsetInClip + src.originSec;

        AVStream* stream = src.fmtCtx->streams[src.streamIdx];
        int64_t targetPts = av_rescale_q(static_cast<int64_t>(targetSourceSec * AV_TIME_BASE),
                                        AV_TIME_BASE_Q,
                                        stream->time_base);

        int seekRet = av_seek_frame(src.fmtCtx, src.streamIdx, targetPts, AVSEEK_FLAG_BACKWARD);
        if (seekRet < 0) {
            src.eof = true;
            return;
        }

        if (src.codecCtx) {
            avcodec_flush_buffers(src.codecCtx);
        }
        if (src.swrCtx) {
            swr_init(src.swrCtx);
        }

        src.sampleBuffer.clear();
        src.bufferReadPos = 0;
        src.eof = false;
        src.currentTimelineSec = targetTimelineSec;
         
         
        src.discardUntilSourceSec = targetSourceSec;
    }

    int readSourceSamples(ActiveSource& src, int16_t* outBuf, int sampleCount) {
        if (src.currentTimelineSec < src.info.timelineStartSec) {
            return 0;
        }
        if (src.currentTimelineSec >= src.info.timelineStartSec + src.info.durationSec) {
            return 0;
        }

        size_t neededTotal = static_cast<size_t>(sampleCount) * CHANNELS;

        auto appendConverted = [&](std::vector<int16_t>& converted, int convertedCount, int64_t frameTs) {
            int skipSamples = 0;
            if (src.discardUntilSourceSec >= 0.0) {
                double frameStartSec = 0.0;
                bool haveTs = false;
                if (frameTs != AV_NOPTS_VALUE && src.fmtCtx && src.streamIdx >= 0) {
                    frameStartSec = frameTs * av_q2d(src.fmtCtx->streams[src.streamIdx]->time_base);
                    haveTs = true;
                }
                if (haveTs) {
                    double diff = src.discardUntilSourceSec - frameStartSec;
                    if (diff <= 0.0) {
                        src.discardUntilSourceSec = -1.0;
                    } else {
                        skipSamples = static_cast<int>(diff * SAMPLE_RATE);
                        if (skipSamples >= convertedCount) {
                            skipSamples = convertedCount;
                        } else {
                            src.discardUntilSourceSec = -1.0;
                        }
                    }
                } else {
                    src.discardUntilSourceSec = -1.0;
                }
            }
            if (convertedCount > skipSamples) {
                src.sampleBuffer.insert(src.sampleBuffer.end(),
                                        converted.begin() + (skipSamples * CHANNELS),
                                        converted.begin() + (convertedCount * CHANNELS));
            }
        };

        while ((src.sampleBuffer.size() - src.bufferReadPos) < neededTotal && !src.eof) {
            int ret = av_read_frame(src.fmtCtx, src.pkt);
            if (ret < 0) {
                src.eof = true;
                 
                if (src.swrCtx) {
                    int maxOut = swr_get_out_samples(src.swrCtx, 0);
                    if (maxOut > 0) {
                        std::vector<int16_t> converted(maxOut * CHANNELS);
                        uint8_t* outPtr = reinterpret_cast<uint8_t*>(converted.data());
                        int flushCount = swr_convert(src.swrCtx, &outPtr, maxOut, nullptr, 0);
                        if (flushCount > 0) {
                            appendConverted(converted, flushCount, AV_NOPTS_VALUE);
                        }
                    }
                }
                break;
            }

            if (src.pkt->stream_index == src.streamIdx) {
                ret = avcodec_send_packet(src.codecCtx, src.pkt);
                if (ret >= 0) {
                    while (avcodec_receive_frame(src.codecCtx, src.frame) == 0) {
                        int64_t frameTs = (src.frame->best_effort_timestamp != AV_NOPTS_VALUE)
                                              ? src.frame->best_effort_timestamp
                                              : src.frame->pts;
                        int maxOut = swr_get_out_samples(src.swrCtx, src.frame->nb_samples);
                        std::vector<int16_t> converted(maxOut * CHANNELS);
                        uint8_t* outPtr = reinterpret_cast<uint8_t*>(converted.data());
                        int convertedCount = swr_convert(src.swrCtx,
                                                         &outPtr,
                                                         maxOut,
                                                         const_cast<const uint8_t**>(src.frame->data),
                                                         src.frame->nb_samples);
                        if (convertedCount < 0) {
                             
                            if (!createSwr(src)) {
                                src.eof = true;
                                break;
                            }
                            continue;
                        }
                        if (convertedCount > 0) {
                            appendConverted(converted, convertedCount, frameTs);
                        }
                    }
                }
            }
            av_packet_unref(src.pkt);
        }

        size_t availableValues = src.sampleBuffer.size() - src.bufferReadPos;
        int availableSamples = static_cast<int>(availableValues / CHANNELS);
        int toCopy = std::min(availableSamples, sampleCount);

        if (toCopy > 0) {
            std::copy(src.sampleBuffer.begin() + src.bufferReadPos,
                      src.sampleBuffer.begin() + src.bufferReadPos + (toCopy * CHANNELS),
                      outBuf);
            src.bufferReadPos += (toCopy * CHANNELS);
            src.currentTimelineSec += static_cast<double>(toCopy) / SAMPLE_RATE;

            if (src.bufferReadPos >= src.sampleBuffer.size()) {
                src.sampleBuffer.clear();
                src.bufferReadPos = 0;
            }
        }

        return toCopy;
    }

     
    bool mixAudio(int16_t* dest, int sampleCount) {
        applyEnvelopes();
        m_mixer.reset(sampleCount);
        m_sourcePcm.resize(static_cast<size_t>(sampleCount) * CHANNELS);

        bool anyActive = false;

        for (auto& pSrc : m_sources) {
            if (!pSrc) continue;
            auto& src = *pSrc;

            if (m_mixTimelineSec < src.info.timelineStartSec + src.info.durationSec) {
                anyActive = true;
            }
            const double start=std::max(m_mixTimelineSec,src.info.timelineStartSec);
            const double end=std::min(m_mixTimelineSec+static_cast<double>(sampleCount)/SAMPLE_RATE,
                src.info.timelineStartSec+src.info.durationSec);
            if(end<=start) continue;
            std::fill(m_sourcePcm.begin(),m_sourcePcm.end(),0);
            const int prefix=std::clamp(static_cast<int>(std::llround((start-m_mixTimelineSec)*SAMPLE_RATE)),0,sampleCount);
            const int needed=std::clamp(static_cast<int>(std::llround((end-start)*SAMPLE_RATE)),0,sampleCount-prefix);
            if(src.currentTimelineSec<src.info.timelineStartSec) src.currentTimelineSec=start;
            const int samplesRead=readSourceSamples(src,m_sourcePcm.data()+prefix*CHANNELS,needed);
            m_mixer.addSource(m_sourcePcm.data(),prefix+samplesRead,src.info,m_mixTimelineSec,SAMPLE_RATE);
        }

        m_mixer.write(dest, sampleCount, m_masterVolume.load(), m_isMuted.load());
        m_mixTimelineSec+=static_cast<double>(sampleCount)/SAMPLE_RATE;

        return anyActive;
    }

    void playbackLoop() {
        while (m_running.load()) {
            if (!m_isPlaying.load()) {
                std::unique_lock<std::mutex> lock(m_cvMutex);
                m_cv.wait_for(lock, std::chrono::milliseconds(40), [this]() {
                    return !m_running.load() || m_isPlaying.load();
                });
                if (!m_running.load()) break;
                if (!m_isPlaying.load()) continue;
            }

#ifdef _WIN32
            const uint64_t playbackGeneration = m_playGeneration.load();
            bool finished = false;
            int freeIdx = -1;
            AudioBuffer* bufPtr = nullptr;
            bool noDevice = false;
            bool allBusy = false;
            {
                std::lock_guard<std::mutex> devLock(m_deviceMutex);
                noDevice = (m_hWaveOut == nullptr);
                if (!noDevice) {
                    for (int i = 0; i < NUM_BUFFERS; ++i) {
                        if (!m_buffers[i].prepared || (m_buffers[i].hdr.dwFlags & WHDR_DONE)) {
                            freeIdx = i;
                            break;
                        }
                    }
                    if (freeIdx < 0) {
                        allBusy = true;
                    } else {
                        auto& buf = m_buffers[freeIdx];
                        if (buf.prepared) {
                            waveOutUnprepareHeader(m_hWaveOut, &buf.hdr, sizeof(WAVEHDR));
                            buf.prepared = false;
                        }
                        bufPtr = &buf;
                    }
                }
            }

             
             
             
            if (noDevice) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                continue;
            }
            if (allBusy) {
                WaitForSingleObject(m_hAudioEvent, 20);
                continue;
            }

             
             
             
             
            {
                std::lock_guard<std::mutex> lock(m_sourceMutex);
                if (playbackGeneration != m_playGeneration.load() || !m_isPlaying.load()) continue;
                if (!mixAudio(reinterpret_cast<int16_t*>(bufPtr->data.data()), SAMPLES_PER_BUFFER)) {
                    finished = true;
                }
            }

            if (!finished) {
                std::lock_guard<std::mutex> devLock(m_deviceMutex);
                if (m_hWaveOut && m_isPlaying.load() && playbackGeneration == m_playGeneration.load()) {
                    bufPtr->hdr.lpData = reinterpret_cast<LPSTR>(bufPtr->data.data());
                    bufPtr->hdr.dwBufferLength = BUFFER_BYTES;
                    bufPtr->hdr.dwFlags = 0;

                    MMRESULT res = waveOutPrepareHeader(m_hWaveOut, &bufPtr->hdr, sizeof(WAVEHDR));
                    if (res == MMSYSERR_NOERROR) {
                        res = waveOutWrite(m_hWaveOut, &bufPtr->hdr, sizeof(WAVEHDR));
                        if (res == MMSYSERR_NOERROR) {
                            bufPtr->prepared = true;
                        } else {
                            waveOutUnprepareHeader(m_hWaveOut, &bufPtr->hdr, sizeof(WAVEHDR));
                            std::cerr << "[AudioPlayer] waveOutWrite falhou (codigo: " << res << ")\n";
                        }
                    } else {
                        std::cerr << "[AudioPlayer] waveOutPrepareHeader falhou (codigo: " << res << ")\n";
                    }
                }
            }
            if (finished) {
                 
                std::lock_guard<std::mutex> stateLock(m_stateMutex);
                if (playbackGeneration == m_playGeneration.load()) {
                    m_playbackStartTimelineSec.store(currentPlaybackTimeSec());
                    m_isPlaying.store(false);
                }
                continue;
            }
#else
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
#endif
        }
    }

    void playClips(const std::vector<AudioClipSource>& clips, double currentTimelineSec, bool autoStart = true) {
        uint64_t gen;
        {
            std::lock_guard<std::mutex> stateLock(m_stateMutex);
            gen = m_playGeneration.fetch_add(1) + 1;
            m_isPlaying.store(false);
            m_autoStart.store(autoStart);
            m_prepared.store(false);
        }
        { std::lock_guard<std::mutex> lock(m_envelopeMutex); m_envelopeOverrides.clear(); m_hasEnvelopeOverrides=false; }
#ifdef _WIN32
        {
            std::lock_guard<std::mutex> devLock(m_deviceMutex);
            if (m_hWaveOut) {
                waveOutReset(m_hWaveOut);
                for (int i = 0; i < NUM_BUFFERS; ++i) {
                    if (m_buffers[i].prepared) {
                        waveOutUnprepareHeader(m_hWaveOut, &m_buffers[i].hdr, sizeof(WAVEHDR));
                        m_buffers[i].prepared = false;
                    }
                }
            }
        }
#endif

         
         
         
        m_latestRequestSec.store(currentTimelineSec);
        {
            std::lock_guard<std::mutex> lock(m_openMutex);
            m_openJobClips = clips;
            m_openJobTimelineSec = currentTimelineSec;
            m_openJobGen = gen;
            m_openJobAppend = false;
            m_hasOpenJob = true;
        }
        m_cvOpen.notify_one();
    }

     
    void openWorkerLoop() {
        while (m_running.load()) {
            std::vector<AudioClipSource> clips;
            double tSec = 0.0;
            uint64_t gen = 0;
            bool append = false;
            {
                std::unique_lock<std::mutex> lock(m_openMutex);
                m_cvOpen.wait_for(lock, std::chrono::milliseconds(50), [this]() {
                    return !m_running.load() || m_hasOpenJob;
                });
                if (!m_running.load()) break;
                if (!m_hasOpenJob) continue;
                clips = std::move(m_openJobClips);
                tSec = m_openJobTimelineSec;
                gen = m_openJobGen;
                append = m_openJobAppend;
                m_hasOpenJob = false;
            }

            std::vector<std::unique_ptr<ActiveSource>> newSources;
            if(!append) {
                std::lock_guard<std::mutex> lock(m_sourceMutex);
                if(gen!=m_playGeneration.load()) continue;
                for(auto& source:m_sources) if(source) m_spareSources.push_back(std::move(source));
                m_sources.clear();
                while(m_spareSources.size()>16) m_spareSources.erase(m_spareSources.begin());
            }
            for (const auto& clip : clips) {
                if (clip.filePath.empty()) continue;
                std::unique_ptr<ActiveSource> src;
                {
                    std::lock_guard<std::mutex> lock(m_sourceMutex);
                    auto found=std::find_if(m_spareSources.begin(),m_spareSources.end(),[&](const auto& source) { return source && source->info.filePath==clip.filePath; });
                    if(found!=m_spareSources.end()) { src=std::move(*found); m_spareSources.erase(found); }
                }
                const bool reused=static_cast<bool>(src);
                if(!src) src=std::make_unique<ActiveSource>();
                src->info = clip;
                if(reused) seekSource(*src,tSec);
                if (reused || openSource(*src, tSec)) {
                    newSources.push_back(std::move(src));
                }
            }

            if (!m_running.load() || gen != m_playGeneration.load()) {
                continue;  
            }

            bool hasSources = false;
            {
                std::lock_guard<std::mutex> lock(m_sourceMutex);
                if (gen != m_playGeneration.load()) continue;
                double applySec = m_latestRequestSec.load();
                if(append) {
                    for(auto& source:newSources) {
                        auto existing=std::find_if(m_sources.begin(),m_sources.end(),[&](const auto& current) { return current && current->info.clipId==source->info.clipId; });
                        if(existing!=m_sources.end()) *existing=std::move(source); else m_sources.push_back(std::move(source));
                    }
                    m_sources.erase(std::remove_if(m_sources.begin(),m_sources.end(),[&](const auto& source) {
                        return source && source->info.timelineStartSec+source->info.durationSec<tSec-.1;
                    }),m_sources.end());
                    continue;
                }
                m_sources = std::move(newSources);
                m_mixTimelineSec=applySec;
                applyEnvelopes();
                hasSources = !m_sources.empty();
                if (hasSources && applySec != tSec) {
                     
                    for (auto& pSrc : m_sources) {
                        if (pSrc) seekSource(*pSrc, applySec);
                    }
                    tSec = applySec;
                }
            }

            m_playbackStartTimelineSec.store(tSec);
            m_playbackStartTicks.store(std::chrono::steady_clock::now().time_since_epoch().count());
#ifdef _WIN32
            if (hasSources) ensureDeviceOpen();
            if (!m_running.load() || gen != m_playGeneration.load()) continue;
            {
                std::lock_guard<std::mutex> devLock(m_deviceMutex);
                m_deviceStartSample = readDeviceSamplePos();
            }
#endif
            {
                std::lock_guard<std::mutex> stateLock(m_stateMutex);
                if (gen != m_playGeneration.load()) continue;
                m_prepared.store(hasSources);
                m_isPlaying.store(hasSources && m_autoStart.load());
            }
            if (hasSources && m_autoStart.load()) {
                m_cv.notify_one();
            }
        }
    }

    static bool sameSource(const AudioClipSource& a,const AudioClipSource& b) {
        return a.clipId==b.clipId && a.filePath==b.filePath && a.sourceStartSec==b.sourceStartSec
            && a.timelineStartSec==b.timelineStartSec && a.durationSec==b.durationSec;
    }
    bool hasSources(const std::vector<AudioClipSource>& clips) {
        std::lock_guard<std::mutex> lock(m_sourceMutex);
        for(const auto& clip:clips) if(std::none_of(m_sources.begin(),m_sources.end(),[&](const auto& source) {
            return source && sameSource(source->info,clip);
        })) return false;
        return true;
    }
    void queueClips(const std::vector<AudioClipSource>& clips,double time) {
        std::vector<AudioClipSource> missing;
        {
            std::lock_guard<std::mutex> lock(m_sourceMutex);
            for(const auto& clip:clips) if(std::none_of(m_sources.begin(),m_sources.end(),[&](const auto& source) {
                return source && sameSource(source->info,clip);
            })) missing.push_back(clip);
        }
        if(missing.empty()) return;
        std::lock_guard<std::mutex> lock(m_openMutex);
        if(m_hasOpenJob && !m_openJobAppend) return;
        if(!m_hasOpenJob) m_openJobClips.clear();
        for(const auto& clip:missing) if(std::none_of(m_openJobClips.begin(),m_openJobClips.end(),[&](const auto& pending) { return sameSource(pending,clip); }))
            m_openJobClips.push_back(clip);
        m_openJobTimelineSec=time; m_openJobGen=m_playGeneration.load(); m_openJobAppend=true; m_hasOpenJob=true;
        m_cvOpen.notify_one();
    }

    bool startPrepared() {
        std::lock_guard<std::mutex> stateLock(m_stateMutex);
        if (!m_prepared.load()) return false;
        m_playbackStartTicks.store(std::chrono::steady_clock::now().time_since_epoch().count());
#ifdef _WIN32
        {
            std::lock_guard<std::mutex> devLock(m_deviceMutex);
            m_deviceStartSample = readDeviceSamplePos();
        }
#endif
        m_isPlaying.store(true);
        m_cv.notify_one();
        return true;
    }

    void pause() {
        std::lock_guard<std::mutex> stateLock(m_stateMutex);
         
         
        m_playGeneration.fetch_add(1);
        m_prepared.store(false);
        pauseInternal();
    }

    void pauseInternal() {
        if (m_isPlaying.load()) {
            m_playbackStartTimelineSec.store(currentPlaybackTimeSec());
            m_playbackStartTicks.store(std::chrono::steady_clock::now().time_since_epoch().count());
        }
        m_isPlaying.store(false);
#ifdef _WIN32
        std::lock_guard<std::mutex> devLock(m_deviceMutex);
        if (m_hWaveOut) {
            waveOutReset(m_hWaveOut);
            for (int i = 0; i < NUM_BUFFERS; ++i) {
                if (m_buffers[i].prepared) {
                    waveOutUnprepareHeader(m_hWaveOut, &m_buffers[i].hdr, sizeof(WAVEHDR));
                    m_buffers[i].prepared = false;
                }
            }
        }
#endif
    }

    void stop() {
        pause();
        std::lock_guard<std::mutex> lock(m_sourceMutex);
        m_sources.clear();
        m_spareSources.clear();
    }

    void seek(double newTimelineSec) {
        bool wasPlaying = m_isPlaying.load();
         
         
        pauseInternal();

        m_latestRequestSec.store(newTimelineSec);
        {
            std::lock_guard<std::mutex> lock(m_openMutex);
            if (m_hasOpenJob) {
                m_openJobTimelineSec = newTimelineSec;
            }
        }

        m_playbackStartTimelineSec.store(newTimelineSec);
        m_playbackStartTicks.store(std::chrono::steady_clock::now().time_since_epoch().count());
#ifdef _WIN32
        {
            std::lock_guard<std::mutex> devLock(m_deviceMutex);
            m_deviceStartSample = readDeviceSamplePos();
        }
#endif

        {
            std::lock_guard<std::mutex> lock(m_sourceMutex);
            m_mixTimelineSec=newTimelineSec;
            for (auto& pSrc : m_sources) {
                if (pSrc) {
                    seekSource(*pSrc, newTimelineSec);
                }
            }
        }

        if (wasPlaying) {
            m_isPlaying.store(true);
            m_cv.notify_one();
        }
    }

    double currentPlaybackTimeSec() const {
        if (!m_isPlaying.load()) {
            return m_playbackStartTimelineSec.load();
        }
#ifdef _WIN32
        {
            std::lock_guard<std::mutex> devLock(m_deviceMutex);
            uint64_t pos = readDeviceSamplePos();
            if (pos >= m_deviceStartSample) {
                double delta = static_cast<double>(pos - m_deviceStartSample) / SAMPLE_RATE;
                return m_playbackStartTimelineSec.load() + delta;
            }
        }
#endif
        auto now = std::chrono::steady_clock::now();
        double elapsed = std::chrono::duration<double>(now - std::chrono::steady_clock::time_point(
            std::chrono::steady_clock::duration(m_playbackStartTicks.load()))).count();
        return m_playbackStartTimelineSec.load() + elapsed;
    }
};

AudioPlayer::AudioPlayer()
    : m_impl(std::make_unique<Impl>()) {}

AudioPlayer::~AudioPlayer() = default;

void AudioPlayer::playClips(const std::vector<AudioClipSource>& clips, double currentTimelineSec) {
    if (m_impl) m_impl->playClips(clips, currentTimelineSec);
}

void AudioPlayer::prepareClips(const std::vector<AudioClipSource>& clips, double time) {
    if (m_impl) m_impl->playClips(clips, time, false);
}
bool AudioPlayer::isPrepared() const { return m_impl && m_impl->m_prepared.load(); }
bool AudioPlayer::startPrepared() { return m_impl && m_impl->startPrepared(); }
void AudioPlayer::queueClips(const std::vector<AudioClipSource>& clips,double time) { if(m_impl) m_impl->queueClips(clips,time); }
bool AudioPlayer::hasSources(const std::vector<AudioClipSource>& clips) const { return m_impl && m_impl->hasSources(clips); }

void AudioPlayer::playClip(const std::string& filePath,
                           double sourceStartSec,
                           double durationSec,
                           double fadeInSec,
                           double fadeOutSec,
                           double timelineStartSec,
                           double volume,
                           double currentTimelineSec) {
    std::vector<AudioClipSource> list;
    AudioClipSource src;
    src.filePath = filePath;
    src.sourceStartSec = sourceStartSec;
    src.durationSec = durationSec;
    src.fadeInSec = fadeInSec;
    src.fadeOutSec = fadeOutSec;
    src.timelineStartSec = timelineStartSec;
    src.volume = volume;
    list.push_back(src);
    playClips(list, currentTimelineSec);
}

void AudioPlayer::pause() {
    if (m_impl) m_impl->pause();
}

void AudioPlayer::stop() {
    if (m_impl) m_impl->stop();
}

void AudioPlayer::seek(double newTimelineSec) {
    if (m_impl) m_impl->seek(newTimelineSec);
}

void AudioPlayer::updateEnvelopes(const std::vector<AudioClipSource>& clips) {
    if (m_impl) m_impl->updateEnvelopes(clips);
}

void AudioPlayer::setMasterVolume(double volume) {
    if (m_impl) m_impl->m_masterVolume.store(std::clamp(volume, 0.0, 1.0));
}

double AudioPlayer::masterVolume() const {
    return m_impl ? m_impl->m_masterVolume.load() : 1.0;
}

void AudioPlayer::setMuted(bool muted) {
    if (m_impl) m_impl->m_isMuted.store(muted);
}

bool AudioPlayer::isMuted() const {
    return m_impl ? m_impl->m_isMuted.load() : false;
}

bool AudioPlayer::isPlaying() const {
    return m_impl ? m_impl->m_isPlaying.load() : false;
}

double AudioPlayer::currentPlaybackTimeSec() const {
    return m_impl ? m_impl->currentPlaybackTimeSec() : 0.0;
}

}
