cmake_minimum_required(VERSION 3.25)
# vcpkg 工具链必须在第一次启用编译器之前加载，否则会混用系统 Qt。
include(cmake/init_path.cmake)
include(cmake/init_vcpkg.cmake)
project(PythonOda VERSION 0.1.0 LANGUAGES CXX)
include(cmake/init_config.cmake)
include(CTest)

find_package(Qt5Core CONFIG REQUIRED)
if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
endif()
