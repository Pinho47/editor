# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.21)

project(VideoEditor VERSION 0.1.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

 
if (MSVC)
    add_compile_options(
        /W4
        /permissive-
        /utf-8
        /EHsc
        /Zc:__cplusplus
        /MP
    )
    add_definitions(-D_CRT_SECURE_NO_WARNINGS -DNOMINMAX -DUNICODE -D_UNICODE)
endif()

 
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

 
if (NOT DEFINED FFMPEG_ROOT)
    if (DEFINED ENV{FFMPEG_ROOT} AND NOT "$ENV{FFMPEG_ROOT}" STREQUAL "")
        set(FFMPEG_ROOT "$ENV{FFMPEG_ROOT}")
    else()
        message(FATAL_ERROR "FFmpeg nao encontrado. Informe -DFFMPEG_ROOT=<caminho> ou defina a variavel de ambiente FFMPEG_ROOT.")
    endif()
endif()

set(FFMPEG_INCLUDE_DIRS "${FFMPEG_ROOT}/include")
set(FFMPEG_LIB_DIR "${FFMPEG_ROOT}/lib/msvc")

find_library(AVFORMAT_LIB NAMES avformat PATHS "${FFMPEG_LIB_DIR}" "${FFMPEG_ROOT}/lib" NO_DEFAULT_PATH)
find_library(AVCODEC_LIB NAMES avcodec PATHS "${FFMPEG_LIB_DIR}" "${FFMPEG_ROOT}/lib" NO_DEFAULT_PATH)
find_library(AVUTIL_LIB NAMES avutil PATHS "${FFMPEG_LIB_DIR}" "${FFMPEG_ROOT}/lib" NO_DEFAULT_PATH)
find_library(SWSCALE_LIB NAMES swscale PATHS "${FFMPEG_LIB_DIR}" "${FFMPEG_ROOT}/lib" NO_DEFAULT_PATH)
find_library(SWRESAMPLE_LIB NAMES swresample PATHS "${FFMPEG_LIB_DIR}" "${FFMPEG_ROOT}/lib" NO_DEFAULT_PATH)

foreach(_ffmpeg_var IN ITEMS AVFORMAT_LIB AVCODEC_LIB AVUTIL_LIB SWSCALE_LIB SWRESAMPLE_LIB)
    if (NOT ${_ffmpeg_var})
        message(FATAL_ERROR "Bibliotecas FFmpeg nao encontradas em FFMPEG_ROOT='${FFMPEG_ROOT}'. Informe -DFFMPEG_ROOT=<caminho>.")
    endif()
endforeach()

set(FFMPEG_LIBRARIES
    ${AVFORMAT_LIB}
    ${AVCODEC_LIB}
    ${AVUTIL_LIB}
    ${SWSCALE_LIB}
    ${SWRESAMPLE_LIB}
)

message(STATUS "FFmpeg Include Dirs: ${FFMPEG_INCLUDE_DIRS}")
message(STATUS "FFmpeg Libraries: ${FFMPEG_LIBRARIES}")

 
add_subdirectory(src/core)
add_subdirectory(src/update)
add_subdirectory(src/hardware)
add_subdirectory(src/media)
add_subdirectory(src/timeline)
add_subdirectory(src/export)
add_subdirectory(apps/editor)

 
include(CTest)
if (BUILD_TESTING)
    add_subdirectory(tests)
endif()
