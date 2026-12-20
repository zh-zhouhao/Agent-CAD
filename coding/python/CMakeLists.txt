# 宿主必须加载此模块。将 CPython 依赖限制在绑定层，保持核心与 ODA 适配层独立。
find_path(PYBIND_HEADERS pybind11/embed.h PATHS
    "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include" NO_DEFAULT_PATH REQUIRED)
add_library(cad_python MODULE engine.cpp bridge.h)
target_include_directories(cad_python PRIVATE "${PYBIND_HEADERS}" ../oda/include ../core/include)
target_compile_definitions(cad_python PRIVATE PYTHONODA_PY_HOME=L"${python_home}")
target_link_libraries(cad_python PRIVATE Python3::Python Agent-ODA::Core cad_drafting)
set_target_properties(cad_python PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}" FOLDER "Agent-ODA/Python")
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:cad_python>/python-home.txt" CONTENT "${python_home}")
add_custom_target(cad_script_package ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PYTHONODA_ROOT}/python/cad" "$<TARGET_FILE_DIR:cad_python>/python/cad"
    VERBATIM)
add_dependencies(cad_python cad_script_package)
set_target_properties(cad_script_package PROPERTIES FOLDER "Agent-ODA/Python")

if(BUILD_TESTING)
    # 直接加载随应用交付的 CPython 绑定，测试宿主只采集编辑请求，不链接建模器。
    add_executable(python_contract_tests contract_test.cpp)
    target_include_directories(python_contract_tests PRIVATE ../oda/include)
    target_link_libraries(python_contract_tests PRIVATE Qt5::Core Agent-ODA::Core GTest::gtest_main)
    target_compile_definitions(python_contract_tests PRIVATE
        CAD_BINDING_PATH="$<TARGET_FILE:cad_python>" CAD_SCRIPT_ROOT=L"${PYTHONODA_ROOT}/python")
    add_dependencies(python_contract_tests cad_python)
    set_target_properties(python_contract_tests PROPERTIES FOLDER "Agent-ODA/Tests")
    add_test(NAME Python.SpatialContract COMMAND python_contract_tests)
    set_tests_properties(Python.SpatialContract PROPERTIES LABELS "python"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${python_home};PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>")
endif()
