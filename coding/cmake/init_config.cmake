if(NOT MSVC
    OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8
    OR NOT VCPKG_TARGET_TRIPLET STREQUAL "x64-windows-md-zh"
)
    message(FATAL_ERROR "首版仅支持 MSVC x64 与 x64-windows-md-zh，请使用 VS2022 x64 预设")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 运行时库与 vcpkg triplet 保持一致，Debug 使用调试版 DLL，其余配置使用发布版 DLL。
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

# Release 保留调试符号，便于定位发布版崩溃，同时让链接器移除未引用的代码。
add_compile_options(
    /utf-8
    /permissive-
    /W4
    /Zc:__cplusplus
    /MP
    "$<$<CONFIG:Release>:/Zi>"
)
add_link_options(
    "$<$<CONFIG:Release>:/DEBUG:FULL>"
    "$<$<CONFIG:Release>:/OPT:REF>"
)
