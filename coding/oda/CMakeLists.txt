# SDK 的本地发现仅来自指定 zhpkg 路径。换包后不得命中系统或历史缓存中的旧版本。
set(OdaDrawings_DIR "${ZHPKG_PREFIX}/oda-drawings/share/OdaDrawings")
if(NOT EXISTS "${OdaDrawings_DIR}/OdaDrawingsConfig.cmake")
    message(FATAL_ERROR "ODA SDK is not registered in ${OdaDrawings_DIR}. "
        "Run package_tools/zhpkg/Register-OdaDrawings.ps1 with the licensed SDK first.")
endif()
find_package(OdaDrawings CONFIG REQUIRED NO_DEFAULT_PATH PATHS "${OdaDrawings_DIR}")

# 禁止自动部署 SDK 文件。开发机在调试环境中从登记位置解析 ODA 动态库。
set(VCPKG_APPLOCAL_DEPS OFF)
add_executable(oda_sdk_probe sdk_probe.cpp)
target_link_libraries(oda_sdk_probe PRIVATE ODA::Drawings)
get_target_property(oda_bin ODA::Drawings ODA_RUNTIME_DIRS)
set(oda_paths "${oda_bin}")
list(REVERSE oda_paths)
list(TRANSFORM oda_paths PREPEND "PATH=path_list_prepend:")
get_target_property(oda_dll ODA::Drawings ODA_DATABASE_DLL)
set_target_properties(oda_sdk_probe PROPERTIES
    FOLDER "Agent-CAD/SDK"
    VS_DEBUGGER_COMMAND_ARGUMENTS "\"${oda_dll}\""
    VS_DEBUGGER_ENVIRONMENT "PATH=${oda_bin};%PATH%")
if(BUILD_TESTING)
    add_test(NAME OdaSdk.LinkAndLoad COMMAND oda_sdk_probe "${oda_dll}")
    set_tests_properties(OdaSdk.LinkAndLoad PROPERTIES
        ENVIRONMENT_MODIFICATION "${oda_paths}" LABELS "oda")
endif()

find_package(Qt5Gui CONFIG REQUIRED)
add_library(oda_adapter STATIC
    include/pythonoda/oda/viewport.h src/viewport.cpp
    include/pythonoda/oda/runtime.h
    src/runtime.cpp src/runtime_state.h
    include/pythonoda/oda/drawing.h src/drawing.cpp src/drawing_impl.h src/editing.cpp src/annotations.cpp src/annotations.h
    src/solids.h src/solids.cpp
    src/curve_operations.h src/curve_operations.cpp)
add_library(Agent-CAD::Oda ALIAS oda_adapter)
target_include_directories(oda_adapter PUBLIC include)
target_link_libraries(oda_adapter PUBLIC Agent-CAD::Core Qt5::Gui PRIVATE ODA::Drawings Agent-CAD::Storage)
set_target_properties(oda_adapter PROPERTIES FOLDER "Agent-CAD/SDK")

# 只在同一个已校验的包中同时登记 Spatial 入口和依赖时才优先启用 Spatial。
get_target_property(oda_runtime_files ODA::Drawings ODA_RUNTIME_FILES)
set(spatial_modules "${oda_runtime_files}")
list(FILTER spatial_modules INCLUDE REGEX "/SpaModeler(_[0-9.]+_[0-9]+)?[.]tx$")
if(spatial_modules AND oda_runtime_files MATCHES "/SpaACIS[.]dll(;|$)")
    target_compile_definitions(oda_adapter PRIVATE AGENT_CAD_HAS_SPATIAL=1)
    message(STATUS "ODA modeler preference: Spatial, fallback ModelerGeometry")
else()
    message(STATUS "ODA modeler preference: ModelerGeometry")
endif()

# 仅由桌面调试构建显式请求。正式宿主仍直接链接同一个 oda_adapter。
if(CMAKE_CONFIGURATION_TYPES STREQUAL "Release")
    add_executable(oda_worker EXCLUDE_FROM_ALL process/worker.cpp process/protocol.h)
    target_link_libraries(oda_worker PRIVATE Agent-CAD::Oda)
    set_target_properties(oda_worker PROPERTIES FOLDER "Agent-CAD/SDK")
    file(GENERATE OUTPUT "$<TARGET_FILE_DIR:oda_worker>/oda-worker-path.txt" CONTENT "$<TARGET_FILE_DIR:Qt5::Core>;${oda_bin}")
endif()

if(BUILD_TESTING)
    add_library(oda_fixture_tests OBJECT tests/spatial_roundtrip_test.cpp)
    target_link_libraries(oda_fixture_tests PRIVATE Agent-CAD::Oda Agent-CAD::Storage ODA::Drawings GTest::gtest)
    set_target_properties(oda_fixture_tests PROPERTIES FOLDER "Agent-CAD/Tests")
    add_executable(oda_integration_tests $<TARGET_OBJECTS:oda_fixture_tests> tests/runtime_test.cpp tests/drawing_test.cpp tests/viewport_test.cpp)
    target_link_libraries(oda_integration_tests PRIVATE Agent-CAD::Oda Agent-CAD::Storage GTest::gtest_main)
    set_target_properties(oda_integration_tests PROPERTIES FOLDER "Agent-CAD/Tests")
    add_test(NAME OdaSdk.Integration COMMAND oda_integration_tests)
    set_tests_properties(OdaSdk.Integration PROPERTIES
        ENVIRONMENT_MODIFICATION "${oda_paths};PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>"
        TIMEOUT 120 LABELS "oda")
endif()
