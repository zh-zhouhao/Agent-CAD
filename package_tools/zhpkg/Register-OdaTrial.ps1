#requires -Version 7.0
<#
.SYNOPSIS
    登记由官方激活器安装的 Drawings C++ 试用版。SdkRoot 下直接包含 Kernel 和 Drawing。
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SdkRoot,
    [string]$ZhpkgRoot = (Join-Path $PSScriptRoot '../../3rd/zhpkg'),
    [switch]$Replace
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$platform = 'vc16_amd64dll'
$bin = "exe/$platform"
# 同一安装树里若有多套 ABI，拒绝按时间戳猜测版本，避免误配头文件和 DLL。
$database = @(Get-ChildItem -LiteralPath (Join-Path $SdkRoot $bin) -File -Filter 'TD_DbCore_*.dll')
if ($database.Count -ne 1 -or $database[0].Name -notmatch '^TD_DbCore_(\d+\.\d+)_16\.dll$') {
    throw "Expected exactly one TD_DbCore_<version>_16.dll in $bin"
}
$version = $Matches[1]
$modules = @(
    foreach ($component in 'Root','Db','DbRoot','Ge','Gi','Gs','Alloc') {
        "$bin/TD_$($component)_$($version)_16.dll"
    }
    "$bin/TD_Zlib.dll"
    "$bin/TD_DbIO_$($version)_16.tx"
    "$bin/TD_DbEntities_$($version)_16.tx"
    "$bin/TD_DynBlocks_$($version)_16.tx"
    "$bin/RecomputeDimBlock_$($version)_16.tx"
    "$bin/TD_FtFontEngine_$($version)_16.tx"
    "$bin/OdCurveFunctions_$($version)_16.tx"
    "$bin/ExEntityIntersection_$($version)_16.tx"
    "$bin/WinBitmap_$($version)_16.txv"
)

$names = 'ExamplesCommon','DrawingsExamplesCommon','Key','Alloc','Db','Root','DbRoot','DbCore','Ge','Gi','Gs','DbEntities','DynBlocks'
$opts = @{
    SdkRoot = $SdkRoot
    ZhpkgRoot = $ZhpkgRoot
    Configuration = 'Release'
    Trial = $true
    Version = "$version-trial"
    IncludeDirectory = @(
        'KernelBase/Extensions','KernelBase/Include','Kernel/Extensions/ExServices',
        'Kernel/Include','Drawing/Extensions/ExServices','Drawing/Include','ThirdParty/activation'
    )
    Library = @($names | ForEach-Object { "lib/$platform/TD_$_.lib" })
    AdditionalRuntime = $modules
    DatabaseDll = "$bin/$($database[0].Name)"
}
& "$PSScriptRoot/Register-OdaDrawings.ps1" @opts -Replace:$Replace
