cmake_minimum_required(VERSION 3.25)
# vcpkg 工具链必须在第一次启用编译器之前加载，否则会混用系统 Qt。
include(cmake/init_path.cmake)
include(cmake/init_vcpkg.cmake)
project(PythonOda VERSION 0.1.0 LANGUAGES CXX)
include(cmake/init_config.cmake)
include(CTest)

find_package(Qt5Core CONFIG REQUIRED)
find_package(absl CONFIG REQUIRED)
if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
endif()

add_subdirectory(core)
add_subdirectory(storage)

option(PYTHONODA_WITH_ODA "编译需要真实 Drawings SDK 的目标" OFF)
option(PYTHONODA_CAD_DEBUG "调试桌面宿主，使用独立的 Release ODA 工作进程" OFF)
if(PYTHONODA_WITH_ODA OR PYTHONODA_CAD_DEBUG)
    if(PYTHONODA_CAD_DEBUG)
        if(PYTHONODA_WITH_ODA OR NOT CMAKE_CONFIGURATION_TYPES STREQUAL "Debug")
            message(FATAL_ERROR "Use the vs2022-x64-cad-debug preset to debug the desktop host")
        endif()
        add_subdirectory(oda/process)
    else()
        add_subdirectory(oda)
    endif()
    add_subdirectory(commands)
    # 只有基础库测试可独立于宿主构建。所有桌面目标共享同一套 CPython 和 cad 包。
    find_package(Python3 3.13 EXACT REQUIRED COMPONENTS Interpreter Development.Embed)
    get_filename_component(python_home "${Python3_EXECUTABLE}" DIRECTORY)
    add_subdirectory(python)
    add_subdirectory(assistant)
    add_subdirectory(app)
    set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT PythonOda)
endif()

if(BUILD_TESTING)
    add_executable(loaded_module_tests tests/loaded_module_test.cpp)
    target_link_libraries(loaded_module_tests PRIVATE GTest::gtest_main)
    set_target_properties(loaded_module_tests PROPERTIES FOLDER "PythonOda/Tests")
    gtest_discover_tests(loaded_module_tests DISCOVERY_MODE PRE_TEST PROPERTIES LABELS "package")

    find_program(PWSH_EXECUTABLE pwsh REQUIRED)
    add_test(NAME Packaging.OdaRegistration COMMAND "${PWSH_EXECUTABLE}" -NoProfile
        -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/zhpkg/registration.ps1"
        -Script "${PKG_TOOL_PATH}/zhpkg/Register-OdaDrawings.ps1"
        -WorkDir "${CMAKE_BINARY_DIR}/tests/zhpkg"
        -Dll "$<TARGET_FILE:GTest::gtest>")
    set_tests_properties(Packaging.OdaRegistration PROPERTIES LABELS "package")
endif()

add_subdirectory("${PYTHONODA_ROOT}/tools/dwg_audit" tools/dwg_audit)
