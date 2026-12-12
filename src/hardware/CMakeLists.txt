# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

add_library(editor_hardware STATIC
    src/GpuDiscoveryService.cpp
    src/EncoderCapabilities.cpp
)

target_include_directories(editor_hardware PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
    ${FFMPEG_INCLUDE_DIRS}
)

target_link_libraries(editor_hardware PUBLIC
    editor_core
    ${FFMPEG_LIBRARIES}
)

if (WIN32)
    target_link_libraries(editor_hardware PUBLIC dxgi d3d11)
endif()
