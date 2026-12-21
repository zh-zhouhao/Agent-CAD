#requires -Version 7.0
# 当前进程临时使用与构建一致的 OCCT、Qt 和 Python，避免从其他 CAD 安装目录误加载同名 DLL。
[CmdletBinding()]
param(
    [string[]]$Arguments = @(),
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release'
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = (Get-Item "$PSScriptRoot/..").FullName
$triplet = 'x64-windows-md-zh'
$preset = 'vs2022-x64-' + $Configuration.ToLowerInvariant()
$deps = "$root/3rd/vcpkg/vcpkg_installed-$triplet-occt/$triplet"
# 两个配置共用 OCCT 配套库，优先使用当前配置 bin 中的 Qt 及其依赖。
$runtime = "$deps/tools/occt-prebuilt"
if ($Configuration -eq 'Debug') { $deps = "$deps/debug" }
$bin = "$root/build/$triplet/out/$preset/bin/$Configuration"
$exe = "$bin/Agent-CAD.exe"
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "请先构建 $preset" }
$python = (Get-Content -LiteralPath "$bin/python-home.txt" -Raw).Trim()
if (!(Test-Path -LiteralPath "$python/python313.dll" -PathType Leaf)) { throw "缺少 CPython 3.13 运行库，请检查安装或重新配置工程" }
foreach ($dll in @("$deps/bin/TKernel.dll", "$deps/bin/TKDESTEP.dll", "$runtime/tbb12.dll", "$runtime/jemalloc.dll")) {
    if (!(Test-Path -LiteralPath $dll -PathType Leaf)) { throw "缺少 occt-prebuilt 运行库，请重新配置工程 $dll" }
}
$oldPath = $env:Path
$oldPlugins = $env:QT_PLUGIN_PATH
try {
    $env:Path = "$deps/bin;$runtime;$python;$oldPath"
    $env:QT_PLUGIN_PATH = "$deps/plugins"
    & $exe @Arguments | Out-Host
    $result = $LASTEXITCODE
} finally {
    $env:Path = $oldPath
    $env:QT_PLUGIN_PATH = $oldPlugins
}
exit $result
