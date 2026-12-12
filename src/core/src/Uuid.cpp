// SPDX-FileCopyrightText: 2026 Pinho
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/Uuid.h"

#include <cstdio>
#include <random>

#ifdef _WIN32
#include <objbase.h>
#include <iomanip>
#include <sstream>
#endif

namespace editor::core {

namespace {

std::string randomUuidV4() {
    static thread_local std::mt19937_64 rng{std::random_device{}()};
    uint64_t a = rng();
    uint64_t b = rng();
    uint8_t bytes[16];
    for (int i = 0; i < 8; ++i) bytes[i] = static_cast<uint8_t>(a >> (i * 8));
    for (int i = 0; i < 8; ++i) bytes[8 + i] = static_cast<uint8_t>(b >> (i * 8));
    bytes[6] = static_cast<uint8_t>((bytes[6] & 0x0F) | 0x40);  
    bytes[8] = static_cast<uint8_t>((bytes[8] & 0x3F) | 0x80);  
    char buf[40];
    snprintf(buf, sizeof(buf),
        "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
        bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7],
        bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]);
    return std::string(buf);
}

}

std::string Uuid::generate() {
#ifdef _WIN32
    GUID guid;
    if (CoCreateGuid(&guid) == S_OK) {
        char buf[40];
        snprintf(buf, sizeof(buf),
            "%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
            guid.Data1, guid.Data2, guid.Data3,
            guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3],
            guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]);
        return std::string(buf);
    }
#endif
    return randomUuidV4();
}

}
