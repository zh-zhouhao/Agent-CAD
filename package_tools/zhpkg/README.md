# Open CASCADE 依赖管理

## 1　安装本机开发包

Agent-CAD 使用单一几何内核，可通过 vcpkg 的 `opencascade` 端口安装。如果希望跳过本地源码编译，在[官方 V7_9_1 发布页](https://github.com/Open-Cascade-SAS/OCCT/releases/tag/V7_9_1)取得 `occt_vc14-64-with-debug.zip` 和 `3rdparty-vc14-64.zip`，从仓库根目录执行以下命令。

```powershell
.\package_tools\zhpkg\Install-Occt.ps1 -SdkArchive C:\SDK\occt_vc14-64-with-debug.zip -DependenciesArchive C:\SDK\3rdparty-vc14-64.zip
.\build_tools\cmake_configure.bat vs2022-x64-release
```

脚本只接受两份固定版本、SHA-512 匹配的官方归档，完整解压后将开发包发布到 `3rd/zhpkg/x64-windows-md-zh/occt-7.9.1`。第三方运行库仅放入 SDK 的 `bin` 和 `bind` 目录，保留原始组件和随附许可。Qt、停靠库和其他依赖继续由 vcpkg 管理。脚本拒绝覆盖已有目录。可在配置时显式使用 `-DAGENT_OCCT_PROVIDER=VCPKG` 切回源码包。

## 2　从仓库根目录选择包来源

| `AGENT_OCCT_PROVIDER` | CMake 行为 |
| --- | --- |
| `AUTO` | 优先加载本机 `occt-7.9.1/cmake/OpenCASCADEConfig.cmake`，否则启用清单中的 `occt` feature |
| `ZHPKG` | 只从 `3rd/zhpkg/<triplet>/occt-7.9.1` 加载，缺失时配置失败 |
| `VCPKG` | 从[固定基线](../vcpkg.json)构建 `opencascade`，通过目标 triplet 下的 `share/opencascade` 加载 |

三项都生成 `Agent-CAD::Occt`。常规开发使用 `AUTO`。若要明确切换来源，在 PowerShell 中执行以下命令，把 `ZHPKG` 换成需要的值。

```powershell
Push-Location coding
try {
    cmake --fresh --preset vs2022-x64-release -DAGENT_OCCT_PROVIDER=ZHPKG
    if ($LASTEXITCODE) { throw "配置失败" }
    cmake --build --preset vs2022-x64-release
    if ($LASTEXITCODE) { throw "构建失败" }
    ctest --preset vs2022-x64-release
} finally {
    Pop-Location
}
```

## 3　定位构建和运行问题

- 先按[构建指南](../../README.md#dependencies)初始化 vcpkg 和 overlay 两个子模块。主清单声明依赖，`package_tools/vcpkg-overlay/ports` 统一管理自定义端口，包括 `pybind11-headers` 和 Qt 5 停靠库。
- 安装目录为 `3rd/vcpkg/vcpkg_installed-x64-windows-md-zh-occt`。下载和二进制缓存可复用。两个配置共用安装目录，建议统一包来源，切换时依次重新配置和构建。
- CMake 配置输出的 `Agent-CAD kernel` 指明实际包路径。构建目录中的 `bin/<配置>/kernel-home.txt` 指向对应的运行库目录。正式版和调试版请分别用 `Start-Cad.ps1 -Configuration Release` 与 `Start-Cad.ps1 -Configuration Debug` 启动。
- `3rd` 只存放本机依赖。更新时核对归档来源、哈希、依赖及许可，并同步调整安装脚本、CMake 和调试启动配置。
