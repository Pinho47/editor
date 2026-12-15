// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/Rational.h"
#include <iostream>
#include <sstream>

namespace editor::core {

std::string Rational::toString() const {
    std::ostringstream oss;
    oss << m_num << "/" << m_den;
    return oss.str();
}

std::ostream& operator<<(std::ostream& os, const Rational& r) {
    return os << r.toString();
}

}
