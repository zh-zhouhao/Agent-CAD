find_package(Qt5Gui CONFIG REQUIRED)

add_library(cad_occt STATIC
    include/agentcad/occt/document.h
    include/agentcad/occt/viewport.h

    # 文档、拓扑与编辑
    model.h
    document.cpp
    editing.cpp
    inspection.cpp
    solids.cpp
    curves.cpp

    # 视口与着色
    viewport.cpp
    topology.cpp
    topology.h
    shading.cpp
    shading.h

    # 工程文件与 STEP 交换
    project.cpp
    step.cpp
)
add_library(Agent-CAD::Occt ALIAS cad_occt)

# 对外只暴露核心数据和 Qt 图形类型，OCCT 头文件与建模库留在实现层。
target_include_directories(cad_occt PUBLIC include)
target_include_directories(cad_occt SYSTEM PRIVATE "${OpenCASCADE_INCLUDE_DIR}")
target_link_libraries(cad_occt
    PUBLIC
        Agent-CAD::Core
        Qt5::Gui
    PRIVATE
        Agent-CAD::Storage

        # 几何与拓扑
        TKernel
        TKMath
        TKG2d
        TKG3d
        TKGeomBase
        TKBRep
        TKGeomAlgo
        TKTopAlgo

        # 基本体与布尔运算
        TKPrim
        TKBO
        TKBool

        # 消隐、网格与 STEP 交换
        TKHLR
        TKMesh
        TKXSBase
        TKDESTEP
)
set_target_properties(cad_occt PROPERTIES FOLDER "Agent-CAD/Modeling")

if(BUILD_TESTING)
    # Qt 和 OCCT 共用同一套运行库目录，测试按构建配置从 PATH 加载 DLL。
    set(VCPKG_APPLOCAL_DEPS OFF)

    add_executable(occt_integration_tests
        tests/project_test.cpp
        tests/document_test.cpp
        tests/viewport_test.cpp
    )

    target_link_libraries(occt_integration_tests
        PRIVATE
            Agent-CAD::Occt
            Agent-CAD::Storage
            GTest::gtest_main
    )
    set_target_properties(occt_integration_tests PROPERTIES FOLDER "Agent-CAD/Tests")

    add_test(NAME Occt.Integration COMMAND occt_integration_tests)
    set_tests_properties(Occt.Integration PROPERTIES
        LABELS "occt"
        TIMEOUT 180
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>"
    )
endif()
