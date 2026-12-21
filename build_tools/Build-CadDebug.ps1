#requires -Version 7.0
# F5 编译原生 Debug 桌面程序。OCCT 与宿主使用同一套 Debug 运行库。
[CmdletBinding()]
param([switch]$Configure)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = (Get-Item "$PSScriptRoot/..").FullName
$triplet = 'x64-windows-md-zh'

function Build-CadTarget([string]$Preset, [string]$Target) {
    $build = "$root/build/$triplet/out/$Preset"
    $stamp = "$build/CMakeFiles/generate.stamp"
    # CMake 生成的 ZERO_CHECK 跟踪源目录的构建脚本和依赖清单。预设变动需要显式重新配置。
    if ($Configure -or !(Test-Path -LiteralPath "$build/Agent-CAD.sln") -or !(Test-Path -LiteralPath $stamp) -or
        (Get-Item 'CMakePresets.json').LastWriteTimeUtc -gt (Get-Item -LiteralPath $stamp).LastWriteTimeUtc) {
        cmake --preset $Preset
        if ($LASTEXITCODE) { throw "CMake 配置失败 $Preset" }
    }
    cmake --build --preset $Preset --target $Target
    if ($LASTEXITCODE) { throw "构建失败 $Target" }
}

Push-Location "$root/coding"
try {
    Build-CadTarget 'vs2022-x64-debug' 'Agent-CAD'
}
finally {
    Pop-Location
}
