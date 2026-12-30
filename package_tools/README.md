# 构建与依赖维护

本文说明 `main-occt` 的构建入口和依赖维护方式。vcpkg 清单管理 Qt 5、Qt Advanced Docking System、pybind11 头文件和 Open CASCADE。CMake 单独查找本机的 CPython 3.13 解释器和嵌入开发库。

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

默认启用测试，CMake 会选择清单中的 `tests` 功能并安装 GoogleTest。仅构建桌面程序时，在 `coding/` 下执行以下命令。

```powershell
cmake --preset vs2022-x64-release -DBUILD_TESTING=OFF
cmake --build --preset vs2022-x64-release --target Agent-CAD
```

各预设共享同一套已安装依赖。恢复测试时，在对应预设上用 `-DBUILD_TESTING=ON` 重新配置并构建，再运行测试。

## 2. 依赖来源

| 文件或目录 | 作用 |
| --- | --- |
| [`vcpkg.json`](vcpkg.json) | 声明依赖和基线 |
| `package_tools/vcpkg` | vcpkg 工具和内置端口 |
| `package_tools/vcpkg-overlay` | 自定义 triplet、Qt 停靠组件和 pybind11 头文件端口 |
| `3rd/vcpkg` | 下载缓存、构建中间文件和已安装的依赖 |
| `coding/cmake/init_vcpkg.cmake` | 初始化工具链、triplet 和缓存 |
| `coding/occt/CMakeLists.txt` | 链接 OCCT 模块 |
| `coding/app/CMakeLists.txt` | 链接 Qt、ADS 和 Windows 凭据 API |

OCCT 使用 vcpkg 内置的 `opencascade` 端口，首次配置时自动下载或从缓存安装。

### 构建产物放在哪里？

`3rd/vcpkg/` 存放第三方依赖，`build/` 存放本工程的生成文件。Release 和 Debug 共用一棵 vcpkg 安装树，各自使用匹配的运行库和程序目录。

| 用途 | 仓库相对路径 |
| --- | --- |
| vcpkg 下载的源码包和工具 | `3rd/vcpkg/vcpkg_downloads/` |
| vcpkg 解压并应用补丁后的源码 | `3rd/vcpkg/vcpkg_buildtrees/<端口名>/src/` |
| 依赖安装树 | `3rd/vcpkg/vcpkg_installed-x64-windows-md-zh/` |
| Release 程序 | `build/x64-windows-md-zh/out/vs2022-x64-release/bin/Release/` |
| Debug 程序 | `build/x64-windows-md-zh/out/vs2022-x64-debug/bin/Debug/` |

两个程序目录都包含 `Agent-CAD.exe`、`cad_python.dll`、`python/cad/` 和 `knowledge/hole_rules.json`。通过 `.\build_tools\start_cad.bat` 启动 Release，通过 `.\build_tools\Start-Cad.ps1 -Configuration Debug` 启动 Debug。启动脚本会设置对应的运行库和 Qt 插件路径。

第三方源码保留在 vcpkg 的原目录中。查看 Open CASCADE 实现时，打开 `3rd/vcpkg/vcpkg_buildtrees/opencascade/src/` 下的版本目录，再进入其中的 `src/`。vcpkg 重新编译同一版本时可能重建 `.clean` 目录，请勿在其中保存自己的修改。

重建 Agent-CAD 时，先退出程序并保存输出目录内需要保留的样图，只删除仓库根目录的 `build/`，再按第 1 节配置和构建。保留 `3rd/` 和 `package_tools/`。删除整个 `3rd/` 会同时清掉源码包和解压目录。从二进制缓存恢复依赖时，vcpkg 可能跳过源码下载和解压。

## 3. 修改依赖的流程

1. 修改 `vcpkg.json` 或子模块端口。
2. 重新运行 CMake 配置，确认安装计划和实际版本。
3. 构建 Release 和 Debug。
4. 运行 OCCT、桌面、Python 和 STEP 测试。
5. 记录依赖基线或子模块提交，再提交工程代码。

替换 DLL 前先保存图纸并退出正在运行的 Agent-CAD。不要把本机的 `build`、下载缓存和密钥提交到 Git。

## 4. 故障定位

- 如果依赖安装目录改名后仍引用旧路径，请在 `coding/` 下运行 `cmake --fresh --preset vs2022-x64-release`。Debug 使用 `vs2022-x64-debug`。这会重建对应预设的 CMake 缓存，并保留已安装的依赖。
- 依赖找不到：检查 `git submodule status`、vcpkg triplet 和配置日志。
- 启动缺 DLL：使用 `build_tools/start_cad.bat`，不要直接从其他 CAD 安装目录启动。
- 测试失败：查看构建输出目录的 `Testing/Temporary/LastTest.log`。
- OCCT 配置异常：确认 CMake 输出的 `OpenCASCADE_DIR` 位于当前 vcpkg 安装目录。
