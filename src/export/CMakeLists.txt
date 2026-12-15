# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

add_library(editor_export STATIC
    src/ExportPipeline.cpp
    src/D3D11VideoProcessor.cpp
)

if(WIN32)
    target_link_libraries(editor_export PRIVATE d3d11)
endif()

target_include_directories(editor_export PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
    ${FFMPEG_INCLUDE_DIRS}
)

target_link_libraries(editor_export PUBLIC
    editor_core
    editor_media
    ${FFMPEG_LIBRARIES}
)
