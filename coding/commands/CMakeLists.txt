# 共享几何计算只产生编辑计划。Python 模块无需链接 SDK，只依赖核心编辑类型。
add_library(cad_drafting STATIC include/agentcad/commands/drafting.h src/drafting.cpp)
target_include_directories(cad_drafting PUBLIC include)
target_link_libraries(cad_drafting PUBLIC Agent-CAD::Core)
set_target_properties(cad_drafting PROPERTIES FOLDER "Agent-CAD/Commands")
add_library(cad_commands STATIC include/agentcad/commands/session.h src/session.cpp include/agentcad/commands/input.h src/input.cpp)
add_library(Agent-CAD::Commands ALIAS cad_commands)
target_include_directories(cad_commands PUBLIC include)
target_link_libraries(cad_commands PUBLIC Agent-CAD::Occt cad_drafting)
set_target_properties(cad_commands PROPERTIES FOLDER "Agent-CAD/Commands")

if(BUILD_TESTING)
    add_executable(spatial_command_tests tests/spatial_command_test.cpp src/input.cpp)
    target_include_directories(spatial_command_tests PRIVATE include)
    target_link_libraries(spatial_command_tests PRIVATE Agent-CAD::Core Qt5::Core GTest::gtest_main)
    set_target_properties(spatial_command_tests PROPERTIES FOLDER "Agent-CAD/Tests")
    add_test(NAME Spatial.Commands COMMAND spatial_command_tests)
    set_tests_properties(Spatial.Commands PROPERTIES LABELS "core"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>")

    target_sources(occt_integration_tests PRIVATE tests/session_test.cpp)
    target_link_libraries(occt_integration_tests PRIVATE Agent-CAD::Commands)
endif()
