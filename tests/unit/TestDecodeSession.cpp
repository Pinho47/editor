// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "media/DecodeSession.h"
#include <iostream>
#include <vector>
#include <filesystem>
#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <chrono>

#include "../TestMediaFixture.h"

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/display.h>
}
#include "media/MediaProbe.h"
#include "media/HdrToneMap.h"

#define TEST_ASSERT(expr) \
    do { \
        if (!(expr)) { \
            std::cerr << "Falha na asserção na linha " << __LINE__ << ": " #expr "\n"; \
            std::abort(); \
        } \
    } while(0)

using namespace editor::core;
using namespace editor::media;

namespace {

std::filesystem::path remuxWithStartOffset(const std::filesystem::path& input, double offsetSeconds,
                                          int clockwiseRotation = 0) {
    const auto output = std::filesystem::temp_directory_path()
        / (clockwiseRotation != 0 ? "editor_test_media_rotated.mp4" : "editor_test_media_offset.mkv");
    AVFormatContext* source = nullptr;
    if (avformat_open_input(&source, input.string().c_str(), nullptr, nullptr) < 0) return {};
    AVFormatContext* target = nullptr;
    bool ok = avformat_find_stream_info(source, nullptr) >= 0
        && avformat_alloc_output_context2(&target, nullptr, clockwiseRotation != 0 ? "mp4" : "matroska",
                                          output.string().c_str()) >= 0
        && target;
    for (unsigned int i = 0; ok && i < source->nb_streams; ++i) {
        AVStream* stream = avformat_new_stream(target, nullptr);
        ok = stream && avcodec_parameters_copy(stream->codecpar, source->streams[i]->codecpar) >= 0;
        if (ok) {
            stream->codecpar->codec_tag = 0;
            stream->time_base = source->streams[i]->time_base;
            if (clockwiseRotation != 0 && stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
                AVPacketSideData* matrix = av_packet_side_data_new(
                    &stream->codecpar->coded_side_data, &stream->codecpar->nb_coded_side_data,
                    AV_PKT_DATA_DISPLAYMATRIX, 9 * sizeof(int32_t), 0);
                ok = matrix != nullptr;
                if (ok) av_display_rotation_set(reinterpret_cast<int32_t*>(matrix->data), clockwiseRotation);
            }
        }
    }
    ok = ok && avio_open(&target->pb, output.string().c_str(), AVIO_FLAG_WRITE) >= 0
        && avformat_write_header(target, nullptr) >= 0;
    AVPacket* packet = av_packet_alloc();
    while (ok && av_read_frame(source, packet) >= 0) {
        const AVRational inBase = source->streams[packet->stream_index]->time_base;
        const AVRational outBase = target->streams[packet->stream_index]->time_base;
        av_packet_rescale_ts(packet, inBase, outBase);
        const int64_t shift = av_rescale_q(static_cast<int64_t>(offsetSeconds * 1000000.0),
                                           AVRational{1, 1000000}, outBase);
        if (packet->pts != AV_NOPTS_VALUE) packet->pts += shift;
        if (packet->dts != AV_NOPTS_VALUE) packet->dts += shift;
        ok = av_interleaved_write_frame(target, packet) >= 0;
        av_packet_unref(packet);
    }
    av_packet_free(&packet);
    if (ok) ok = av_write_trailer(target) >= 0;
    if (target) {
        if (target->pb) avio_closep(&target->pb);
        avformat_free_context(target);
    }
    avformat_close_input(&source);
    return ok ? output : std::filesystem::path{};
}

}

