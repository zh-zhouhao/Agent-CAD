# overlay 固定 Qt 5 版 ADS，避免在同一宿主混入 Qt 6。
find_package(Qt5Widgets CONFIG REQUIRED)
find_package(qtadvanceddocking-qt5 CONFIG REQUIRED)

# 调试和测试都从当前 triplet 加载 DLL，避免输出目录残留旧版本。
set(VCPKG_APPLOCAL_DEPS OFF)
set(plugins "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<$<CONFIG:Debug>:debug/>plugins")

# 桌面程序与集成测试共用工作区，入口和 Windows 资源留给可执行目标。
add_library(cad_workspace STATIC
    # 助手面板、网关设置与任务流程
    assistant/workflow.cpp
    assistant/workflow.h
    assistant/assistant_panel.cpp
    assistant/assistant_panel.h
    assistant/assistant_settings.cpp
    assistant/gateway_key.cpp
    assistant/gateway_key.h
    assistant/panel_widgets.h

    # 主窗口、文档与停靠面板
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

    # 画布、视图导航与实体编辑
    drawing/canvas.cpp
    drawing/canvas.h
    drawing/canvas_commands.cpp
    drawing/canvas_drafting.cpp
    drawing/canvas_navigation.cpp
    drawing/canvas_paint.cpp
    drawing/canvas_pointer.cpp
    drawing/drafting_dialogs.cpp
    drawing/move_gesture.cpp
    drawing/move_gesture.h
    drawing/solid_editor.cpp
    drawing/snap_index.cpp
    drawing/snap_index.h

    # 绘图录制与参数化模板
    recording/drawing_template.cpp
    recording/drawing_template.h
    recording/recording_window.cpp
    recording/recording_window.h

    # Python 控制台、脚本与插件
    scripting/plugin_command.cpp
    scripting/plugin_manager.cpp
    scripting/python_console.cpp
    scripting/python_console.h
    scripting/script_controller.cpp
    scripting/script_controller.h

    # 视图控件、编辑器与主题
    ui/view_bar.cpp
    ui/view_bar.h
    ui/view_cube.cpp
    ui/view_cube.h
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

target_include_directories(cad_workspace PUBLIC .)
target_compile_definitions(cad_workspace PUBLIC CAD_PRODUCT_NAME="${PROJECT_NAME}")
target_link_libraries(cad_workspace
    PUBLIC
        Agent-CAD::Commands
        Qt5::Widgets
    PRIVATE
        Agent-CAD::Assistant
        ads::qtadvanceddocking-qt5
        absl::flat_hash_map
        absl::strings
        Advapi32
)

# 规则文件独立于 C++ 编译，单独修改知识库后再次构建也会同步。
add_custom_target(cad_knowledge ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory
        "$<TARGET_FILE_DIR:cad_python>/knowledge"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${AGENTCAD_ROOT}/knowledge/hole_rules.json"
        "$<TARGET_FILE_DIR:cad_python>/knowledge/hole_rules.json"
    VERBATIM
)
set_target_properties(cad_knowledge PROPERTIES FOLDER "Agent-CAD/Assistant")
add_dependencies(cad_workspace cad_python cad_knowledge)

# Windows 资源和桌面标题使用同一产品名称与版本。
configure_file(product.rc.in "${CMAKE_CURRENT_BINARY_DIR}/product.rc" @ONLY)

add_executable(Agent-CAD WIN32
    main.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/product.rc"
)
target_link_libraries(Agent-CAD
    PRIVATE
        cad_workspace
        Qt5::WinMain
)
set_target_properties(cad_workspace Agent-CAD PROPERTIES FOLDER "Agent-CAD/Desktop")

# Qt 与 OCCT 共用 bin 或 debug/bin，插件目录也要匹配当前配置。
string(CONCAT debugger_environment
    "PATH=$<TARGET_FILE_DIR:Qt5::Core>;${python_home};%PATH%\n"
    "QT_PLUGIN_PATH=${plugins}"
)
set_target_properties(Agent-CAD PROPERTIES
    VS_DEBUGGER_ENVIRONMENT "${debugger_environment}"
)

if(BUILD_TESTING)
    find_package(Qt5Network CONFIG REQUIRED)
    find_package(Qt5Test CONFIG REQUIRED)

    set(qt_test_environment
        "QT_QPA_PLATFORM=windows"
        "QT_PLUGIN_PATH=${plugins}"
    )

    # 导航立方体的绘制与拾取可单独测试，无需创建建模文档。
    add_executable(view_cube_tests
        tests/view_cube_test.cpp
        ui/view_cube.cpp
    )

    target_include_directories(view_cube_tests PRIVATE .)
    target_link_libraries(view_cube_tests
        PRIVATE
            Agent-CAD::Core
            Qt5::Gui
            GTest::gtest
    )
    set_target_properties(view_cube_tests PROPERTIES FOLDER "Agent-CAD/Tests")

    add_test(NAME Spatial.ViewCube COMMAND view_cube_tests)
    set_tests_properties(Spatial.ViewCube PROPERTIES
        LABELS "ui"
        ENVIRONMENT "${qt_test_environment}"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>"
    )

    # 集成测试需要完整宿主及其随附的脚本、规则文件。
    add_executable(workspace_tests
        tests/spatial_interaction_test.cpp
        tests/workspace_test.cpp
        tests/python_cases.cpp
        tests/examples_test.cpp
        tests/assistant_test.cpp
        tests/recording_test.cpp
    )
    add_dependencies(workspace_tests Agent-CAD)

    target_compile_definitions(workspace_tests PRIVATE
        AGENTCAD_TEST_SCRIPT_ROOT=L"${AGENTCAD_ROOT}/python"
    )
    target_link_libraries(workspace_tests
        PRIVATE
            cad_workspace
            Agent-CAD::Assistant
            ads::qtadvanceddocking-qt5
            Qt5::Network
            Qt5::Test
            GTest::gtest
    )
    set_target_properties(workspace_tests PROPERTIES FOLDER "Agent-CAD/Tests")

    add_test(NAME Desktop.Workspace COMMAND workspace_tests)

    # 高 DPI 测试在独立进程中设置缩放，截图和样例写入单独目录。
    string(JOIN ":" high_dpi_filter
        Workspace.KeepsToolbarInSyncWithCommandsAndDocumentSwitches
        Workspace.ExercisesCommandInputSelectionCopyAndDocumentSwitch
        Workspace.Drafting*
        PythonHost.*
        PythonExamples.*
        CadAssistant.*
        DrawingRecorder.*
    )
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/dpi150")
    add_test(
        NAME Desktop.HighDpi
        COMMAND workspace_tests "--gtest_filter=${high_dpi_filter}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/dpi150"
    )

    add_test(NAME Desktop.Startup COMMAND Agent-CAD --check-startup)

    set_tests_properties(Desktop.Workspace Desktop.Startup Desktop.HighDpi PROPERTIES
        ENVIRONMENT "${qt_test_environment}"
        ENVIRONMENT_MODIFICATION "${python_test_path}"
        TIMEOUT 90
        LABELS "occt;desktop"
    )
    if(CMAKE_CONFIGURATION_TYPES STREQUAL "Debug")
        set_tests_properties(Desktop.Workspace Desktop.HighDpi PROPERTIES TIMEOUT 240)
    endif()
    set_property(TEST Desktop.HighDpi APPEND PROPERTY ENVIRONMENT "QT_SCALE_FACTOR=1.5")
endif()
