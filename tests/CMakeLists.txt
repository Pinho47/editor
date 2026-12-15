# SPDX-FileCopyrightText: 2026 Pinho
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Qml QuickControls2 Test Concurrent)

set(CMAKE_AUTOMOC ON)
add_compile_definitions(EDITOR_TEST_BUILD=1)
add_executable(TestUpdateService unit/TestUpdateService.cpp)
target_link_libraries(TestUpdateService PRIVATE editor_update)
add_test(NAME TestUpdateService COMMAND TestUpdateService)
set_tests_properties(TestUpdateService PROPERTIES TIMEOUT 30)

add_executable(TestRational unit/TestRational.cpp)
target_link_libraries(TestRational PRIVATE editor_core)
add_test(NAME TestRational COMMAND TestRational)

add_executable(TestRationalTime unit/TestRationalTime.cpp)
target_link_libraries(TestRationalTime PRIVATE editor_core)
add_test(NAME TestRationalTime COMMAND TestRationalTime)

add_executable(TestPreviewFrameMailbox unit/TestPreviewFrameMailbox.cpp)
target_include_directories(TestPreviewFrameMailbox PRIVATE
    ${CMAKE_SOURCE_DIR}/apps/editor/src
)
target_link_libraries(TestPreviewFrameMailbox PRIVATE Qt6::Gui)
add_test(NAME TestPreviewFrameMailbox COMMAND TestPreviewFrameMailbox)

add_executable(TestGpuDiscovery unit/TestGpuDiscovery.cpp)
target_link_libraries(TestGpuDiscovery PRIVATE editor_hardware)
add_test(NAME TestGpuDiscovery COMMAND TestGpuDiscovery)

add_executable(TestMediaProbe unit/TestMediaProbe.cpp)
target_link_libraries(TestMediaProbe PRIVATE editor_media)
add_test(NAME TestMediaProbe COMMAND TestMediaProbe)

add_executable(TestMediaInputPolicy unit/TestMediaInputPolicy.cpp)
target_link_libraries(TestMediaInputPolicy PRIVATE editor_media editor_export)
add_test(NAME TestMediaInputPolicy COMMAND TestMediaInputPolicy)

add_executable(TestAudioMixer unit/TestAudioMixer.cpp)
target_link_libraries(TestAudioMixer PRIVATE editor_media)
add_test(NAME TestAudioMixer COMMAND TestAudioMixer)

add_executable(TestAudioWaveform unit/TestAudioWaveform.cpp)
target_link_libraries(TestAudioWaveform PRIVATE editor_media)
add_test(NAME TestAudioWaveform COMMAND TestAudioWaveform)

add_executable(TestAudioPlayer
    integration/TestAudioPlayer.cpp
    integration/AudioLoopbackProbe.cpp
)
target_link_libraries(TestAudioPlayer PRIVATE editor_media Qt6::Core)
add_test(NAME TestAudioPlayer COMMAND TestAudioPlayer)
if (WIN32)
    target_link_libraries(TestAudioPlayer PRIVATE ole32)
    set_tests_properties(TestAudioPlayer PROPERTIES SKIP_RETURN_CODE 77)
endif()

add_executable(TestProjectTimeline unit/TestProjectTimeline.cpp)
target_link_libraries(TestProjectTimeline PRIVATE editor_timeline)
add_test(NAME TestProjectTimeline COMMAND TestProjectTimeline)

add_executable(TestDecodeSession unit/TestDecodeSession.cpp)
target_link_libraries(TestDecodeSession PRIVATE editor_media editor_export)
add_test(NAME TestDecodeSession COMMAND TestDecodeSession)

add_executable(TestExportPipeline unit/TestExportPipeline.cpp)
target_link_libraries(TestExportPipeline PRIVATE editor_export editor_media)
add_test(NAME TestExportPipeline COMMAND TestExportPipeline)

add_executable(TestEncoderMatrix unit/TestEncoderMatrix.cpp)
target_link_libraries(TestEncoderMatrix PRIVATE editor_export editor_hardware editor_media)
add_test(NAME TestEncoderMatrix COMMAND TestEncoderMatrix)

add_executable(TestUndoStack unit/TestUndoStack.cpp)
target_link_libraries(TestUndoStack PRIVATE editor_core)
add_test(NAME TestUndoStack COMMAND TestUndoStack)

