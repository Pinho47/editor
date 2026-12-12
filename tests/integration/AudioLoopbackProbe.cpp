// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "AudioLoopbackProbe.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <audioclient.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#endif

namespace {
#ifdef _WIN32
template<typename T>
class ComPtr {
public:
    ~ComPtr() { reset(); }
    ComPtr() = default;
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    T** put() {
        reset();
        return &m_ptr;
    }
    T* get() const { return m_ptr; }
    T* operator->() const { return m_ptr; }
    explicit operator bool() const { return m_ptr != nullptr; }

private:
    void reset() {
        if (m_ptr) {
            m_ptr->Release();
            m_ptr = nullptr;
        }
    }
    T* m_ptr{nullptr};
};

class ComApartment {
public:
    ComApartment() : m_result(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComApartment() {
        if (SUCCEEDED(m_result)) CoUninitialize();
    }
    HRESULT result() const { return m_result; }

private:
    HRESULT m_result;
};

std::string hresultText(const char* operation, HRESULT result) {
    char code[16]{};
    std::snprintf(code, sizeof(code), "0x%08lx", static_cast<unsigned long>(result));
    return std::string(operation) + " failed with HRESULT " + code;
}

class WasapiLoopbackCapture {
public:
    enum class InitResult { Ready, NoDefaultEndpoint };

    WasapiLoopbackCapture() = default;
    WasapiLoopbackCapture(const WasapiLoopbackCapture&) = delete;
    WasapiLoopbackCapture& operator=(const WasapiLoopbackCapture&) = delete;

    ~WasapiLoopbackCapture() {
        stop();
        if (m_format) CoTaskMemFree(m_format);
    }

    InitResult initialize(std::string& error) {
        if (FAILED(m_com.result()) && m_com.result() != RPC_E_CHANGED_MODE) {
            error = hresultText("CoInitializeEx", m_com.result());
            throw std::runtime_error(error);
        }
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      __uuidof(IMMDeviceEnumerator),
                                      reinterpret_cast<void**>(m_enumerator.put()));
        if (FAILED(hr)) {
            error = hresultText("CoCreateInstance(MMDeviceEnumerator)", hr);
            throw std::runtime_error(error);
        }
        hr = m_enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, m_device.put());
        if (FAILED(hr)) {
            error = hresultText("GetDefaultAudioEndpoint", hr);
            return InitResult::NoDefaultEndpoint;
        }
        hr = m_device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                reinterpret_cast<void**>(m_audioClient.put()));
        if (FAILED(hr)) {
            error = hresultText("IMMDevice::Activate(IAudioClient)", hr);
            throw std::runtime_error(error);
        }
        hr = m_audioClient->GetMixFormat(&m_format);
        if (FAILED(hr) || !m_format) {
            error = hresultText("IAudioClient::GetMixFormat", hr);
            throw std::runtime_error(error);
        }
        if (!isSupportedFormat(m_format)) {
            error = "Default render endpoint uses an unsupported loopback sample format";
            throw std::runtime_error(error);
        }
        hr = m_audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                       AUDCLNT_STREAMFLAGS_LOOPBACK,
                                       2'000'000,
                                       0,
                                       m_format,
                                       nullptr);
        if (FAILED(hr)) {
            error = hresultText("IAudioClient::Initialize(loopback)", hr);
            throw std::runtime_error(error);
        }
        hr = m_audioClient->GetService(__uuidof(IAudioCaptureClient),
                                       reinterpret_cast<void**>(m_captureClient.put()));
        if (FAILED(hr)) {
            error = hresultText("IAudioClient::GetService(IAudioCaptureClient)", hr);
            throw std::runtime_error(error);
        }
        hr = m_audioClient->Start();
        if (FAILED(hr)) {
            error = hresultText("IAudioClient::Start", hr);
            throw std::runtime_error(error);
        }
        m_started = true;
        return InitResult::Ready;
    }

    bool captureFor(std::chrono::milliseconds duration,
                    double frequencyHz,
                    const std::function<void()>& startPlayback,
                    test_support::AudioLoopbackMeasurement& measurement,
                    std::string& error) {
        std::vector<float> samples;
        const auto start = std::chrono::steady_clock::now();
        uint64_t capturedFrames = 0;
        startPlayback();

        while (std::chrono::steady_clock::now() - start < duration) {
            UINT32 packetFrames = 0;
            HRESULT hr = m_captureClient->GetNextPacketSize(&packetFrames);
            if (FAILED(hr)) {
                error = hresultText("IAudioCaptureClient::GetNextPacketSize", hr);
                return false;
            }
            while (packetFrames > 0) {
                BYTE* packet = nullptr;
                DWORD flags = 0;
                hr = m_captureClient->GetBuffer(&packet, &packetFrames, &flags, nullptr, nullptr);
                if (FAILED(hr)) {
                    error = hresultText("IAudioCaptureClient::GetBuffer", hr);
                    return false;
                }
                for (UINT32 frame = 0; frame < packetFrames; ++frame) {
                    float value = 0.0f;
                    if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) == 0 && packet) {
                        const BYTE* frameData = packet + static_cast<size_t>(frame) * m_format->nBlockAlign;
                        if (!decodeSample(frameData, 0, value)) {
                            m_captureClient->ReleaseBuffer(packetFrames);
                            error = "Could not decode the default endpoint loopback sample format";
                            return false;
                        }
                    }
                    samples.push_back(value);
                }
                capturedFrames += packetFrames;
                hr = m_captureClient->ReleaseBuffer(packetFrames);
                if (FAILED(hr)) {
                    error = hresultText("IAudioCaptureClient::ReleaseBuffer", hr);
                    return false;
                }
                packetFrames = 0;
                hr = m_captureClient->GetNextPacketSize(&packetFrames);
                if (FAILED(hr)) {
                    error = hresultText("IAudioCaptureClient::GetNextPacketSize", hr);
                    return false;
                }
            }
            if (QCoreApplication::instance()) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            }
            QThread::msleep(5);
        }

        measurement.capturedFrames = capturedFrames;
        measurement.sampleRate = m_format->nSamplesPerSec;
        measurement.channels = m_format->nChannels;
        measurement.toneAmplitude = maximumToneAmplitude(
            samples, m_format->nSamplesPerSec, frequencyHz, measurement.firstToneTimeSec);
        return true;
    }

    WORD channels() const { return m_format ? m_format->nChannels : 0; }
    DWORD sampleRate() const { return m_format ? m_format->nSamplesPerSec : 0; }

    void stop() {
        if (m_started && m_audioClient) {
            m_audioClient->Stop();
            m_started = false;
        }
    }

