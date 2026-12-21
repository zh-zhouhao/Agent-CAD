get_filename_component(AGENTCAD_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(PKG_TOOL_PATH "${AGENTCAD_ROOT}/package_tools" CACHE PATH "包工具和清单目录")
set(3RD_VCPKG_PATH "${AGENTCAD_ROOT}/3rd/vcpkg" CACHE PATH "开源依赖和缓存")
set(3RD_ZHPKG_PATH "${AGENTCAD_ROOT}/3rd/zhpkg" CACHE PATH "本机自管依赖")
set(VCPKG_TRIPLET_NAME "x64-windows-md-zh" CACHE STRING "目标 ABI")
set(ZHPKG_PREFIX "${3RD_ZHPKG_PATH}/${VCPKG_TRIPLET_NAME}")
# 复用下载和二进制缓存，清单安装树独立，切换分支不会卸载其他宿主依赖。
set(VCPKG_INSTALLED_ROOT "${3RD_VCPKG_PATH}/vcpkg_installed-${VCPKG_TRIPLET_NAME}-occt")
