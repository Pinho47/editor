# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Qml QuickControls2 Concurrent)
add_library(editor_preview_runtime STATIC src/DerivedMediaCache.cpp src/ProxyGenerator.cpp src/BackgroundMedia.cpp src/ProjectViewModelBackground.cpp src/PreviewScene.cpp src/GpuPreviewRenderer.cpp)
target_sources(editor_preview_runtime PRIVATE src/NativePreviewDecoder.cpp)
target_sources(editor_preview_runtime PRIVATE src/PreparedPreview.cpp src/ProjectViewModelPrepared.cpp)
target_include_directories(editor_preview_runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(editor_preview_runtime PUBLIC editor_media editor_timeline editor_export Qt6::Core Qt6::Gui Qt6::Quick Qt6::Concurrent)
if(WIN32)
    target_link_libraries(editor_preview_runtime PUBLIC d3d11 dxgi d3dcompiler)
endif()
qt_policy(SET QTP0004 NEW)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

qt_add_executable(editor
    src/main.cpp
    src/DiagnosticViewModel.h
    src/DiagnosticViewModel.cpp
    src/ProjectViewModel.h
    src/ProjectViewModel.cpp
    src/TimelineCompositor.h
    src/TimelineCompositor.cpp
    src/GpuExportRenderer.cpp
    src/VideoFrameProvider.h
    src/PreviewFrameMailbox.h
    src/VideoPreviewItem.h
    src/VideoPreviewItem.cpp
    src/FrameDecodeWorker.h
    src/FrameDecodeWorker.cpp
    src/AudioWaveformWorker.h
    src/AudioWaveformWorker.cpp
)

if(WIN32)
    set(EDITOR_ICON_PATH "${CMAKE_SOURCE_DIR}/packaging/assets/editor.ico")
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/src/editor.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/editor.rc"
        @ONLY
    )
    target_sources(editor PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/editor.rc")
endif()

set_target_properties(editor PROPERTIES WIN32_EXECUTABLE TRUE)

set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/Main.qml
    PROPERTIES QT_RESOURCE_ALIAS "Main.qml"
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/Theme.qml
    PROPERTIES QT_RESOURCE_ALIAS "Theme.qml"
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/Theme.qml
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/panels/DiagnosticPanel.qml
    PROPERTIES QT_RESOURCE_ALIAS "panels/DiagnosticPanel.qml"
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/panels/MediaBinPanel.qml
    PROPERTIES QT_RESOURCE_ALIAS "panels/MediaBinPanel.qml"
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/panels/PlayerPanel.qml
    PROPERTIES QT_RESOURCE_ALIAS "panels/PlayerPanel.qml"
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/panels/InspectorPanel.qml
    PROPERTIES QT_RESOURCE_ALIAS "panels/InspectorPanel.qml"
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/panels/TimelinePanel.qml
    PROPERTIES QT_RESOURCE_ALIAS "panels/TimelinePanel.qml"
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/panels/TimelineToolbar.qml
    PROPERTIES QT_RESOURCE_ALIAS "panels/TimelineToolbar.qml"
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/dialogs/ExportDialog.qml
    PROPERTIES QT_RESOURCE_ALIAS "dialogs/ExportDialog.qml"
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/dialogs/ProjectPropertiesDialog.qml
    PROPERTIES QT_RESOURCE_ALIAS "dialogs/ProjectPropertiesDialog.qml"
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/dialogs/UpdateDialog.qml
    PROPERTIES QT_RESOURCE_ALIAS "dialogs/UpdateDialog.qml"
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/controls/ThemeComboBox.qml
    PROPERTIES QT_RESOURCE_ALIAS "controls/ThemeComboBox.qml"
)
set_source_files_properties(
    ${CMAKE_SOURCE_DIR}/ui/qml/controls/ThemeNumberField.qml
    PROPERTIES QT_RESOURCE_ALIAS "controls/ThemeNumberField.qml"
)

set_source_files_properties(${CMAKE_SOURCE_DIR}/ui/qml/controls/DesignIcon.qml PROPERTIES QT_RESOURCE_ALIAS "controls/DesignIcon.qml")

set_source_files_properties(${CMAKE_SOURCE_DIR}/ui/qml/controls/DesignButton.qml PROPERTIES QT_RESOURCE_ALIAS "controls/DesignButton.qml")

set_source_files_properties(${CMAKE_SOURCE_DIR}/ui/qml/controls/DesignSlider.qml PROPERTIES QT_RESOURCE_ALIAS "controls/DesignSlider.qml")

set_source_files_properties(${CMAKE_SOURCE_DIR}/ui/qml/controls/DesignSection.qml PROPERTIES QT_RESOURCE_ALIAS "controls/DesignSection.qml")

set_source_files_properties(${CMAKE_SOURCE_DIR}/ui/qml/fonts/Inter.ttf PROPERTIES QT_RESOURCE_ALIAS "fonts/Inter.ttf")

set_source_files_properties(${CMAKE_SOURCE_DIR}/ui/qml/fonts/OFL.txt PROPERTIES QT_RESOURCE_ALIAS "fonts/OFL.txt")

set_source_files_properties(${CMAKE_SOURCE_DIR}/ui/qml/controls/DesignTrackMenuItem.qml PROPERTIES QT_RESOURCE_ALIAS "controls/DesignTrackMenuItem.qml")

qt_add_qml_module(editor
    URI Editor
    VERSION 1.0
    RESOURCE_PREFIX "/"
    RESOURCES
        ${CMAKE_SOURCE_DIR}/ui/qml/fonts/Inter.ttf
        ${CMAKE_SOURCE_DIR}/ui/qml/fonts/OFL.txt
    QML_FILES
        ${CMAKE_SOURCE_DIR}/ui/qml/controls/DesignTrackMenuItem.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/controls/DesignSection.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/controls/DesignSlider.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/controls/DesignButton.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/controls/DesignIcon.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/Main.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/Theme.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/panels/DiagnosticPanel.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/panels/MediaBinPanel.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/panels/PlayerPanel.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/panels/InspectorPanel.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/panels/TimelinePanel.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/panels/TimelineToolbar.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/dialogs/ExportDialog.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/dialogs/ProjectPropertiesDialog.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/dialogs/UpdateDialog.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/controls/ThemeComboBox.qml
        ${CMAKE_SOURCE_DIR}/ui/qml/controls/ThemeNumberField.qml
)

target_include_directories(editor PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(editor PRIVATE
    editor_preview_runtime
    editor_core
    editor_update
    editor_hardware
    editor_media
    editor_timeline
    editor_export
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::QuickControls2
    Qt6::Concurrent
)
add_dependencies(editor editor-update-helper)

set_target_properties(editor PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)
