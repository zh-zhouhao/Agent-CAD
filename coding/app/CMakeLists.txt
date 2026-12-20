find_package(Qt5Widgets CONFIG REQUIRED)
# overlay 固定 Qt5 版 ADS，避免在同一宿主混入 Qt6。
find_package(qtadvanceddocking-qt5 CONFIG REQUIRED)
find_package(absl CONFIG REQUIRED)
set(VCPKG_APPLOCAL_DEPS OFF)
add_library(cad_workspace STATIC
    workspace.h workspace.cpp workspace_actions.cpp workspace_files.cpp workspace_docks.cpp workspace_panels.cpp
    ui/icons.h ui/icons.cpp ui/theme.h ui/theme.cpp
    snap_index.cpp snap_index.h recovery.cpp recovery.h
    script_controller.cpp script_controller.h canvas.h canvas.cpp)
target_link_libraries(cad_workspace
    PUBLIC PythonOda::Commands Qt5::Widgets
    PRIVATE ads::qtadvanceddocking-qt5 absl::flat_hash_map absl::strings)
target_include_directories(cad_workspace PUBLIC .)
add_executable(PythonOda WIN32 main.cpp)
target_link_libraries(PythonOda PRIVATE cad_workspace Qt5::WinMain)
get_target_property(oda_dirs ODA::Drawings ODA_RUNTIME_DIRS)
set(plugins "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/plugins")
set_target_properties(cad_workspace PythonOda PROPERTIES FOLDER "PythonOda/Desktop")
set_target_properties(PythonOda PROPERTIES
    VS_DEBUGGER_ENVIRONMENT "PATH=$<TARGET_FILE_DIR:Qt5::Core>;${oda_dirs};%PATH%\nQT_PLUGIN_PATH=${plugins}")
if(BUILD_TESTING)
    find_package(Qt5Test CONFIG REQUIRED)
    add_executable(workspace_tests tests/workspace_test.cpp)
    target_link_libraries(workspace_tests PRIVATE cad_workspace ads::qtadvanceddocking-qt5 Qt5::Test GTest::gtest)
    set_target_properties(workspace_tests PROPERTIES FOLDER "PythonOda/Tests")
    if(PYTHONODA_WITH_PYTHON)
        list(APPEND oda_dirs "${python_home}")
    endif()
    add_test(NAME Desktop.Workspace COMMAND workspace_tests)
    add_test(NAME Desktop.Startup COMMAND PythonOda --check-startup)
    list(REVERSE oda_dirs)
    list(TRANSFORM oda_dirs PREPEND "PATH=path_list_prepend:")
    set_tests_properties(Desktop.Workspace Desktop.Startup PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_PLUGIN_PATH=${plugins}"
        ENVIRONMENT_MODIFICATION "${oda_dirs};PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>"
        TIMEOUT 90 LABELS "oda;desktop")
endif()
