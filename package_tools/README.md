# 构建与依赖维护

本文说明 `main-occt` 的构建入口和依赖维护方式。项目使用 vcpkg manifest 管理 Qt 5、Qt Advanced Docking System、Abseil、GoogleTest、pybind11 headers 和 Open CASCADE。

## 1. 日常构建

在仓库根目录执行：

```powershell
git submodule update --init --recursive
.\build_tools\cmake_configure.bat
.\build_tools\cmake_build.bat
.\build_tools\cmake_test.bat
.\build_tools\start_cad.bat
```

默认预设是 `vs2022-x64-release`。Debug 使用：

```powershell
.\build_tools\cmake_configure.bat vs2022-x64-debug
.\build_tools\cmake_build.bat vs2022-x64-debug
.\build_tools\cmake_test.bat vs2022-x64-debug
```

## 2. 依赖来源

| 文件或目录 | 作用 |
| --- | --- |
| [`vcpkg.json`](vcpkg.json) | 声明依赖和基线 |
| `3rd/vcpkg` | vcpkg 工具和端口源码 |
| `coding/cmake/init_vcpkg.cmake` | 初始化工具链、triplet 和缓存 |
| `coding/occt/CMakeLists.txt` | 链接 OCCT 模块 |
| `coding/app/CMakeLists.txt` | 链接 Qt、ADS 和 Abseil |

OCCT 使用 vcpkg 内置的 `opencascade` 端口，首次配置时自动下载或从缓存安装，不需要手动安装 ODA 或 OCCT SDK。

## 3. 修改依赖的流程

1. 修改 `vcpkg.json` 或子模块端口。
2. 重新运行 CMake 配置，确认安装计划和实际版本。
3. 构建 Release 和 Debug。
4. 运行 OCCT、桌面、Python 和 STEP 测试。
5. 记录依赖基线或子模块提交，再提交工程代码。

替换 DLL 前先保存图纸并退出正在运行的 Agent-CAD。不要把本机的 `build`、下载缓存和密钥提交到 Git。

## 4. 故障定位

- 依赖找不到：检查 `git submodule status`、vcpkg triplet 和配置日志。
- 启动缺 DLL：使用 `build_tools/start_cad.bat`，不要直接从其他 CAD 安装目录启动。
- 测试失败：查看构建输出目录的 `Testing/Temporary/LastTest.log`。
- OCCT 配置异常：确认 CMake 输出的 `OpenCASCADE_DIR` 位于当前 vcpkg 安装目录。
