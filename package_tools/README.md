# Agent-CAD 依赖管理

## 1　配置工程

根目录的构建脚本使用 [vcpkg 清单](vcpkg.json)、[工具链初始化](../coding/cmake/init_vcpkg.cmake)和 `vcpkg-overlay` 子模块。`main-occt` 通过 `occt-prebuilt` 取得 OCCT 7.9.1。切换分支后，先在仓库根目录同步子模块，再配置预设。

```powershell
git submodule update --init --recursive
.\build_tools\cmake_configure.bat vs2022-x64-release
.\build_tools\cmake_build.bat vs2022-x64-release
.\build_tools\cmake_test.bat vs2022-x64-release
.\build_tools\Start-Cad.ps1 -Arguments @('--check-startup')
```

调试版使用 `vs2022-x64-debug` 和 `Start-Cad.ps1 -Configuration Debug`。CMake 输出的 `Agent-CAD kernel` 应指向目标 triplet 的 `share/occt-prebuilt`。已打开的程序可能占用 DLL，更新包版本前请先保存并退出。

## 2　下载与离线缓存

优先复用 vcpkg 二进制缓存。需要重新打包时，端口先检查 `3rd/vcpkg/vcpkg_downloads`，缺失的文件由 vcpkg 下载。若构建机无法联网，可从可信开发机复制下表中的四个文件到该目录，保留文件名和原始字节。其余依赖、工具和子模块也需事先缓存。

| 本机缓存文件 | 上游来源 |
| --- | --- |
| `occt-prebuilt-7.9.1-sdk.zip` | [OCCT SDK 和调试库](https://github.com/Open-Cascade-SAS/OCCT/releases/download/V7_9_1/occt_vc14-64-with-debug.zip) |
| `occt-prebuilt-7.9.1-deps.zip` | [配套第三方运行库](https://github.com/Open-Cascade-SAS/OCCT/releases/download/V7_9_1/3rdparty-vc14-64.zip) |
| `occt-prebuilt-openvr-1.14.15-LICENSE` | [OpenVR 许可](https://raw.githubusercontent.com/ValveSoftware/openvr/v1.14.15/LICENSE) |
| `occt-prebuilt-freetype-2.13.3-FTL.txt` | [FreeType 许可](https://raw.githubusercontent.com/freetype/freetype/VER-2-13-3/docs/FTL.TXT) |

端口在 `vcpkg-overlay/ports/occt-prebuilt/portfile.cmake` 中固定 SHA-512。校验失败时请重新获取原文件，尤其注意下载中断和文本换行转换。不要修改哈希来接受未知文件。两份 ZIP 直接交给端口解压。

## 3　运行库与排查

安装前缀为 `3rd/vcpkg/vcpkg_installed-x64-windows-md-zh-occt/x64-windows-md-zh`。两个配置共用安装树，实际链接由 CMake 导入目标选择。

| 前缀内路径 | 内容 |
| --- | --- |
| `include/occt-prebuilt` | OCCT 头文件 |
| `bin`、`lib` | Release 与 RelWithDebInfo 对应的 DLL 和导入库 |
| `debug/bin`、`debug/lib` | Debug 对应的 DLL 和导入库 |
| `tools/occt-prebuilt` | 两个配置共用的 9 个第三方 DLL |
| `share/occt-prebuilt` | CMake 配置、许可文件、STEP 与消息资源 |

[启动脚本](../build_tools/Start-Cad.ps1)、VS Code 调试配置、Visual Studio 和 CTest 均将当前配置的 `bin` 排在配套运行库目录之前，避免替换 Qt 使用的 FreeType。单独复制 `Agent-CAD.exe` 无法带齐 Qt、Python 和几何内核依赖。

如遇端口找不到，检查 `git submodule status` 是否与主仓库锁定的提交一致。更新端口时，在 overlay 的 `agent-cad` 分支完成独立测试并推送，再在主工程提交子模块引用。独立 STEP 测试见子模块的 `tests/occt-prebuilt`。完整环境要求见[根目录构建指南](../README.md#build)。
