cmake_minimum_required(VERSION 3.21)
project(motiondetecter VERSION 0.6.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Network Sql)
qt_standard_project_setup()
# Layouts are built in C++ to share the same widgets and support deterministic UI tests.
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC ON)
if(APPLE)
    # Make the local core-only SDK discoverable without changing global packages.
    list(APPEND CMAKE_PREFIX_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../output/deps/opencv")
endif()
set(POSELAB_CAMERA_NATIVE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../modules/camera/native" CACHE PATH "4.2 camera native sources")
add_subdirectory("${POSELAB_CAMERA_NATIVE_DIR}" camera_native)
# Keep the analysis module's motion:: types and the UI's core:: types in isolated
# include contexts. Never link the old M0 adapter with these newer motion:: types.
add_library(motion_offline STATIC modules/ui/adapters/OfflineAnalysisAdapter.cpp)
target_include_directories(motion_offline PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(motion_offline PUBLIC Qt6::Core Qt6::Gui)
add_library(motion_data STATIC
    ../modules/analysis/ConfigStore.cpp ../modules/analysis/SessionStore.cpp
    ../modules/analysis/SessionAnalysis.cpp ../modules/analysis/SessionExport.cpp ../modules/analysis/ActionScoring.cpp)
# Compile the upstream types privately; never inject its core/types.h into UI consumers.
target_include_directories(motion_data PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(motion_data PUBLIC Qt6::Core Qt6::Sql)
add_library(motion_ui STATIC
    core/types.cpp core/types.h
    core/Mat.h core/SyntheticBody.cpp core/SyntheticBody.h
    modules/pose/IPoseBackend.h
    modules/pose/PoseResources.cpp modules/pose/PoseResources.h
    modules/pose/PoseWorker.cpp modules/pose/PoseWorker.h
    modules/pose/SyntheticBackend.cpp modules/pose/SyntheticBackend.h
    modules/pose/OnnxBackend.cpp modules/pose/OnnxBackend.h
    modules/pose/JointAngleCalculator.cpp modules/pose/JointAngleCalculator.h
    modules/pose/SkeletonPainter.cpp modules/pose/SkeletonPainter.h
    modules/ai/AiSuggestionService.cpp modules/ai/AiSuggestionService.h
    app/AppState.h
    modules/ui/theme/Theme.cpp modules/ui/theme/Theme.h
    modules/ui/widgets/Controls.cpp modules/ui/widgets/Controls.h
    modules/ui/widgets/VideoView.cpp modules/ui/widgets/VideoView.h
    modules/ui/widgets/ChartView.cpp modules/ui/widgets/ChartView.h
    modules/ui/adapters/PoseSampleReader.cpp modules/ui/adapters/PoseSampleReader.h
    modules/ui/adapters/CameraStream.cpp modules/ui/adapters/CameraStream.h
    modules/ui/adapters/RecordingPlayer.cpp modules/ui/adapters/RecordingPlayer.h
    modules/ui/adapters/SessionDataService.cpp modules/ui/adapters/SessionDataService.h
    modules/ui/controllers/RealtimeController.cpp modules/ui/controllers/RealtimeController.h
    modules/ui/controllers/PosePipeline.cpp modules/ui/controllers/PosePipeline.h
    modules/ui/adapters/PoseReplay.cpp modules/ui/adapters/PoseReplay.h
    modules/ui/controllers/Controllers.cpp modules/ui/controllers/Controllers.h
    modules/ui/shell/Sidebar.cpp modules/ui/shell/Sidebar.h
    modules/ui/pages/RealtimePage.cpp modules/ui/pages/RealtimePage.h
    modules/ui/pages/DevicePage.cpp modules/ui/pages/DevicePage.h
    modules/ui/pages/DetectionConfigPage.cpp modules/ui/pages/DetectionConfigPage.h
    modules/ui/pages/PlaybackPage.cpp modules/ui/pages/PlaybackPage.h
    modules/ui/pages/AnalysisPage.cpp modules/ui/pages/AnalysisPage.h
    modules/ui/pages/SettingsPage.cpp modules/ui/pages/SettingsPage.h
    mainwindow.cpp mainwindow.h
    modules/ui/resources/ui.qrc)
target_include_directories(motion_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(motion_ui PUBLIC motion_offline motion_data PoseLabCamera Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network)
qt_add_executable(motiondetecter MACOSX_BUNDLE WIN32 main.cpp)
target_link_libraries(motiondetecter PRIVATE motion_ui)
qt_add_executable(pose_probe tools/pose_probe.cpp)
target_link_libraries(pose_probe PRIVATE motion_ui)
set_target_properties(motiondetecter PROPERTIES MACOSX_BUNDLE_BUNDLE_NAME motionDetecter
    MACOSX_BUNDLE_GUI_IDENTIFIER cn.motiondetecter.poselab.ui
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION})
if(APPLE)
    set_target_properties(motiondetecter PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/app/Info.plist.in")
endif()
include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(ui_tests tests/ui_tests.cpp)
    target_link_libraries(ui_tests PRIVATE motion_ui Qt6::Test)
    add_test(NAME ui_contracts COMMAND ui_tests)
    set_tests_properties(ui_contracts PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;MOTIONDETECTER_TEST_MODE=1")
    qt_add_executable(session_ui_tests tests/session_ui_tests.cpp)
    target_link_libraries(session_ui_tests PRIVATE motion_ui Qt6::Test)
    target_compile_definitions(session_ui_tests PRIVATE MOTION_REPO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/..")
    add_test(NAME archived_sessions COMMAND session_ui_tests)
    set_tests_properties(archived_sessions PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;MOTIONDETECTER_TEST_MODE=1")
endif()
install(TARGETS motiondetecter BUNDLE DESTINATION . RUNTIME DESTINATION bin)
