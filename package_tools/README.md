# Agent-CAD 构建与依赖维护

本页适用于 `main-occt`。开发环境见[根 README](../README.md#build)。下列命令从仓库根目录在 PowerShell 7 中执行。

## 1　首次构建与日常开发

```powershell
git submodule update --init --recursive
.\build_tools\cmake_configure.bat
.\build_tools\cmake_build.bat
.\build_tools\cmake_test.bat
.\build_tools\Start-Cad.ps1 -Arguments @('--check-startup')
```

脚本默认使用 `vs2022-x64-release`。启动自检返回 0 后，双击 [start_cad.bat](../build_tools/start_cad.bat)。平时修改源码后执行构建和测试即可。更新子模块、依赖清单或预设后重新配置。替换 DLL 前先保存图纸并退出正在运行的宿主。

**调试**可用 VS Code 的 F5，确保编辑器的 `PATH` 可找到 `python313.dll`。命令行完整构建和测试 Debug 时，指定 Debug 预设即可。

```powershell
$preset = 'vs2022-x64-debug'
.\build_tools\cmake_configure.bat $preset
.\build_tools\cmake_build.bat $preset
.\build_tools\cmake_test.bat $preset
.\build_tools\Start-Cad.ps1 -Configuration Debug
```

## 2　依赖从哪里来

| 位置 | 作用 |
| --- | --- |
| [vcpkg.json](vcpkg.json) | 声明依赖和 `builtin-baseline`。当前基线解析到 `opencascade` 7.9.1，启用默认特性 |
| `vcpkg` 子模块 | 提供工具链及内置端口。工作目录中 `ports/opencascade` 的版本可能高于清单实际使用的版本 |
| `vcpkg-overlay` 子模块 | 维护 `x64-windows-md-zh`、Qt 5 停靠库、`pybind11-headers`。宿主链接本机 CPython 3.13 |
| [init_vcpkg.cmake](../coding/cmake/init_vcpkg.cmake) | 初始化工具链、清单、缓存目录和 overlay。第一次配置自动引导 vcpkg |
| [occt/CMakeLists.txt](../coding/occt/CMakeLists.txt) | 仅在 `cad_occt` 内部链接建模、消隐、网格和 STEP 组件 |

**无需手动下载安装 OCCT。** 配置时 vcpkg 优先还原匹配的二进制缓存，未命中时下载、校验并构建 Debug 和 Release 库。首次安装会编译数千个文件。内存紧张时，可在配置前设置 `$env:VCPKG_MAX_CONCURRENCY = '4'`。

## 3　升级和排查

- **升级 OCCT**　检查待升级基线下的端口版本及依赖，按需更新 vcpkg 子模块和 `builtin-baseline`。基线同时影响其他内置端口，提交前检查安装计划，验证两种配置、实体编辑、STEP 往返及 Python 回放。
- **维护 overlay**　在子模块的 `agent-cad` 分支修改自定义端口，验证并推送后，在主仓库提交子模块引用。日常构建用工程锁定的提交，无需跟踪分支最新版本。
- **找不到依赖**　用 `git submodule status` 核对版本和 SSH 访问权限。下载缓存位于 `3rd/vcpkg/vcpkg_downloads`，编译日志位于 `3rd/vcpkg/vcpkg_buildtrees/opencascade`。校验失败时核对网络与原始归档。
- **启动缺库**　配置输出的 `Agent-CAD kernel` 应指向 `share/opencascade`。依赖安装在 `3rd/vcpkg/vcpkg_installed-x64-windows-md-zh-occt/x64-windows-md-zh`。启动脚本按配置使用 `bin` 或 `debug/bin`，并读取输出目录的 `python-home.txt`。
- **测试失败**　查看 `build/x64-windows-md-zh/out/<预设名>/Testing/Temporary/LastTest.log`。构建产物、下载缓存和本机配置都留在本地。
