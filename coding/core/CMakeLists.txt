# 核心编辑类型和几何计算由命令层、建模层和 Python 绑定共享。
add_library(cad_core STATIC
    include/agentcad/core/edit.h
    include/agentcad/core/snap_index.h
    include/agentcad/core/spatial.h
    include/agentcad/core/geometry.h
    include/agentcad/core/model_snapshot.h

    src/snap_index.cpp
    src/spatial.cpp
    src/geometry.cpp
    src/model_snapshot.cpp
)
add_library(Agent-CAD::Core ALIAS cad_core)

target_include_directories(cad_core PUBLIC include)
target_link_libraries(cad_core PRIVATE absl::strings)
set_target_properties(cad_core PROPERTIES FOLDER "Agent-CAD/Core")

if(BUILD_TESTING)
    add_executable(geometry_tests
        tests/spatial_test.cpp
        tests/geometry_test.cpp
        tests/model_snapshot_test.cpp
        tests/snap_index_test.cpp
    )

    target_link_libraries(geometry_tests
        PRIVATE
            Agent-CAD::Core
            GTest::gtest_main
    )
    set_target_properties(geometry_tests PROPERTIES FOLDER "Agent-CAD/Tests")

    gtest_discover_tests(geometry_tests
        DISCOVERY_MODE PRE_TEST
        PROPERTIES LABELS "core"
    )
endif()
