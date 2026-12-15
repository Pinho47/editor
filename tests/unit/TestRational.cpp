// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/Rational.h"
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
    std::cout << "[TestRational] Iniciando testes...\n";

    Rational r1(2, 4);
    TEST_ASSERT(r1.num() == 1 && r1.den() == 2);

    Rational r2(60000, 1001);
    TEST_ASSERT(r2.num() == 60000 && r2.den() == 1001);

    Rational r3(-10, -20);
    TEST_ASSERT(r3.num() == 1 && r3.den() == 2);

    Rational r4(5, -15);
    TEST_ASSERT(r4.num() == -1 && r4.den() == 3);

    Rational sum = Rational(1, 3) + Rational(1, 6);
    TEST_ASSERT(sum == Rational(1, 2));

    Rational diff = Rational(1, 2) - Rational(1, 3);
    TEST_ASSERT(diff == Rational(1, 6));

    Rational prod = Rational(2, 3) * Rational(3, 4);
    TEST_ASSERT(prod == Rational(1, 2));

    Rational div = Rational(1, 2) / Rational(1, 4);
    TEST_ASSERT(div == Rational(2, 1));

    TEST_ASSERT(Rational(1, 3) < Rational(1, 2));
    TEST_ASSERT(Rational(3, 4) > Rational(2, 3));
    TEST_ASSERT(Rational(2, 4) == Rational(1, 2));

    Rational inv = Rational(30000, 1001).inverted();
    TEST_ASSERT(inv.num() == 1001 && inv.den() == 30000);

    double val = Rational(1, 2).toDouble();
    TEST_ASSERT(std::abs(val - 0.5) < 1e-9);

    std::cout << "[TestRational] Todos os testes passaram com sucesso!\n";
    return 0;
}
