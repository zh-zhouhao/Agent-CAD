#requires -Version 7.0
<#
.SYNOPSIS
    在当前机器已登记的 SDK 环境内启动 Release 目标。进程退出时还原搜索路径。
#>
[CmdletBinding()]
param(
    [ValidateSet('oda_sdk_probe','Agent-ODA','oda_integration_tests')]
    [string]$Target = 'Agent-ODA',
    [string[]]$Arguments = @()
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = (Get-Item "$PSScriptRoot/..").FullName
$triplet = 'x64-windows-md-zh'
$package = "$root/3rd/zhpkg/$triplet/oda-drawings/share/OdaDrawings/Release.json"
$manifest = Get-Content -LiteralPath $package -Raw | ConvertFrom-Json
if ($manifest.triplet -ne $triplet -or $manifest.configuration -ne 'Release' -or $manifest.schema -ne 1) {
    throw "Incompatible package descriptor: $package"
}
foreach ($entry in $manifest.runtime) {
    if (!(Test-Path -LiteralPath $entry.path -PathType Leaf) -or
        (Get-FileHash -LiteralPath $entry.path).Hash -ne $entry.sha256) {
        throw "Missing or changed ODA $($manifest.version) module: $($entry.path)"
    }
}
$database = $manifest.runtime[0].path
$oda = ($manifest.runtime | ForEach-Object { Split-Path -Parent $_.path } | Select-Object -Unique) -join ';'
$deps = "$root/3rd/vcpkg/vcpkg_installed-$triplet/$triplet"
$bin = "$root/build/$triplet/out/vs2022-x64-oda-release/bin/Release"
$exe = Join-Path $bin "$Target.exe"
if (!(Test-Path -LiteralPath $exe)) { throw "Build vs2022-x64-oda-release first: $exe" }
if ($Target -eq 'oda_sdk_probe') { $Arguments = @($database) }

$oldPath = $env:Path
$oldPlugins = $env:QT_PLUGIN_PATH
try {
    # 不修改全局 PATH，不把评估 DLL 复制到构建目录。
    $env:Path = "$deps/bin;$oda;$oldPath"
    # SDK 探针和数据库测试不创建工作区。桌面宿主必须使用构建时选定的 CPython。
    if ($Target -eq 'Agent-ODA') {
        $homeFile = "$bin/python-home.txt"
        if (!(Test-Path -LiteralPath $homeFile -PathType Leaf)) {
            throw "缺少 $homeFile，请重新配置并构建宿主。"
        }
        $homeDir = ([string](Get-Content -LiteralPath $homeFile -Raw)).Trim()
        if (!$homeDir -or !(Test-Path -LiteralPath "$homeDir/python313.dll" -PathType Leaf)) {
            throw "找不到构建时指定的 CPython 3.13 运行库 $homeDir/python313.dll，请检查安装或重新配置。"
        }
        $env:Path = "$homeDir;$env:Path"
    }
    $env:QT_PLUGIN_PATH = "$deps/plugins"
    # GUI 程序在交互式 PowerShell 中可能异步返回，管道保证 --check-startup 取到真实退出码。
    & $exe @Arguments | Out-Host
    $result = $LASTEXITCODE
} finally {
    $env:Path = $oldPath
    $env:QT_PLUGIN_PATH = $oldPlugins
}
exit $result
