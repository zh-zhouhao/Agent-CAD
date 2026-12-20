find_package(Qt5Gui CONFIG REQUIRED)
if(occt_prebuilt)
    set(OpenCASCADE_DIR "${occt_kit}/cmake")
else()
    set(OpenCASCADE_DIR "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/opencascade")
endif()
find_package(OpenCASCADE CONFIG REQUIRED GLOBAL NO_DEFAULT_PATH PATHS "${OpenCASCADE_DIR}")
message(STATUS "Agent-ODA kernel: Open CASCADE from ${OpenCASCADE_DIR}")
add_library(occt_adapter STATIC model.h drawing.cpp editing.cpp solids.cpp curves.cpp viewport.cpp shading.cpp shading.h project.cpp step.cpp)
add_library(Agent-ODA::Kernel ALIAS occt_adapter)
target_compile_definitions(occt_adapter PUBLIC AGENT_OCCT=1)
target_include_directories(occt_adapter PUBLIC ../oda/include)
target_include_directories(occt_adapter SYSTEM PRIVATE "${OpenCASCADE_INCLUDE_DIR}")
target_link_libraries(occt_adapter
    PUBLIC Agent-ODA::Core Qt5::Gui
    PRIVATE Agent-ODA::Storage TKernel TKMath TKG2d TKG3d TKGeomBase TKBRep TKGeomAlgo TKTopAlgo
        TKPrim TKBO TKBool TKHLR TKMesh TKXSBase TKDESTEP)
set_target_properties(occt_adapter PROPERTIES FOLDER "Agent-ODA/SDK")

if(BUILD_TESTING)
    set(VCPKG_APPLOCAL_DEPS OFF)
    add_executable(occt_integration_tests tests/project_test.cpp ../oda/tests/drawing_test.cpp ../oda/tests/viewport_test.cpp)
    target_link_libraries(occt_integration_tests PRIVATE Agent-ODA::Kernel Agent-ODA::Storage GTest::gtest_main)
    set_target_properties(occt_integration_tests PROPERTIES FOLDER "Agent-ODA/Tests")
    add_test(NAME Occt.Integration COMMAND occt_integration_tests)
    set_tests_properties(Occt.Integration PROPERTIES LABELS "occt" TIMEOUT 180
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:TKernel>;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>")
endif()
