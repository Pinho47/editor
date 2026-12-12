# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

add_library(editor_media STATIC
    src/MediaProbe.cpp
    src/DecodeSession.cpp
    src/AudioPlayer.cpp
    src/AudioMixer.cpp
    src/AudioWaveform.cpp
)

target_include_directories(editor_media PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
    ${FFMPEG_INCLUDE_DIRS}
)

target_link_libraries(editor_media PUBLIC
    editor_core
    ${FFMPEG_LIBRARIES}
)

if (WIN32)
    target_link_libraries(editor_media PUBLIC winmm)
endif()
