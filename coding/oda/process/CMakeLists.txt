# 仅编译桌面端代理。该目标不查找、不链接 ODA SDK。
find_package(Qt5Gui CONFIG REQUIRED)
set(worker_dir "${PYTHONODA_ROOT}/build/${VCPKG_TARGET_TRIPLET}/out/vs2022-x64-oda-release/bin/Release")
add_library(oda_client STATIC client.cpp protocol.h)
add_library(Agent-ODA::Oda ALIAS oda_client)
target_include_directories(oda_client PUBLIC ../include)
target_compile_definitions(oda_client PRIVATE PYTHONODA_WORKER_DIR=L"${worker_dir}")
target_link_libraries(oda_client PUBLIC Agent-ODA::Core Qt5::Gui)
set_target_properties(oda_client PROPERTIES FOLDER "Agent-ODA/Desktop")

if(BUILD_TESTING)
    # 重用原有的文档、渲染和命令测试，覆盖跨进程调用。
    add_executable(oda_integration_tests ../tests/runtime_test.cpp ../tests/drawing_test.cpp ../tests/viewport_test.cpp)
    target_link_libraries(oda_integration_tests PRIVATE Agent-ODA::Oda Agent-ODA::Storage GTest::gtest_main)
    add_test(NAME OdaProcess.Integration COMMAND oda_integration_tests)
    set_tests_properties(OdaProcess.Integration PROPERTIES TIMEOUT 180
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>")
endif()
