# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(Qt6 REQUIRED COMPONENTS Core)

add_library(editor_timeline STATIC
    src/Project.cpp
)

target_include_directories(editor_timeline PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_link_libraries(editor_timeline PUBLIC
    editor_core
    Qt6::Core
)
