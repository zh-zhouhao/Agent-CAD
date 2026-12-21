set(vcpkg_dir "${PKG_TOOL_PATH}/vcpkg")
set(overlay "${PKG_TOOL_PATH}/vcpkg-overlay")

# 先检查两个子模块，避免在引导工具链后才发现端口或 triplet 缺失。
if(NOT EXISTS "${vcpkg_dir}/.vcpkg-root"
    OR NOT EXISTS "${overlay}/triplets/${VCPKG_TRIPLET_NAME}.cmake"
    OR NOT EXISTS "${overlay}/ports/pybind11-headers/portfile.cmake"
    OR NOT EXISTS "${overlay}/ports/qt-advanced-docking-system/portfile.cmake"
)
    message(FATAL_ERROR "请先在仓库根目录执行 git submodule update --init --recursive")
endif()

if(NOT EXISTS "${vcpkg_dir}/vcpkg.exe")
    execute_process(
        COMMAND cmd /c bootstrap-vcpkg.bat -disableMetrics
        WORKING_DIRECTORY "${vcpkg_dir}"
        COMMAND_ERROR_IS_FATAL ANY
    )
endif()

# 首次构建 OCCT 会编译数千个源文件。限制低内存开发机上的并发，尊重用户和 CI 的显式设置。
if(NOT DEFINED ENV{VCPKG_MAX_CONCURRENCY})
    cmake_host_system_information(RESULT memory_mb QUERY TOTAL_PHYSICAL_MEMORY)
    if(memory_mb LESS_EQUAL 16384)
        cmake_host_system_information(RESULT cores QUERY NUMBER_OF_LOGICAL_CORES)
        math(EXPR jobs "${memory_mb} / 2400")
        if(jobs LESS 1)
            set(jobs 1)
        elseif(jobs GREATER cores)
            set(jobs "${cores}")
        endif()
        set(ENV{VCPKG_MAX_CONCURRENCY} "${jobs}")
    endif()
endif()

# 让工具链处理清单版本、overlay 变化和并发锁，不再用单个文件的时间戳跳过安装。
set(CMAKE_TOOLCHAIN_FILE "${vcpkg_dir}/scripts/buildsystems/vcpkg.cmake"
    CACHE FILEPATH "vcpkg toolchain"
)
set(VCPKG_TARGET_TRIPLET "${VCPKG_TRIPLET_NAME}" CACHE STRING "目标 triplet")
set(VCPKG_MANIFEST_DIR "${PKG_TOOL_PATH}" CACHE PATH "vcpkg.json 所在路径")

# 已有构建目录可能带有共享安装树的旧缓存，必须在载入工具链前切换到本工程的安装目录。
set(VCPKG_INSTALLED_DIR "${VCPKG_INSTALLED_ROOT}" CACHE PATH "OCCT 宿主依赖安装树" FORCE)

# 每次从子模块路径重新设置端口列表，清除旧构建目录缓存的失效端口路径。
set(VCPKG_OVERLAY_TRIPLETS "${overlay}/triplets" CACHE PATH "自定义 triplet")
set(VCPKG_OVERLAY_PORTS "${overlay}/ports")

set(VCPKG_INSTALL_OPTIONS
    "--x-downloads-root=${3RD_VCPKG_PATH}/vcpkg_downloads"
    "--x-buildtrees-root=${3RD_VCPKG_PATH}/vcpkg_buildtrees"
    "--x-packages-root=${3RD_VCPKG_PATH}/vcpkg_packages"
)
set(VCPKG_APPLOCAL_DEPS ON CACHE BOOL "为可执行文件复制实际引用的动态库")