private:
    static bool isSupportedFormat(const WAVEFORMATEX* format) {
        if (!format || format->nChannels == 0 || format->nSamplesPerSec == 0
            || format->nBlockAlign == 0) return false;
        WORD tag = format->wFormatTag;
        if (tag == WAVE_FORMAT_EXTENSIBLE) {
            const auto* extensible = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(format);
            if (IsEqualGUID(extensible->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT)) {
                tag = WAVE_FORMAT_IEEE_FLOAT;
            } else if (IsEqualGUID(extensible->SubFormat, KSDATAFORMAT_SUBTYPE_PCM)) {
                tag = WAVE_FORMAT_PCM;
            }
        }
        if (tag == WAVE_FORMAT_IEEE_FLOAT) {
            return format->wBitsPerSample == 32 || format->wBitsPerSample == 64;
        }
        if (tag == WAVE_FORMAT_PCM) {
            return format->wBitsPerSample == 8 || format->wBitsPerSample == 16
                || format->wBitsPerSample == 24 || format->wBitsPerSample == 32;
        }
        return false;
    }

    bool decodeSample(const BYTE* frameData, WORD channel, float& value) const {
        if (!frameData || channel >= m_format->nChannels) return false;
        WORD tag = m_format->wFormatTag;
        if (tag == WAVE_FORMAT_EXTENSIBLE) {
            const auto* extensible = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(m_format);
            if (IsEqualGUID(extensible->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT)) {
                tag = WAVE_FORMAT_IEEE_FLOAT;
            } else if (IsEqualGUID(extensible->SubFormat, KSDATAFORMAT_SUBTYPE_PCM)) {
                tag = WAVE_FORMAT_PCM;
            }
        }
        const size_t bytesPerSample = (m_format->wBitsPerSample + 7u) / 8u;
        const BYTE* sample = frameData + static_cast<size_t>(channel) * bytesPerSample;
        if (tag == WAVE_FORMAT_IEEE_FLOAT && m_format->wBitsPerSample == 32) {
            std::memcpy(&value, sample, sizeof(value));
            return std::isfinite(value);
        }
        if (tag == WAVE_FORMAT_IEEE_FLOAT && m_format->wBitsPerSample == 64) {
            double wide = 0.0;
            std::memcpy(&wide, sample, sizeof(wide));
            value = static_cast<float>(wide);
            return std::isfinite(value);
        }
        if (tag != WAVE_FORMAT_PCM) return false;
        switch (m_format->wBitsPerSample) {
        case 8:
            value = (static_cast<int>(sample[0]) - 128) / 128.0f;
            return true;
        case 16: {
            int16_t pcm = 0;
            std::memcpy(&pcm, sample, sizeof(pcm));
            value = pcm / 32768.0f;
            return true;
        }
        case 24: {
            int32_t pcm = static_cast<int32_t>(sample[0])
                | (static_cast<int32_t>(sample[1]) << 8)
                | (static_cast<int32_t>(sample[2]) << 16);
            if ((pcm & 0x00800000) != 0) pcm |= static_cast<int32_t>(0xff000000);
            value = pcm / 8388608.0f;
            return true;
        }
        case 32: {
            int32_t pcm = 0;
            std::memcpy(&pcm, sample, sizeof(pcm));
            value = static_cast<float>(static_cast<double>(pcm) / 2147483648.0);
            return true;
        }
        default:
            return false;
        }
    }

    static float maximumToneAmplitude(const std::vector<float>& samples,
                                      DWORD sampleRate,
                                      double frequencyHz,
                                      double& firstToneTimeSec) {
        constexpr size_t windowSize = 4096;
        constexpr size_t hopSize = 1024;
        if (sampleRate == 0 || samples.size() < windowSize) return 0.0f;
        float maximum = 0.0f;
        for (size_t start = 0; start + windowSize <= samples.size(); start += hopSize) {
            double real = 0.0;
            double imaginary = 0.0;
            for (size_t index = 0; index < windowSize; ++index) {
                const double phase = 6.28318530717958647692 * frequencyHz * index / sampleRate;
                const double value = samples[start + index];
                real += value * std::cos(phase);
                imaginary -= value * std::sin(phase);
            }
            const float amplitude = static_cast<float>(2.0 * std::hypot(real, imaginary) / windowSize);
            maximum = std::max(maximum, amplitude);
            if (firstToneTimeSec < 0.0 && amplitude > 0.005f) {
                firstToneTimeSec = static_cast<double>(start) / sampleRate;
            }
        }
        return maximum;
    }

    ComApartment m_com;
    ComPtr<IMMDeviceEnumerator> m_enumerator;
    ComPtr<IMMDevice> m_device;
    ComPtr<IAudioClient> m_audioClient;
    ComPtr<IAudioCaptureClient> m_captureClient;
    WAVEFORMATEX* m_format{nullptr};
    bool m_started{false};
};
#endif
}

namespace test_support {
AudioLoopbackStatus captureAudioLoopback(
    std::chrono::milliseconds duration,
    double frequencyHz,
    const std::function<void()>& startPlayback,
    AudioLoopbackMeasurement& measurement,
    std::string& error) {
#ifdef _WIN32
    WasapiLoopbackCapture capture;
    try {
        if (capture.initialize(error) == WasapiLoopbackCapture::InitResult::NoDefaultEndpoint) {
            return AudioLoopbackStatus::NoDefaultEndpoint;
        }
        if (!capture.captureFor(duration, frequencyHz, startPlayback, measurement, error)) {
            return AudioLoopbackStatus::Failed;
        }
        return AudioLoopbackStatus::Captured;
    } catch (const std::exception& exception) {
        error = exception.what();
        return AudioLoopbackStatus::Failed;
    }
#else
    Q_UNUSED(duration);
    Q_UNUSED(frequencyHz);
    Q_UNUSED(startPlayback);
    Q_UNUSED(measurement);
    error = "WASAPI loopback is only available on Windows";
    return AudioLoopbackStatus::UnsupportedPlatform;
#endif
}
}
