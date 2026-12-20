cmake_minimum_required(VERSION 3.25)
# vcpkg 工具链必须在第一次启用编译器之前加载，否则会混用系统 Qt。
option(PYTHONODA_WITH_PYTHON "启用可选的宿主 Python 运行时" OFF)
if(PYTHONODA_WITH_PYTHON)
    if(NOT PYTHONODA_WITH_ODA)
        message(FATAL_ERROR "Python integration requires the native ODA host")
    endif()
    list(APPEND VCPKG_MANIFEST_FEATURES scripting)
endif()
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
if(PYTHONODA_WITH_ODA)
    add_subdirectory(oda)
    add_subdirectory(commands)
    if(PYTHONODA_WITH_PYTHON)
        find_package(Python3 3.13 EXACT REQUIRED COMPONENTS Interpreter Development.Embed)
        get_filename_component(python_home "${Python3_EXECUTABLE}" DIRECTORY)
    endif()
    add_subdirectory(app)
    if(PYTHONODA_WITH_PYTHON)
        add_subdirectory(python)
    endif()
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
