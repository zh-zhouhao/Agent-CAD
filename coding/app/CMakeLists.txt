find_package(Qt5Widgets CONFIG REQUIRED)
# overlay 固定 Qt5 版 ADS，避免在同一宿主混入 Qt6。
find_package(qtadvanceddocking-qt5 CONFIG REQUIRED)
set(VCPKG_APPLOCAL_DEPS OFF)
add_library(cad_workspace STATIC
    drafting_dialogs.cpp workspace.h workspace.cpp workspace_actions.cpp workspace_files.cpp workspace_docks.cpp workspace_panels.cpp
    ui/icons.h ui/icons.cpp ui/theme.h ui/theme.cpp
    ui/drafting_guides.h ui/drafting_guides.cpp
    snap_index.cpp snap_index.h recovery.cpp recovery.h
    plugin_command.cpp
    drawing_template.cpp drawing_template.h recording_window.cpp recording_window.h
    python_console.cpp python_console.h ui/python_editor.cpp ui/python_editor.h
    script_controller.cpp script_controller.h canvas.h canvas.cpp)
target_link_libraries(cad_workspace
    PUBLIC PythonOda::Commands Qt5::Widgets
    PRIVATE ads::qtadvanceddocking-qt5 absl::flat_hash_map absl::strings)
target_include_directories(cad_workspace PUBLIC .)
add_dependencies(cad_workspace cad_python)
add_executable(PythonOda WIN32 main.cpp)
target_link_libraries(PythonOda PRIVATE cad_workspace Qt5::WinMain)
if(PYTHONODA_CAD_DEBUG)
    set(runtime_dirs)
    set(plugins "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/plugins")
else()
    get_target_property(runtime_dirs ODA::Drawings ODA_RUNTIME_DIRS)
    set(plugins "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/plugins")
endif()
list(PREPEND runtime_dirs "${python_home}")
set_target_properties(cad_workspace PythonOda PROPERTIES FOLDER "PythonOda/Desktop")
set_target_properties(PythonOda PROPERTIES
    VS_DEBUGGER_ENVIRONMENT "PATH=$<TARGET_FILE_DIR:Qt5::Core>;${runtime_dirs};%PATH%\nQT_PLUGIN_PATH=${plugins}")
if(BUILD_TESTING)
    find_package(Qt5Test CONFIG REQUIRED)
    add_executable(workspace_tests tests/workspace_test.cpp tests/python_cases.cpp tests/examples_test.cpp tests/recording_test.cpp)
    add_dependencies(workspace_tests PythonOda)
    target_compile_definitions(workspace_tests PRIVATE PYTHONODA_TEST_SCRIPT_ROOT=L"${PYTHONODA_ROOT}/python")
    target_link_libraries(workspace_tests PRIVATE cad_workspace ads::qtadvanceddocking-qt5 Qt5::Test GTest::gtest)
    set_target_properties(workspace_tests PROPERTIES FOLDER "PythonOda/Tests")
    add_test(NAME Desktop.Workspace COMMAND workspace_tests)
    # 单独进程在创建 QApplication 前设置缩放，不与常规截图和 DWG 样例共用目录。
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/dpi150")
    add_test(NAME Desktop.HighDpi COMMAND workspace_tests
        --gtest_filter=Workspace.KeepsToolbarInSyncWithCommandsAndDocumentSwitches:Workspace.ExercisesCommandInputSelectionCopyAndDocumentSwitch:Workspace.Drafting*:PythonHost.*:PythonExamples.*:DrawingRecorder.*
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/dpi150")
    add_test(NAME Desktop.Startup COMMAND PythonOda --check-startup)
    list(REVERSE runtime_dirs)
    list(TRANSFORM runtime_dirs PREPEND "PATH=path_list_prepend:")
    set_tests_properties(Desktop.Workspace Desktop.Startup Desktop.HighDpi PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_PLUGIN_PATH=${plugins}"
        ENVIRONMENT_MODIFICATION "${runtime_dirs};PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>"
        TIMEOUT 90 LABELS "oda;desktop")
    if(PYTHONODA_CAD_DEBUG)
        set_tests_properties(Desktop.Workspace Desktop.HighDpi PROPERTIES TIMEOUT 240)
    endif()
    set_property(TEST Desktop.HighDpi APPEND PROPERTY ENVIRONMENT "QT_SCALE_FACTOR=1.5")
endif()
