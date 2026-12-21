find_package(Qt5Gui CONFIG REQUIRED)
if(occt_prebuilt)
    set(OpenCASCADE_DIR "${occt_kit}/cmake")
else()
    set(OpenCASCADE_DIR "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/opencascade")
endif()
find_package(OpenCASCADE CONFIG REQUIRED GLOBAL NO_DEFAULT_PATH PATHS "${OpenCASCADE_DIR}")
message(STATUS "Agent-CAD kernel: Open CASCADE from ${OpenCASCADE_DIR}")
add_library(cad_occt STATIC include/agentcad/occt/document.h include/agentcad/occt/viewport.h
    model.h document.cpp editing.cpp solids.cpp curves.cpp viewport.cpp shading.cpp shading.h project.cpp step.cpp)
add_library(Agent-CAD::Occt ALIAS cad_occt)
target_include_directories(cad_occt PUBLIC include)
target_include_directories(cad_occt SYSTEM PRIVATE "${OpenCASCADE_INCLUDE_DIR}")
target_link_libraries(cad_occt
    PUBLIC Agent-CAD::Core Qt5::Gui
    PRIVATE Agent-CAD::Storage TKernel TKMath TKG2d TKG3d TKGeomBase TKBRep TKGeomAlgo TKTopAlgo
        TKPrim TKBO TKBool TKHLR TKMesh TKXSBase TKDESTEP)
set_target_properties(cad_occt PROPERTIES FOLDER "Agent-CAD/Modeling")

if(BUILD_TESTING)
    set(VCPKG_APPLOCAL_DEPS OFF)
    add_executable(occt_integration_tests tests/project_test.cpp tests/document_test.cpp tests/viewport_test.cpp)
    target_link_libraries(occt_integration_tests PRIVATE Agent-CAD::Occt Agent-CAD::Storage GTest::gtest_main)
    set_target_properties(occt_integration_tests PROPERTIES FOLDER "Agent-CAD/Tests")
    add_test(NAME Occt.Integration COMMAND occt_integration_tests)
    set_tests_properties(Occt.Integration PROPERTIES LABELS "occt" TIMEOUT 180
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:TKernel>;PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>")
endif()