int main(int argc, char* argv[]) {
    std::cout << "[TestDecodeSession] Iniciando teste de decodificacao e seek de video...\n";

    if (argc > 2) {
        std::cerr << "Uso: TestDecodeSession.exe [arquivo-de-video]\n";
        return 2;
    }

    const std::filesystem::path testVideo = argc == 2
        ? std::filesystem::path(argv[1])
        : test_support::ensureVideoFixture();
    if (testVideo.empty()) {
        std::cerr << "[TestDecodeSession] Não foi possível criar a mídia de teste.\n";
        return 1;
    }

    DecodeSession session;
    auto openRes = session.open(testVideo);
    TEST_ASSERT(openRes.isOk());
    TEST_ASSERT(session.isOpen());
    TEST_ASSERT(!session.isHardwareAccelerated());

    std::cout << "Video aberto: " << session.videoWidth() << "x" << session.videoHeight()
              << " | TimeBase: " << session.timeBase().toString()
              << " | Duracao: " << session.duration().toSeconds() << " s\n";

    TEST_ASSERT(session.videoWidth() > 0);
    TEST_ASSERT(session.videoHeight() > 0);

    const double scale = std::min({
        1.0,
        1280.0 / static_cast<double>(session.videoWidth()),
        720.0 / static_cast<double>(session.videoHeight())
    });
    const int targetW = std::max(2, static_cast<int>(session.videoWidth() * scale) & ~1);
    const int targetH = std::max(2, static_cast<int>(session.videoHeight() * scale) & ~1);
    std::vector<uint8_t> rgbaBuffer;
    RationalTime pts;

    for (int i = 0; i < 5; ++i) {
        auto readRes = session.readNextVideoFrame(targetW, targetH, rgbaBuffer, pts);
        TEST_ASSERT(readRes.isOk());
        TEST_ASSERT(readRes.value() == true);
        TEST_ASSERT(rgbaBuffer.size() == targetW * targetH * 4);
        if (i == 0) {
            std::cout << "  Decode HW (frame recebido): "
                      << (session.isHardwareAccelerated() ? "sim" : "não") << "\n";
        }
        std::cout << "  Frame " << i << " decodificado com sucesso. PTS: " << pts.toSeconds() << " s\n";
    }

    const double durationSeconds = session.duration().toSeconds();
    const double seekTargetSeconds = std::clamp(std::min(10.0, durationSeconds - 0.1), 0.0, durationSeconds);
    RationalTime seekTarget = RationalTime::fromSeconds(seekTargetSeconds, session.timeBase());
    std::cout << "Executando Seek para " << seekTargetSeconds << " s...\n";
    int cancelChecks = 0;
    RationalTime cancelledPts;
    auto cancelledSeek = session.seekToExactFrameDirect(
        seekTarget, targetW, targetH, rgbaBuffer.data(), targetW * 4, cancelledPts,
        [&cancelChecks] { return ++cancelChecks >= 4; });
    TEST_ASSERT(cancelledSeek.isOk());
    TEST_ASSERT(!cancelledSeek.value());
    TEST_ASSERT(cancelChecks >= 4);

    const auto seekStart = std::chrono::steady_clock::now();
    if (argc == 2) {
         
         
        size_t observedScrubFrames = 0;
        auto exactSeek = session.seekToExactFrameDirect(
            seekTarget, targetW, targetH, rgbaBuffer.data(), targetW * 4, pts,
            [] { return false; },
            [&observedScrubFrames](const RationalTime& samplePts, const uint8_t* rgba,
                                   int width, int height, int stride) {
                TEST_ASSERT(rgba != nullptr);
                TEST_ASSERT(width > 0 && height > 0 && stride >= width * 4);
                TEST_ASSERT(samplePts.toSeconds() < 10.0);
                ++observedScrubFrames;
            });
        TEST_ASSERT(exactSeek.isOk());
        TEST_ASSERT(exactSeek.value());
        TEST_ASSERT(std::abs(pts.toSeconds() - seekTargetSeconds) <= 0.1);
        TEST_ASSERT(observedScrubFrames > 0);
        std::cout << "  Quadros intermediarios adicionados ao cache de scrub: "
                  << observedScrubFrames << ".\n";
    } else {
         
         
        auto seekRes = session.seek(seekTarget);
        TEST_ASSERT(seekRes.isOk());

        auto readAfterSeek = session.readNextVideoFrame(targetW, targetH, rgbaBuffer, pts);
        TEST_ASSERT(readAfterSeek.isOk());
        TEST_ASSERT(readAfterSeek.value() == true);
        TEST_ASSERT(pts.toSeconds() >= std::max(0.0, seekTargetSeconds - 2.0));
        TEST_ASSERT(pts.toSeconds() <= std::min(durationSeconds + 0.1, seekTargetSeconds + 2.0));
    }
    const double seekMs = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - seekStart).count();
    std::cout << "  Seek request handled in " << seekMs << " ms.\n";
    std::cout << "  Frame apos seek decodificado com sucesso. PTS: " << pts.toSeconds() << " s\n";

    session.close();
    TEST_ASSERT(!session.isOpen());

    if (argc != 2) {
        const auto shiftedPath = remuxWithStartOffset(testVideo, 1.4);
        TEST_ASSERT(!shiftedPath.empty());
        DecodeSession original;
        DecodeSession shifted;
        TEST_ASSERT(original.open(testVideo).isOk());
        TEST_ASSERT(shifted.open(shiftedPath).isOk());
        TEST_ASSERT(std::abs(shifted.videoStartSeconds() - original.videoStartSeconds() - 1.4) < 0.05);
        std::vector<uint8_t> first;
        RationalTime firstPts;
        TEST_ASSERT(shifted.readNextVideoFrame(targetW, targetH, first, firstPts).value());
        TEST_ASSERT(std::abs(firstPts.toSeconds()) < 0.05);
        std::vector<uint8_t> left;
        std::vector<uint8_t> right;
        RationalTime leftPts;
        RationalTime rightPts;
        TEST_ASSERT(original.seekToExactFrame(RationalTime::fromSeconds(2.0, original.timeBase()),
                                              targetW, targetH, left, leftPts).value());
        TEST_ASSERT(shifted.seekToExactFrame(RationalTime::fromSeconds(2.0, shifted.timeBase()),
                                             targetW, targetH, right, rightPts).value());
        TEST_ASSERT(std::abs(leftPts.toSeconds() - rightPts.toSeconds()) < 0.02);
        TEST_ASSERT(left.size() == right.size());
        double difference = 0.0;
        for (size_t i = 0; i < left.size(); ++i) difference += std::abs(int(left[i]) - int(right[i]));
        TEST_ASSERT(difference / static_cast<double>(left.size()) < 2.0);
        std::error_code removeError;
        shifted.close();
        std::filesystem::remove(shiftedPath, removeError);
        std::cout << "  Origem temporal (start_time 1,4 s) alinhada ao tempo de mídia: OK\n";

        const auto rotatedPath = remuxWithStartOffset(testVideo, 0.0, 90);
        TEST_ASSERT(!rotatedPath.empty());
        MediaProbe rotatedProbe;
        const auto rotatedInfo = rotatedProbe.probe(rotatedPath);
        TEST_ASSERT(rotatedInfo.isOk() && rotatedInfo.value().primaryVideo());
        TEST_ASSERT(rotatedInfo.value().primaryVideo()->rotation == 90);
        TEST_ASSERT(rotatedInfo.value().primaryVideo()->displayWidth == 180);
        TEST_ASSERT(rotatedInfo.value().primaryVideo()->displayHeight == 320);
        DecodeSession rotated;
        TEST_ASSERT(rotated.open(rotatedPath, nullptr, false).isOk());
        TEST_ASSERT(rotated.rotationDegrees() == 90);
        TEST_ASSERT(rotated.displayWidth() == 180 && rotated.displayHeight() == 320);
        std::vector<uint8_t> upright;
        RationalTime uprightPts;
        TEST_ASSERT(rotated.readNextVideoFrame(0, 0, upright, uprightPts).value());
        TEST_ASSERT(upright.size() == static_cast<size_t>(180 * 320 * 4));
        const uint8_t* pixel = upright.data() + (static_cast<size_t>(100) * 180 + 10) * 4;
        TEST_ASSERT(std::abs(int(pixel[0]) - 100) < 16);
        TEST_ASSERT(std::abs(int(pixel[1]) - 169) < 16);
        rotated.close();
        std::filesystem::remove(rotatedPath, removeError);
        std::cout << "  Rotação 90° (matriz de exibição) aplicada no quadro decodificado: OK\n";
    }

    {
        const auto pqCode = [](double nits) {
            constexpr double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0;
            constexpr double c1 = 3424.0 / 4096.0, c2 = 2413.0 / 4096.0 * 32.0, c3 = 2392.0 / 4096.0 * 32.0;
            const double y = std::pow(nits / 10000.0, m1);
            return static_cast<uint16_t>(std::lround(std::pow((c1 + c2 * y) / (1.0 + c3 * y), m2) * 65535.0));
        };
        const uint16_t pixels[12] = {0, 0, 0, 65535, pqCode(203), pqCode(203), pqCode(203), 65535,
                                     pqCode(1000), pqCode(1000), pqCode(1000), 65535};
        uint8_t mapped[12]{};
        toneMapHdrRgba64(pixels, 3, 1, 3 * 8, mapped, 3 * 4, AVCOL_TRC_SMPTE2084);
        TEST_ASSERT(mapped[0] < 3);
        TEST_ASSERT(mapped[4] > 225 && mapped[4] < 252);
        TEST_ASSERT(mapped[8] >= mapped[4] && mapped[8] <= 255);
        TEST_ASSERT(std::abs(int(mapped[4]) - int(mapped[5])) < 3);
        std::cout << "  Mapeamento HDR (PQ) para SDR: OK\n";
    }

    std::cout << "[TestDecodeSession] Gate A (Decodificacao, Escalonamento RGBA e Seek) APROVADO COM SUCESSO!\n";
    return 0;
}
