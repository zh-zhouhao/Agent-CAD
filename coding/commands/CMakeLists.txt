# 绘图算法只计算编辑计划，Python 绑定可以复用它们，无需链接 OCCT。
add_library(cad_drafting STATIC
    include/agentcad/commands/drafting.h

    src/drafting.cpp
)
target_include_directories(cad_drafting PUBLIC include)
target_link_libraries(cad_drafting PUBLIC Agent-CAD::Core)
set_target_properties(cad_drafting PROPERTIES FOLDER "Agent-CAD/Commands")

# 会话负责解析输入，并把编辑计划提交到当前文档。
add_library(cad_commands STATIC
    include/agentcad/commands/session.h
    include/agentcad/commands/input.h

    src/session.cpp
    src/input.cpp
)
add_library(Agent-CAD::Commands ALIAS cad_commands)

target_include_directories(cad_commands PUBLIC include)
target_link_libraries(cad_commands
    PUBLIC
        Agent-CAD::Occt
        cad_drafting
)
set_target_properties(cad_commands PROPERTIES FOLDER "Agent-CAD/Commands")

if(BUILD_TESTING)
    # 输入解析可以单独测试，无需初始化建模文档。
    add_executable(spatial_command_tests
        tests/spatial_command_test.cpp
        src/input.cpp
    )

    target_include_directories(spatial_command_tests PRIVATE include)
    target_link_libraries(spatial_command_tests
        PRIVATE
            Agent-CAD::Core
            Qt5::Core
            GTest::gtest_main
    )
    set_target_properties(spatial_command_tests PROPERTIES FOLDER "Agent-CAD/Tests")

    add_test(NAME Spatial.Commands COMMAND spatial_command_tests)
    set_tests_properties(Spatial.Commands PROPERTIES
        LABELS "core"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>"
    )

    # 会话测试需要真实文档，复用 occt 目录中创建的集成测试目标。
    target_sources(occt_integration_tests PRIVATE tests/session_test.cpp)
    target_link_libraries(occt_integration_tests PRIVATE Agent-CAD::Commands)
endif()