add_executable(TestProjectViewModel
    integration/TestProjectViewModel.cpp
    integration/AudioLoopbackProbe.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/ProjectViewModel.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.h
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/FrameDecodeWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/GpuExportRenderer.cpp
)
target_include_directories(TestProjectViewModel PRIVATE
    ${CMAKE_SOURCE_DIR}/apps/editor/src
)
target_link_libraries(TestProjectViewModel PRIVATE
    editor_core
    editor_hardware
    editor_media
    editor_timeline
    editor_export
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
)
add_test(NAME TestProjectViewModel COMMAND TestProjectViewModel)
if (WIN32)
    target_link_libraries(TestProjectViewModel PRIVATE ole32)
endif()

add_executable(TestImageImport
    integration/TestImageImport.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/ProjectViewModel.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.h
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/FrameDecodeWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/GpuExportRenderer.cpp
)
target_include_directories(TestImageImport PRIVATE
    ${CMAKE_SOURCE_DIR}/apps/editor/src
)
target_link_libraries(TestImageImport PRIVATE
    editor_core
    editor_hardware
    editor_media
    editor_timeline
    editor_export
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
)
add_test(NAME TestImageImport COMMAND TestImageImport)
set_tests_properties(TestImageImport PROPERTIES TIMEOUT 30
    ENVIRONMENT "QT_QPA_PLATFORM_PLUGIN_PATH=${Qt6_DIR}/../../../plugins/platforms")
if (WIN32)
    target_link_libraries(TestImageImport PRIVATE ole32)
endif()

add_executable(TestTimelineSync
    integration/TestTimelineSync.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/ProjectViewModel.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.h
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/FrameDecodeWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/GpuExportRenderer.cpp
)
target_include_directories(TestTimelineSync PRIVATE
    ${CMAKE_SOURCE_DIR}/apps/editor/src
)
target_link_libraries(TestTimelineSync PRIVATE
    editor_core
    editor_hardware
    editor_media
    editor_timeline
    editor_export
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
)
add_test(NAME TestTimelineSync COMMAND TestTimelineSync)

add_executable(TestTimelineAudioSources
    integration/TestTimelineAudioSources.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp
)
target_include_directories(TestTimelineAudioSources PRIVATE
    ${CMAKE_SOURCE_DIR}/apps/editor/src
)
target_link_libraries(TestTimelineAudioSources PRIVATE
    editor_core
    editor_media
    editor_timeline
    Qt6::Core
    Qt6::Gui
)
add_test(NAME TestTimelineAudioSources COMMAND TestTimelineAudioSources)

add_executable(TestVisualEffects
    integration/TestVisualEffects.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp
)
target_include_directories(TestVisualEffects PRIVATE ${CMAKE_SOURCE_DIR}/apps/editor/src)
target_link_libraries(TestVisualEffects PRIVATE editor_core editor_media editor_timeline Qt6::Core Qt6::Gui)
add_test(NAME TestVisualEffects COMMAND TestVisualEffects)

