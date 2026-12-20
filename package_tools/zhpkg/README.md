# 本机 CAD 开发包

## Open CASCADE

默认桌面版可以使用 vcpkg 的 `opencascade`。如果希望跳过本地源码编译，在[官方 V7_9_1 发布页](https://github.com/Open-Cascade-SAS/OCCT/releases/tag/V7_9_1)取得 `occt_vc14-64-with-debug.zip` 和 `3rdparty-vc14-64.zip`，从仓库根目录执行以下命令。

```powershell
.\package_tools\zhpkg\Install-Occt.ps1 -SdkArchive C:\SDK\occt_vc14-64-with-debug.zip -DependenciesArchive C:\SDK\3rdparty-vc14-64.zip
.\build_tools\cmake_configure.bat vs2022-x64-release
```

脚本只接受两份固定版本、SHA-512 匹配的官方归档，完整解压后将开发包发布到 `3rd/zhpkg/x64-windows-md-zh/occt-7.9.1`。第三方运行库仅放入 SDK 的 `bin` 和 `bind` 目录，保留原始组件和随附许可。Qt、停靠库和其他依赖继续由 vcpkg 管理。脚本拒绝覆盖已有目录。可在配置时显式使用 `-DAGENT_OCCT_PROVIDER=VCPKG` 切回源码包。

## 可选 ODA Drawings 兼容版

### 官方试用包

仓库只管理适配代码和登记工具。由有权限的申请人使用官方激活器取得 C++ 包。不要将激活包、用户配置、含临时下载地址的日志、导入库或运行库加入 Git。SDK 始终留在原安装目录。

构建 CAD 宿主需要 x64 CPython 3.13 和对应开发文件。在仓库根目录用 PowerShell 7 运行下列命令。已有登记的机器只在换包或修改包配置后更新。

```powershell
$sdk = '.\3rd\oda-trial\activator\ODAToolkit'
.\package_tools\zhpkg\Register-OdaTrial.ps1 -SdkRoot $sdk
# 已有登记的机器确认版本后才加 -Replace
.\build_tools\cmake_configure.bat vs2022-x64-oda-release
.\build_tools\cmake_build.bat vs2022-x64-oda-release
.\build_tools\cmake_test.bat vs2022-x64-oda-release
.\build_tools\Start-Oda.ps1 -Target oda_sdk_probe
```

本机 `27.10` 安装树使用 `vc16_amd64dll`。脚本按唯一的 `TD_DbCore_<版本>_16.dll` 选择版本。该库导出 `OdDbDatabase::desc`。`TD_Db`、`TD_DbIO`、`TD_DbEntities`、`WinBitmap` 等模块也必须齐备。块类型检查需 `TD_DynBlocks`。尺寸重算和文字渲染需 `RecomputeDimBlock` 和 `TD_FtFontEngine`。偏移、修剪和预览另需 `OdCurveFunctions` 和 `ExEntityIntersection`。使用旧登记的开发机请在核对来源及版本后重新运行登记命令并附加 `-Replace`。`OdTrial.dll` 从官方运行目录或 `ODAToolkit` 的上级激活器目录发现，核对 x64 PE 和 Open Design Alliance 签名。

三维支持按同一版本登记可用的 `ModelerGeometry`、B-rep、空间索引和消隐模块。仅在同目录同时找到 `SpaModeler_<版本>_16.tx` 和 `SpaACIS.dll` 时登记这一对文件。通用开发包可用 `AdditionalRuntime` 指定它们。CMake 根据已校验的登记项选择建模器，优先尝试完整的 Spatial 组合，否则尝试 `ModelerGeometry`。更换组件后重新登记并配置构建。支持哪些实体运算和质量属性由实际 SDK 版本和授权决定，需运行[实体集成测试](../../docs/10_三维实体建模与Python接口.md)确认。

登记生成 `3rd/zhpkg/x64-windows-md-zh/oda-drawings/share/OdaDrawings/Release.json` 与同目录的 `OdaDrawingsConfig.cmake`。清单包含入口头、链接库和选定运行模块的路径及 SHA-256。CMake 配置时重算这些摘要，运行脚本重新检查运行模块。校验只覆盖清单内容。不能据此推断全部 SDK 文件完整、许可有效期或可分发权。

`ODA::Drawings` 限于 SDK 适配层、探针和测试夹具。试用版按实际官方工程传递 `_TOOLKIT_IN_DLL_` 和 `TEIGHA_TRIAL`，仅使用 Release。SDK 头文件需先包含 `OdaCommon.h`。开发机用命令行或 Ctrl+F5 运行，避免附加调试器。

### 其他获准的动态开发包

使用 [Register-OdaDrawings.ps1](Register-OdaDrawings.ps1) 的通用参数。按对应版本的示例工程核对目录和库，路径相对 `SdkRoot`。普通开发包不传 `-Trial`。调试包需单独登记，禁止把 Release 的文件当作 Debug 使用。

```powershell
$params = @{
    SdkRoot          = '<获准的开发包根目录>'
    Version          = '<版本>'
    Configuration    = 'Release'
    IncludeDirectory = @('<包含 OdaCommon.h 的目录>', '<包含 DbDatabase.h 的目录>', '<其他服务头目录>')
    Library          = @('<数据库导入库.lib>', '<其他依赖.lib>')
    DatabaseDll      = '<提供数据库导出符号的主 DLL>'
    AdditionalRuntime = @('<同目录运行模块>')
}
.\package_tools\zhpkg\Register-OdaDrawings.ps1 @params
```

### 验证分层

1. `Packaging.OdaRegistration` 使用隔离测试目录和 GoogleTest PE 文件，验证登记、配置隔离、模块缺失和内容变化。
2. `OdaSdk.LinkAndLoad` 用真实导出符号强制链接，比较加载的数据库 DLL 和登记文件的身份。
3. `OdaSdk.Integration` 验证真实初始化、数据库、几何、事务、三版 DWG、图形设备及文档级命令。
4. `Desktop.Workspace` 通过 Qt 控件测试，验证 Python 组件缺失和导入失败时停止启动，并从 CAD 命令行执行插件。`Desktop.Startup` 运行实际可执行文件的隐藏窗口自检。

当 SDK、编译器、驱动或许可状态变化时，需重新完成以上检查。
