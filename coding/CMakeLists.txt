cmake_minimum_required(VERSION 3.25)

# vcpkg 在 project() 阶段安装依赖，需要提前确定是否构建测试。
option(BUILD_TESTING "Build the testing tree." ON)
if(BUILD_TESTING)
    list(APPEND VCPKG_MANIFEST_FEATURES tests)
endif()

# vcpkg 工具链必须在第一次启用编译器之前加载，否则会混用系统 Qt。
include(cmake/init_path.cmake)
include(cmake/init_vcpkg.cmake)

project(Agent-CAD VERSION 0.1.0 LANGUAGES CXX)

include(cmake/init_config.cmake)
include(CTest)

# 只允许从当前 triplet 的官方端口加载内核，避免命中系统安装或另一套调试库。
set(OpenCASCADE_DIR "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/opencascade")
find_package(OpenCASCADE CONFIG REQUIRED NO_DEFAULT_PATH)
message(STATUS "Agent-CAD kernel: Open CASCADE ${OpenCASCADE_VERSION} from ${OpenCASCADE_DIR}")

find_package(Qt5Core CONFIG REQUIRED)

# 绑定模块、桌面调试和集成测试共用同一个 Python 解释器目录。
find_package(Python3 3.13 EXACT REQUIRED
    COMPONENTS
        Interpreter
        Development.Embed
)
get_filename_component(python_home "${Python3_EXECUTABLE}" DIRECTORY)

if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
    find_program(PWSH_EXECUTABLE pwsh REQUIRED)

    # 嵌入 Python 的测试进程需要同时找到解释器和当前配置的 Qt 运行库。
    set(python_test_path
        "PATH=path_list_prepend:${python_home}"
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>"
    )
endif()

# 核心数据与文件读写是基础库。OCCT 层管理文档，命令层组织编辑，桌面程序再接入脚本与助手。
add_subdirectory(core)
add_subdirectory(storage)

add_subdirectory(occt)
add_subdirectory(commands)

add_subdirectory(python)
add_subdirectory(assistant)
add_subdirectory(app)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT Agent-CAD)

# 审计工具位于源码树之外，显式指定其构建目录。
add_subdirectory("${AGENTCAD_ROOT}/tools/project_audit" tools/project_audit)