add_executable(TestTextPlacement integration/TestTextPlacement.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp)
target_include_directories(TestTextPlacement PRIVATE ${CMAKE_SOURCE_DIR}/apps/editor/src ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(TestTextPlacement PRIVATE editor_core editor_media editor_timeline editor_export editor_preview_runtime Qt6::Core Qt6::Gui)
add_test(NAME TestTextPlacement COMMAND TestTextPlacement)
set_tests_properties(TestTextPlacement PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 90)


add_executable(TestTimelinePanelUi
    integration/TestTimelinePanelUi.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/ProjectViewModel.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.h
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/FrameDecodeWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/GpuExportRenderer.cpp
)
target_include_directories(TestTimelinePanelUi PRIVATE
    ${CMAKE_SOURCE_DIR}/apps/editor/src
)
target_compile_definitions(TestTimelinePanelUi PRIVATE
    EDITOR_TIMELINE_PANEL_QML_PATH=\"${CMAKE_SOURCE_DIR}/ui/qml/panels/TimelinePanel.qml\"
)
target_link_libraries(TestTimelinePanelUi PRIVATE
    editor_core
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
    Qt6::Test
)
add_test(
    NAME TestTimelinePanelUi
    COMMAND TestTimelinePanelUi
)

add_executable(TestMainWindowUi
    integration/TestMainWindowUi.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/ProjectViewModel.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.h
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/FrameDecodeWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/GpuExportRenderer.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/DiagnosticViewModel.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/VideoPreviewItem.cpp
)
target_include_directories(TestMainWindowUi PRIVATE
    ${CMAKE_SOURCE_DIR}/apps/editor/src
)
target_compile_definitions(TestMainWindowUi PRIVATE
    EDITOR_MAIN_QML_PATH=\"${CMAKE_SOURCE_DIR}/ui/qml/Main.qml\"
)
target_link_libraries(TestMainWindowUi PRIVATE
    editor_core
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
    Qt6::Test
)
add_test(NAME TestMainWindowUi COMMAND TestMainWindowUi)
add_test(NAME TestPreviewTextInteraction COMMAND TestMainWindowUi --preview-text-only)
add_test(NAME TestMainWindowGpuPreview COMMAND TestMainWindowUi --gpu-preview-only)
set_tests_properties(TestMainWindowGpuPreview PROPERTIES RUN_SERIAL TRUE)
set_tests_properties(TestPreviewTextInteraction PROPERTIES RUN_SERIAL TRUE)

add_executable(TestPreviewBench
    integration/TestPreviewBench.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/ProjectViewModel.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.h
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/FrameDecodeWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/GpuExportRenderer.cpp
)
target_include_directories(TestPreviewBench PRIVATE
    ${CMAKE_SOURCE_DIR}/apps/editor/src
)
target_link_libraries(TestPreviewBench PRIVATE
    editor_core
    editor_hardware
    editor_media
    editor_timeline
    editor_export
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
)
add_test(NAME TestPreviewBench COMMAND TestPreviewBench)

add_executable(PreviewPresentationBench
    integration/PreviewPresentationBench.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/VideoPreviewItem.cpp
)
target_include_directories(PreviewPresentationBench PRIVATE
    ${CMAKE_SOURCE_DIR}/apps/editor/src
)
target_link_libraries(PreviewPresentationBench PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
)

add_executable(PreviewPlaybackPresentationBench
    integration/PreviewPlaybackPresentationBench.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/ProjectViewModel.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.h
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/FrameDecodeWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/GpuExportRenderer.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/VideoPreviewItem.cpp
)
target_include_directories(PreviewPlaybackPresentationBench PRIVATE
    ${CMAKE_SOURCE_DIR}/apps/editor/src
    ${CMAKE_SOURCE_DIR}/tests
)
target_link_libraries(PreviewPlaybackPresentationBench PRIVATE
    editor_core
    editor_hardware
    editor_media
    editor_timeline
    editor_export
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
)

add_executable(PreviewMainWindowPresentationBench
    integration/PreviewMainWindowPresentationBench.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/ProjectViewModel.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.h
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/FrameDecodeWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/GpuExportRenderer.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/DiagnosticViewModel.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/VideoPreviewItem.cpp
)
target_include_directories(PreviewMainWindowPresentationBench PRIVATE
    ${CMAKE_SOURCE_DIR}/apps/editor/src
    ${CMAKE_SOURCE_DIR}/tests
)
target_compile_definitions(PreviewMainWindowPresentationBench PRIVATE
    EDITOR_MAIN_QML_PATH=\"${CMAKE_SOURCE_DIR}/ui/qml/Main.qml\"
)
target_link_libraries(PreviewMainWindowPresentationBench PRIVATE
    editor_core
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

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(
        NAME TestProjectViewModelApiCoverage
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_viewmodel_api_coverage.py
    )
endif()

add_test(NAME TestEditorSmoke COMMAND $<TARGET_FILE:editor> --smoke)
set_tests_properties(TestEditorSmoke PROPERTIES
    TIMEOUT 20
    PASS_REGULAR_EXPRESSION "QML carregado com sucesso"
    FAIL_REGULAR_EXPRESSION "ReferenceError|TypeError|failed to load"
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:editor>"
)

file(GLOB_RECURSE EDITOR_TEST_CPP_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
)
if (MSVC)
    set(EDITOR_TEST_ASSERT_OPTION "/UNDEBUG")
else()
    set(EDITOR_TEST_ASSERT_OPTION "-UNDEBUG")
endif()
foreach(test_source IN LISTS EDITOR_TEST_CPP_SOURCES)
    set_property(SOURCE "${test_source}" APPEND PROPERTY COMPILE_OPTIONS
        "${EDITOR_TEST_ASSERT_OPTION}"
    )
endforeach()

get_target_property(DESIGN_TEST_SOURCES TestMainWindowUi SOURCES)
list(REMOVE_ITEM DESIGN_TEST_SOURCES integration/TestMainWindowUi.cpp)
add_executable(TestWorkspaceDesign integration/TestWorkspaceDesign.cpp ${DESIGN_TEST_SOURCES})
target_include_directories(TestWorkspaceDesign PRIVATE ${CMAKE_SOURCE_DIR}/apps/editor/src ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(TestWorkspaceDesign PRIVATE EDITOR_MAIN_QML_PATH=\"${CMAKE_SOURCE_DIR}/ui/qml/Main.qml\")
get_target_property(DESIGN_TEST_LIBRARIES TestMainWindowUi LINK_LIBRARIES)
add_executable(TestUpdateUi integration/TestUpdateUi.cpp ${DESIGN_TEST_SOURCES})
target_include_directories(TestUpdateUi PRIVATE ${CMAKE_SOURCE_DIR}/apps/editor/src ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(TestUpdateUi PRIVATE EDITOR_MAIN_QML_PATH=\"${CMAKE_SOURCE_DIR}/ui/qml/Main.qml\")
target_link_libraries(TestUpdateUi PRIVATE ${DESIGN_TEST_LIBRARIES})
add_test(NAME TestUpdateUi COMMAND TestUpdateUi)
set_tests_properties(TestUpdateUi PROPERTIES RUN_SERIAL TRUE TIMEOUT 30
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
target_link_libraries(TestWorkspaceDesign PRIVATE ${DESIGN_TEST_LIBRARIES})
add_executable(TestPointerInteraction integration/TestPointerInteraction.cpp ${DESIGN_TEST_SOURCES})
target_include_directories(TestPointerInteraction PRIVATE ${CMAKE_SOURCE_DIR}/apps/editor/src ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(TestPointerInteraction PRIVATE EDITOR_MAIN_QML_PATH=\"${CMAKE_SOURCE_DIR}/ui/qml/Main.qml\")
target_link_libraries(TestPointerInteraction PRIVATE ${DESIGN_TEST_LIBRARIES})
if(TARGET Qt6::GuiPrivate)
    target_link_libraries(TestPointerInteraction PRIVATE Qt6::GuiPrivate)
    target_compile_definitions(TestPointerInteraction PRIVATE EDITOR_TEST_QPA_ACTIVATION=1)
endif()
add_test(NAME TestPointerInteraction COMMAND TestPointerInteraction)
set_tests_properties(TestPointerInteraction PROPERTIES RUN_SERIAL TRUE TIMEOUT 150
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
foreach(DESIGN_SCALE IN ITEMS 1 1.25 1.5 2)
    string(REPLACE "." "_" DESIGN_SCALE_NAME "${DESIGN_SCALE}")
    add_test(NAME TestWorkspaceDesign_${DESIGN_SCALE_NAME} COMMAND TestWorkspaceDesign ${CMAKE_BINARY_DIR}/_audit/design-redesign/scale-${DESIGN_SCALE_NAME})
    set_tests_properties(TestWorkspaceDesign_${DESIGN_SCALE_NAME} PROPERTIES
        RUN_SERIAL TRUE TIMEOUT 180
        ENVIRONMENT "QT_SCALE_FACTOR=${DESIGN_SCALE};QT_QPA_PLATFORM=windows;QT_QUICK_BACKEND=software;QT_QPA_PLATFORM_PLUGIN_PATH=${Qt6_DIR}/../../../plugins/platforms"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
    )
endforeach()
set_tests_properties(TestMainWindowUi TestTimelinePanelUi PROPERTIES RUN_SERIAL TRUE
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

add_executable(TestGpuExport integration/TestGpuExport.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/GpuExportRenderer.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp)
target_include_directories(TestGpuExport PRIVATE ${CMAKE_SOURCE_DIR}/apps/editor/src ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(TestGpuExport PRIVATE editor_core editor_media editor_timeline editor_export Qt6::Core Qt6::Gui)
add_test(NAME TestGpuExport COMMAND TestGpuExport)
set_tests_properties(TestGpuExport PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE TIMEOUT 90)

get_target_property(EXPORT_COMPARISON_SOURCES TestProjectViewModel SOURCES)
list(REMOVE_ITEM EXPORT_COMPARISON_SOURCES integration/TestProjectViewModel.cpp)
get_target_property(EXPORT_COMPARISON_LIBRARIES TestProjectViewModel LINK_LIBRARIES)
add_executable(ExportComparisonBench integration/ExportComparisonBench.cpp ${EXPORT_COMPARISON_SOURCES})
target_include_directories(ExportComparisonBench PRIVATE ${CMAKE_SOURCE_DIR}/apps/editor/src)
target_link_libraries(ExportComparisonBench PRIVATE ${EXPORT_COMPARISON_LIBRARIES})

get_target_property(OPTIMIZATION_SOURCES TestMainWindowUi SOURCES)
list(REMOVE_ITEM OPTIMIZATION_SOURCES integration/TestMainWindowUi.cpp)
get_target_property(OPTIMIZATION_LIBRARIES TestMainWindowUi LINK_LIBRARIES)
foreach(OPTIMIZATION_TARGET TestGeneralOptimization TestGpuPreview TestPreparedPreview EditorResponsivenessBench)
    add_executable(${OPTIMIZATION_TARGET} integration/${OPTIMIZATION_TARGET}.cpp ${OPTIMIZATION_SOURCES})
    target_include_directories(${OPTIMIZATION_TARGET} PRIVATE ${CMAKE_SOURCE_DIR}/apps/editor/src ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${OPTIMIZATION_TARGET} PRIVATE ${OPTIMIZATION_LIBRARIES})
endforeach()
target_compile_definitions(EditorResponsivenessBench PRIVATE EDITOR_BENCH_GPU=1)
add_test(NAME TestGeneralOptimization COMMAND TestGeneralOptimization)
add_test(NAME TestGpuPreview COMMAND TestGpuPreview)
add_test(NAME TestPreparedPreview COMMAND TestPreparedPreview)
set_tests_properties(TestPreparedPreview PROPERTIES RUN_SERIAL TRUE TIMEOUT 120)
set_tests_properties(TestGeneralOptimization TestGpuPreview PROPERTIES RUN_SERIAL TRUE TIMEOUT 120)
set_tests_properties(TestGpuPreview PROPERTIES SKIP_RETURN_CODE 77)

add_library(editor_test_app_model STATIC
    ${CMAKE_SOURCE_DIR}/apps/editor/src/ProjectViewModel.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/AudioWaveformWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/FrameDecodeWorker.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/TimelineCompositor.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/GpuExportRenderer.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/DiagnosticViewModel.cpp
    ${CMAKE_SOURCE_DIR}/apps/editor/src/VideoPreviewItem.cpp)
target_include_directories(editor_test_app_model PUBLIC ${CMAKE_SOURCE_DIR}/apps/editor/src)
target_link_libraries(editor_test_app_model PUBLIC ${OPTIMIZATION_LIBRARIES} editor_preview_runtime)
target_compile_definitions(editor_test_app_model PRIVATE EDITOR_TEST_BUILD=1)

add_executable(TestExportReadiness integration/TestExportReadiness.cpp)
target_link_libraries(TestExportReadiness PRIVATE editor_test_app_model)
add_test(NAME TestExportReadiness COMMAND TestExportReadiness)
set_tests_properties(TestExportReadiness PROPERTIES RUN_SERIAL TRUE TIMEOUT 180)

get_property(PREVIEW_TEST_TARGETS DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(PREVIEW_TEST_TARGET IN LISTS PREVIEW_TEST_TARGETS)
    if(PREVIEW_TEST_TARGET STREQUAL "editor_test_app_model")
        continue()
    endif()
    get_target_property(PREVIEW_TEST_SOURCES ${PREVIEW_TEST_TARGET} SOURCES)
    if("${PREVIEW_TEST_SOURCES}" MATCHES "ProjectViewModel.cpp|VideoPreviewItem.cpp|AudioWaveformWorker.cpp|GpuExportRenderer.cpp")
        set(PREVIEW_FILTERED_SOURCES ${PREVIEW_TEST_SOURCES})
        list(FILTER PREVIEW_FILTERED_SOURCES EXCLUDE REGEX "/apps/editor/src/(ProjectViewModel|AudioWaveformWorker|FrameDecodeWorker|TimelineCompositor|GpuExportRenderer|DiagnosticViewModel|VideoPreviewItem)\\.(cpp|h)$")
        set_property(TARGET ${PREVIEW_TEST_TARGET} PROPERTY SOURCES ${PREVIEW_FILTERED_SOURCES})
        target_link_libraries(${PREVIEW_TEST_TARGET} PRIVATE editor_test_app_model)
    endif()
endforeach()
