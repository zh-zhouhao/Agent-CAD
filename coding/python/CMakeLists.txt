# 宿主通过回调接收编辑请求，只有绑定模块需要链接 CPython。
find_path(PYBIND_HEADERS pybind11/embed.h
    PATHS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include"
    NO_DEFAULT_PATH
    REQUIRED
)

add_library(cad_python MODULE
    engine.cpp
    bridge.h
)

target_include_directories(cad_python PRIVATE "${PYBIND_HEADERS}")
target_compile_definitions(cad_python PRIVATE AGENTCAD_PY_HOME=L"${python_home}")
target_link_libraries(cad_python
    PRIVATE
        Python3::Python
        Agent-CAD::Core
        cad_drafting
)
set_target_properties(cad_python PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
    FOLDER "Agent-CAD/Python"
)

# 将解释器位置和 cad 脚本包放在绑定模块旁，脚本更新无需重新链接 DLL。
file(GENERATE
    OUTPUT "$<TARGET_FILE_DIR:cad_python>/python-home.txt"
    CONTENT "${python_home}"
)

add_custom_target(cad_script_package ALL
    COMMAND ${CMAKE_COMMAND}
        "-DSDK_SOURCE=${AGENTCAD_ROOT}/python/cad"
        "-DSDK_DESTINATION=$<TARGET_FILE_DIR:cad_python>/python"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/copy_sdk.cmake"
    VERBATIM
)
add_dependencies(cad_python cad_script_package)
set_target_properties(cad_script_package PROPERTIES FOLDER "Agent-CAD/Python")

if(BUILD_TESTING)
    # 测试直接加载随应用交付的绑定，测试宿主只采集编辑请求。
    add_executable(python_contract_tests contract_test.cpp)
    add_dependencies(python_contract_tests cad_python)

    target_link_libraries(python_contract_tests
        PRIVATE
            Qt5::Core
            Agent-CAD::Core
            GTest::gtest_main
    )
    target_compile_definitions(python_contract_tests PRIVATE
        CAD_BINDING_PATH="$<TARGET_FILE:cad_python>"
        CAD_SCRIPT_ROOT=L"${AGENTCAD_ROOT}/python"
    )
    set_target_properties(python_contract_tests PROPERTIES FOLDER "Agent-CAD/Tests")

    add_test(NAME Python.SpatialContract COMMAND python_contract_tests)
    set_tests_properties(Python.SpatialContract PROPERTIES
        LABELS "python"
        ENVIRONMENT_MODIFICATION "${python_test_path}"
    )
endif()
