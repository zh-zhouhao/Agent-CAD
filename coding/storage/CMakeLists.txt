add_library(drawing_storage STATIC
    include/agentcad/storage/drawing_source.h
    include/agentcad/storage/publish_copy.h

    src/publish_copy_win.cpp
    src/drawing_source_win.cpp
)
add_library(Agent-CAD::Storage ALIAS drawing_storage)

target_include_directories(drawing_storage PUBLIC include)
target_link_libraries(drawing_storage PUBLIC Qt5::Core)
set_target_properties(drawing_storage PROPERTIES FOLDER "Agent-CAD/Storage")

if(BUILD_TESTING)
    add_executable(drawing_source_tests
        tests/drawing_source_test.cpp
        tests/publish_copy_test.cpp
    )

    target_link_libraries(drawing_source_tests
        PRIVATE
            Agent-CAD::Storage
            GTest::gtest_main
    )
    set_target_properties(drawing_source_tests PROPERTIES FOLDER "Agent-CAD/Tests")

    gtest_discover_tests(drawing_source_tests
        DISCOVERY_MODE PRE_TEST
        PROPERTIES LABELS "storage"
    )
endif()
