# PythonOda

目标是用 ODA Drawings 构建独立桌面 CAD，再从同一文档和命令系统提供 Python 扩展。当前处于阶段 A，已实现本机依赖登记、运行库身份检查和样图文件保护。真实 ODA 链接、授权初始化、DWG 读写、桌面应用与 Python 扩展仍待验证或开发。

## 工程导航

| 路径 | 作用 |
| --- | --- |
| [coding](coding/CMakeLists.txt) | CMake 源目录，使用 VS2022、C++17、x64 与动态 CRT |
| [build_tools](build_tools) | 配置、构建与测试入口。失败时返回非零退出码 |
| [package_tools](package_tools/vcpkg.json) | vcpkg、overlay、清单与 [ODA 自管包说明](package_tools/zhpkg/README.md) |
| [coding/oda](coding/oda) | 真实 SDK 专用链接检查与 Windows 已加载模块的身份校验 |
| [coding/storage](coding/storage) | 原图共享只读保护、分块指纹与文件错误分类 |
| [tools/dwg_audit](tools/dwg_audit) | 生成与验证样图原件的 SHA-256 |
| `3rd/`、`build/` | 本机缓存、私有包元数据和构建输出，已排除出 Git |

保持 ZhFramework 的子模块版本、清单基线和 `x64-windows-md-zh` triplet。为满足单目录开发约束，`3rd` 和 `build` 位于本仓库中，独立于原项目。业务代码未从原项目移入。

## 第一次构建

在仓库根目录使用 PowerShell 7，安装有 VS2022 的 C++ 桌面工作负载、Windows SDK、Git、CMake 3.25 或更新版本。子模块首次初始化需要对应仓库的读取权限。已初始化的工作区可直接运行三个批处理文件。

```powershell
git submodule update --init --recursive
.\build_tools\cmake_configure.bat vs2022-x64-debug
.\build_tools\cmake_build.bat vs2022-x64-debug
.\build_tools\cmake_test.bat vs2022-x64-debug
```

预设定义见 [CMakePresets.json](coding/CMakePresets.json)。`debug`、`release`、`relwithdebinfo` 三种基础预设构建存储库、检查工具和测试，独立于 ODA 授权。`vs2022-x64-oda-release` 另外要求登记真实 SDK，缺包时配置失败。生成的解决方案位于 `build/x64-windows-md-zh/out/<预设名>/PythonOda.sln`。

CMake 配置时自动调用清单模式的 vcpkg。命中本机二进制缓存可减少编译时间。若被要求重建 Qt，请比对工具链、triplet、PowerShell 与 vcpkg 版本及 `vcpkg_abi_info.txt`，避免把旧安装树直接复制进新工程。

## 如何检查样图原件

优先用获准的样图副本进行测试。以下路径和文件名需指向本机准备的输入。另存时指定新的输出文件，不能覆盖原图。

```powershell
$tool = '.\build\x64-windows-md-zh\out\vs2022-x64-debug\bin\Debug\dwg_audit.exe'
$inputDrawing = '.\.local\fixtures\输入 A.dwg'
$record = & $tool $inputDrawing | ConvertFrom-Json
if ($LASTEXITCODE -ne 0) { throw $record.error }
# 在此期间由单独的 SDK 验证流程完成读取、修改和另存副本。
& $tool --expect $record.sha256 $inputDrawing
if ($LASTEXITCODE -ne 0) { throw '原件核对失败，请保留输入、输出和日志' }
```

工具返回 JSON，默认隐藏文件路径。退出码 0 表示字节指纹已取得或一致，2 表示参数错误，3 表示源文件检查失败，4 表示摘要不同，5 表示结果输出失败。文件头仅筛查 `AC` 后跟四位数字的候选文件，不能据此判定图纸有效或 SDK 支持。

`DrawingSource` 的只读保护持续至对象释放。独立命令行进程结束后保护随之释放。集成 ODA 时要在读写验证期间一直保留该对象，并验证 SDK 以兼容的共享读取方式打开原件。按实体重开核验几何、图层与空间方向是另一项工作。

## 交付检查

1. 包登记测试使用隔离的文件及 GoogleTest 的 PE 文件，覆盖包路径、文件完整性、配置隔离和失败恢复。模块身份测试只检查系统 DLL。两项均不计作 ODA 验收。
2. 存储与命令行测试使用专门构造的字节，覆盖并发、非法输入、中文路径、分块摘要与变更检测。
3. 获得开发包后先完成 SDK 专用预设和原生链接检查，再依据对应版本的官方示例实现初始化、DWG 创建、读取与副本重开。未验证的 SDK 接口不进入宿主公共头文件。
4. 开发时按功能提交，采用 `type(scope): 中文摘要`。正文说明设计理由与影响，提交前执行 `git diff --cached --check`。禁止提交 SDK 文件、账号、激活信息、客户图纸、构建缓存和本机绝对路径配置。
