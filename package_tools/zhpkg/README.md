# 以 zhpkg 登记 ODA Drawings

## 取得可用开发包

从 [ODA 官方试用入口](https://www.opendesign.com/free-trial) 申请或使用企业获准的会员下载渠道。申请人需自行核对有效期、使用设备、用途、调试和分发限制。只在获准的安装位置使用 SDK。评估环境不生成发布包。

本项目选择 Windows x64 动态库模式。需按实际包的开发说明确认与 MSVC v143、动态 CRT 的兼容性。先清点头文件目录、导入库、数据库 DLL、其余依赖模块、示例和激活方式。如果只有查看器或运行时文件，应向 ODA 确认 C++ 开发文件的获取途径。

## 为什么采用本地登记

保留 ZhFramework 的 `<zhpkg>/<triplet>/<包名>` 层次和 CMake Config 包发现方式。为减少复制和误分发，私有 SDK 文件原地保留。脚本只在下列目录生成本项目的查找配置和本机元数据。

```text
3rd/zhpkg/x64-windows-md-zh/oda-drawings/
└── share/OdaDrawings/
    ├── OdaDrawingsConfig.cmake
    ├── Release.json
    └── Debug.json       仅有匹配的调试包时登记
```

每份元数据包含包版本、配置、目录、两个入口头文件、指定的导入库及主 DLL 的路径与校验值。它只校验登记范围内的文件，不能证明供应商身份、许可证状态或其他动态模块完整性。首次接收时另行记录官方来源与压缩包校验值。不得将本机元数据、SDK、激活文件或密钥提交到 Git。

## 操作步骤

以下为 PowerShell 7 参数模板。角括号内名称必须根据实际下载内容及相应版本的示例工程替换。所有文件路径均相对于 `SdkRoot`，允许多个头文件目录和导入库。

```powershell
$params = @{
    SdkRoot          = '<获准使用的 SDK 根路径>'
    Version          = '<SDK版本>'
    Configuration    = 'Release'
    IncludeDirectory = @('<包含 OdaCommon.h 的目录>', '<包含 DbDatabase.h 的目录>')
    Library          = @('<数据库导入库相对路径.lib>', '<其他所需导入库相对路径.lib>')
    DatabaseDll      = '<提供数据库符号的 DLL 相对路径.dll>'
}
.\package_tools\zhpkg\Register-OdaDrawings.ps1 @params
.\build_tools\cmake_configure.bat vs2022-x64-oda-release
.\build_tools\cmake_build.bat vs2022-x64-oda-release
.\build_tools\cmake_test.bat vs2022-x64-oda-release
```

若多个头文件在同一目录，仅列出该目录一次。升级时核实变化，再使用 `-Replace` 更新已有登记并重新配置。脚本先校验再替换清单。目标 `ODA::Drawings` 只向真实 SDK 使用方提供头文件和链接依赖。调试与 CTest 使用登记的运行目录，避免将整个 SDK 拷入输出目录。

## 验证口径

- `Packaging.OdaRegistration` 使用隔离的测试文件验证包管理机制。`LoadedModule` 用 Windows 系统 DLL 验证路径识别。两者不依赖 ODA。
- `OdaSdk.LinkAndLoad` 只在 SDK 预设中出现。候选探针使用 `OdaCommon.h`、`DbDatabase.h` 与 `OdDbDatabase::desc`，检查编译、链接和主 DLL 的文件身份。具体符号、预处理宏和依赖要按实包验证。探针不初始化数据库。
- 通过该检查后，仍需按开发包规定完成授权和初始化、DWG 读取与遍历、创建图层和实体、另存副本、关闭重开、视图验证及兼容性记录。
