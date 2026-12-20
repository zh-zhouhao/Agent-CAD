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
    FOLDER "PythonOda/SDK"
    VS_DEBUGGER_COMMAND_ARGUMENTS "\"${oda_dll}\""
    VS_DEBUGGER_ENVIRONMENT "PATH=${oda_bin};%PATH%")
if(BUILD_TESTING)
    add_test(NAME OdaSdk.LinkAndLoad COMMAND oda_sdk_probe "${oda_dll}")
    set_tests_properties(OdaSdk.LinkAndLoad PROPERTIES
        ENVIRONMENT_MODIFICATION "${oda_paths}" LABELS "oda")
endif()
