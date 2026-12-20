#requires -Version 7.0
<#
.SYNOPSIS
    将许可范围内的 Windows x64 动态版 SDK 原地登记为 zhpkg。仅写入路径、版本与校验记录。
.DESCRIPTION
    路径相对于 SdkRoot。根据实际随包示例指定 include 路径、导入库和主数据库 DLL。
    不自动扫描其他磁盘，不接收密钥，也不复制 ODA 的头文件或运行库。
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SdkRoot,
    [Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9._+-]+$')][string]$Version,
    [Parameter(Mandatory)][ValidateSet('Debug','Release')][string]$Configuration,
    [Parameter(Mandatory)][string[]]$IncludeDirectory,
    [Parameter(Mandatory)][string[]]$Library,
    [Parameter(Mandatory)][string]$DatabaseDll,
    [string[]]$AdditionalRuntime = @(),
    [string]$ZhpkgRoot = (Join-Path $PSScriptRoot '../../3rd/zhpkg'),
    [switch]$Trial,
    [switch]$Replace
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = (Get-Item -LiteralPath $SdkRoot).FullName
$triplet = 'x64-windows-md-zh'
$package = Join-Path $ZhpkgRoot "$triplet/oda-drawings/share/OdaDrawings"
$descriptor = Join-Path $package "$Configuration.json"
if ((Test-Path -LiteralPath $descriptor) -and !$Replace) {
    throw "Package already registered: $descriptor. Review the version before using -Replace."
}

function Resolve-SdkEntry([string]$RelativePath, [string]$Type) {
    if ([string]::IsNullOrWhiteSpace($RelativePath) -or [IO.Path]::IsPathRooted($RelativePath)) {
        throw "Expected a path relative to SdkRoot: $RelativePath"
    }
    $path = [IO.Path]::GetFullPath($RelativePath, $root)
    $relative = [IO.Path]::GetRelativePath($root, $path)
    if ($relative -match '^\.\.([\\/]|$)' -or $path -match '[;`$]') {
        throw "Invalid SDK path: $RelativePath"
    }
    if (!(Test-Path -LiteralPath $path -PathType $Type)) { throw "Missing SDK entry: $path" }
    return $path.Replace('\','/')
}

function Get-SdkFileInfo([string]$Path) {
    if ((Get-Item -LiteralPath $Path).Length -eq 0) { throw "Empty SDK file: $Path" }
    return [ordered]@{ path = $Path; sha256 = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant() }
}

function Assert-Amd64Dll([string]$Path) {
    # 只读 PE 文件头。登记阶段不加载未知 DLL，也不会触发其初始化或授权流程。
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($Path))
    try {
        if ($reader.ReadUInt16() -ne 0x5A4D) { throw "Missing MZ header: $Path" }
        $reader.BaseStream.Position = 0x3c
        $reader.BaseStream.Position = $reader.ReadUInt32()
        if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne 0x8664) {
            throw "Expected an AMD64 PE image: $Path"
        }
        $reader.BaseStream.Position += 16
        if (($reader.ReadUInt16() -band 0x2000) -eq 0) { throw "Expected a DLL: $Path" }
    } finally { $reader.Dispose() }
}

$includes = @(foreach ($entry in $IncludeDirectory) { Resolve-SdkEntry $entry 'Container' })
$headers = @(foreach ($name in 'OdaCommon.h', 'DbDatabase.h') {
    $matchesFound = @($includes | ForEach-Object { "$_/$name" } | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf })
    if ($matchesFound.Count -ne 1) { throw "Expected exactly one $name in the specified include directories" }
    Get-SdkFileInfo $matchesFound[0]
})
$imports = @(foreach ($entry in $Library) {
    if ([IO.Path]::GetExtension($entry) -ne '.lib') { throw "Expected import library: $entry" }
    Get-SdkFileInfo (Resolve-SdkEntry $entry 'Leaf')
})
if ($imports.Count -eq 0) { throw 'No import libraries supplied' }
$dll = Resolve-SdkEntry $DatabaseDll 'Leaf'
if ([IO.Path]::GetExtension($dll) -ne '.dll') { throw "Expected .dll: $dll" }
Assert-Amd64Dll $dll
# 第一项始终是承载数据库入口的 DLL，其他项为本配置需要的同目录模块。
$runtime = @(
    Get-SdkFileInfo $dll
    foreach ($entry in $AdditionalRuntime) {
        $module = Resolve-SdkEntry $entry 'Leaf'
        if ([IO.Path]::GetDirectoryName($module) -ne [IO.Path]::GetDirectoryName($dll)) {
            throw "Runtime must be beside the database module: $module"
        }
        Assert-Amd64Dll $module
        Get-SdkFileInfo $module
    }
)
if ($Trial) {
    # 官方激活器可能将授权运行库保留在 ODAToolkit 的上级目录。只接受官方签名，不复制文件。
    $support = Join-Path (Split-Path -Parent $dll) 'OdTrial.dll'
    if (!(Test-Path -LiteralPath $support)) { $support = Join-Path (Split-Path -Parent $root) 'OdTrial.dll' }
    $signature = Get-AuthenticodeSignature -LiteralPath $support
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch 'CN=Open Design Alliance(,|$)') {
        throw "Invalid ODA trial support DLL signature: $support"
    }
    Assert-Amd64Dll $support
    $runtime += Get-SdkFileInfo ([IO.Path]::GetFullPath($support).Replace('\','/'))
}
$manifest = [ordered]@{
    schema = 1
    triplet = $triplet
    configuration = $Configuration
    version = $Version
    trial = $Trial.IsPresent
    includes = $includes
    headers = $headers
    libraries = $imports
    runtime = $runtime
}
# 所有检查通过后才更新登记。先写同目录临时文件，避免失败时留下半份清单。
[IO.Directory]::CreateDirectory($package) | Out-Null
$temp = Join-Path $package ([IO.Path]::GetRandomFileName())
try {
    $manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $temp -Encoding utf8NoBOM
    Copy-Item -LiteralPath "$PSScriptRoot/OdaDrawingsConfig.cmake" -Destination $package -Force
    [IO.File]::Move($temp, $descriptor, $Replace.IsPresent)
} finally {
    if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp }
}
Write-Output "Registered $descriptor. Compilation, licensing and DWG I/O still need independent checks."
