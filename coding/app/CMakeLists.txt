find_package(Qt5Widgets CONFIG REQUIRED)
# overlay 固定 Qt5 版 ADS，避免在同一宿主混入 Qt6。
find_package(qtadvanceddocking-qt5 CONFIG REQUIRED)
set(VCPKG_APPLOCAL_DEPS OFF)
add_library(cad_workspace STATIC
    # assistant
    assistant/workflow.cpp
    assistant/workflow.h
    assistant/assistant_panel.cpp
    assistant/assistant_settings.cpp
    assistant/gateway_key.cpp
    assistant/gateway_key.h
    assistant/panel_widgets.h
    assistant/assistant_panel.h
    # workspace
    workspace/profile.h
    workspace/command_line.cpp
    workspace/inspector.cpp
    workspace/recovery.cpp
    workspace/recovery.h
    workspace/workspace.cpp
    workspace/workspace.h
    workspace/workspace_actions.cpp
    workspace/workspace_docks.cpp
    workspace/workspace_files.cpp
    workspace/workspace_panels.cpp
    # drawing
    drawing/canvas.h
    drawing/canvas.cpp
    drawing/canvas_commands.cpp
    drawing/canvas_drafting.cpp
    drawing/canvas_navigation.cpp
    drawing/canvas_paint.cpp
    drawing/canvas_pointer.cpp
    drawing/drafting_dialogs.cpp
    drawing/move_gesture.h
    drawing/move_gesture.cpp
    drawing/solid_editor.cpp
    drawing/snap_index.cpp
    drawing/snap_index.h
    # recording
    recording/drawing_template.cpp
    recording/drawing_template.h
    recording/recording_window.cpp
    recording/recording_window.h
    # scripting
    scripting/plugin_command.cpp
    scripting/plugin_manager.cpp
    scripting/python_console.cpp
    scripting/python_console.h
    scripting/script_controller.cpp
    scripting/script_controller.h
    # ui
    ui/view_bar.h
    ui/view_bar.cpp
    ui/view_cube.h
    ui/view_cube.cpp
    ui/spatial_overlay.cpp
    ui/spatial_overlay.h
    ui/drafting_guides.cpp
    ui/drafting_guides.h
    ui/icons.cpp
    ui/icons.h
    ui/python_editor.cpp
    ui/python_editor.h
    ui/theme.cpp
    ui/theme.h
)
get_target_property(workspace_sources cad_workspace SOURCES)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${workspace_sources})
target_link_libraries(cad_workspace
    PUBLIC Agent-CAD::Commands Qt5::Widgets
    PRIVATE Agent-CAD::Assistant ads::qtadvanceddocking-qt5 absl::flat_hash_map absl::strings Advapi32)
target_include_directories(cad_workspace PUBLIC .)
add_custom_target(cad_knowledge ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:cad_python>/knowledge"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${AGENTCAD_ROOT}/knowledge/hole_rules.json"
        "$<TARGET_FILE_DIR:cad_python>/knowledge/hole_rules.json" VERBATIM)
set_target_properties(cad_knowledge PROPERTIES FOLDER "Agent-CAD/Assistant")
add_dependencies(cad_workspace cad_python cad_knowledge)
target_compile_definitions(cad_workspace PUBLIC CAD_PRODUCT_NAME="${PROJECT_NAME}")
# Windows 资源与桌面标题使用同一产品名称和版本，确保资源管理器也显示当前名称。
configure_file(product.rc.in "${CMAKE_CURRENT_BINARY_DIR}/product.rc" @ONLY)
add_executable(Agent-CAD WIN32 main.cpp "${CMAKE_CURRENT_BINARY_DIR}/product.rc")
target_link_libraries(Agent-CAD PRIVATE cad_workspace Qt5::WinMain)
# Qt 和 OCCT 的主 DLL 共用 triplet 的 bin，配套第三方 DLL 仅在其后查找。
set(runtime_dirs "${OCCT_PREBUILT_RUNTIME_DIR}" "${python_home}")
set(plugins "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<$<CONFIG:Debug>:debug/>plugins")
set_target_properties(cad_workspace Agent-CAD PROPERTIES FOLDER "Agent-CAD/Desktop")
set_target_properties(Agent-CAD PROPERTIES
    VS_DEBUGGER_ENVIRONMENT "PATH=$<TARGET_FILE_DIR:Qt5::Core>;${runtime_dirs};%PATH%\nQT_PLUGIN_PATH=${plugins}")
if(BUILD_TESTING)
    # 独立绘制导航立方体，测试六个方向的点击区域，无需创建建模文档。
    add_executable(view_cube_tests tests/view_cube_test.cpp ui/view_cube.cpp)
    target_include_directories(view_cube_tests PRIVATE .)
    target_link_libraries(view_cube_tests PRIVATE Agent-CAD::Core Qt5::Gui GTest::gtest)
    set_target_properties(view_cube_tests PROPERTIES FOLDER "Agent-CAD/Tests")
    add_test(NAME Spatial.ViewCube COMMAND view_cube_tests)
    set_tests_properties(Spatial.ViewCube PROPERTIES LABELS "ui"
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_PLUGIN_PATH=${plugins}"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>")
    find_package(Qt5Network CONFIG REQUIRED)
    find_package(Qt5Test CONFIG REQUIRED)
    add_executable(workspace_tests tests/spatial_interaction_test.cpp tests/workspace_test.cpp tests/python_cases.cpp tests/examples_test.cpp tests/assistant_test.cpp tests/recording_test.cpp)
    add_dependencies(workspace_tests Agent-CAD)
    target_compile_definitions(workspace_tests PRIVATE AGENTCAD_TEST_SCRIPT_ROOT=L"${AGENTCAD_ROOT}/python")
    target_link_libraries(workspace_tests PRIVATE cad_workspace Agent-CAD::Assistant ads::qtadvanceddocking-qt5 Qt5::Network Qt5::Test GTest::gtest)
    set_target_properties(workspace_tests PROPERTIES FOLDER "Agent-CAD/Tests")
    add_test(NAME Desktop.Workspace COMMAND workspace_tests)
    # 单独进程在创建 QApplication 前设置缩放，不与常规截图和 工程样例共用目录。
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/dpi150")
    add_test(NAME Desktop.HighDpi COMMAND workspace_tests
        --gtest_filter=Workspace.KeepsToolbarInSyncWithCommandsAndDocumentSwitches:Workspace.ExercisesCommandInputSelectionCopyAndDocumentSwitch:Workspace.Drafting*:PythonHost.*:PythonExamples.*:CadAssistant.*:DrawingRecorder.*
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/dpi150")
    add_test(NAME Desktop.Startup COMMAND Agent-CAD --check-startup)
    list(REVERSE runtime_dirs)
    list(TRANSFORM runtime_dirs PREPEND "PATH=path_list_prepend:")
    set_tests_properties(Desktop.Workspace Desktop.Startup Desktop.HighDpi PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_PLUGIN_PATH=${plugins}"
        ENVIRONMENT_MODIFICATION "${runtime_dirs};PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>"
        TIMEOUT 90 LABELS "occt;desktop")
    if(CMAKE_CONFIGURATION_TYPES STREQUAL "Debug")
        set_tests_properties(Desktop.Workspace Desktop.HighDpi PROPERTIES TIMEOUT 240)
    endif()
    set_property(TEST Desktop.HighDpi APPEND PROPERTY ENVIRONMENT "QT_SCALE_FACTOR=1.5")
endif()
