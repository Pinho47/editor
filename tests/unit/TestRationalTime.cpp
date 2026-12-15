// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/RationalTime.h"
#include <iostream>
#include <cstdlib>
#include <cmath>

#define TEST_ASSERT(expr) \
    do { \
        if (!(expr)) { \
            std::cerr << "Falha na asserção na linha " << __LINE__ << ": " #expr "\n"; \
            std::abort(); \
        } \
    } while(0)

using namespace editor::core;

int main() {
    std::cout << "[TestRationalTime] Iniciando testes...\n";

    Rational fps30(30, 1);
    Rational timeBase30(1, 30);

    RationalTime t1(90, timeBase30);
    TEST_ASSERT(std::abs(t1.toSeconds() - 3.0) < 1e-9);

    Rational audioTimeBase(1, 48000);
    RationalTime tAudio = t1.rescaledTo(audioTimeBase);
    TEST_ASSERT(tAudio.ticks() == 144000);
    TEST_ASSERT(std::abs(tAudio.toSeconds() - 3.0) < 1e-9);

    TEST_ASSERT(t1.toFrameIndex(fps30) == 90);

    RationalTime tHour(108000, timeBase30);
    std::string tc = tHour.toTimecode(fps30, false);
    TEST_ASSERT(tc == "01:00:00:00");

    RationalTime tMixed(2505, timeBase30);
    TEST_ASSERT(tMixed.toTimecode(fps30, false) == "00:01:23:15");

    RationalTime tA(30, timeBase30);
    RationalTime tB(48000, audioTimeBase);
    RationalTime tSum = tA + tB;
    TEST_ASSERT(tSum.ticks() == 60);
    TEST_ASSERT(std::abs(tSum.toSeconds() - 2.0) < 1e-9);

    std::cout << "[TestRationalTime] Todos os testes passaram com sucesso!\n";
    return 0;
}
