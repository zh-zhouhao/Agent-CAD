# 解释器只由可选 DLL 动态接入，宿主本身没有 Python 导入表。
find_path(PYBIND_HEADERS pybind11/embed.h PATHS
    "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include" NO_DEFAULT_PATH REQUIRED)
add_library(cad_python MODULE engine.cpp bridge.h)
target_include_directories(cad_python PRIVATE "${PYBIND_HEADERS}" ../oda/include ../core/include)
target_compile_definitions(cad_python PRIVATE PYTHONODA_PY_HOME=L"${python_home}")
target_link_libraries(cad_python PRIVATE Python3::Python)
set_target_properties(cad_python PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}" FOLDER "PythonOda/Python")
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:cad_python>/python-home.txt" CONTENT "${python_home}")
add_custom_target(cad_script_package ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PYTHONODA_ROOT}/python/cad" "$<TARGET_FILE_DIR:cad_python>/python/cad"
    VERBATIM)
add_dependencies(cad_python cad_script_package)
add_dependencies(PythonOda cad_python)
target_compile_definitions(cad_workspace PRIVATE PYTHONODA_WITH_PYTHON)
if(BUILD_TESTING)
    add_dependencies(workspace_tests cad_python)
    target_compile_definitions(workspace_tests PRIVATE PYTHONODA_TEST_SCRIPTS=L"${PYTHONODA_ROOT}/python")
    target_sources(workspace_tests PRIVATE ../app/tests/python_cases.cpp)
endif()
set_target_properties(cad_script_package PROPERTIES FOLDER "PythonOda/Python")
