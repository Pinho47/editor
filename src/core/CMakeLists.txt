# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

add_library(editor_core STATIC
    src/Rational.cpp
    src/RationalTime.cpp
    src/Uuid.cpp
)

target_include_directories(editor_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

if (WIN32)
    target_link_libraries(editor_core PUBLIC Ole32)
endif()
