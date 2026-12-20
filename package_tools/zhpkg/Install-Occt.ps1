#requires -Version 7.0
# 安装官方 7.9.1 Windows x64 Debug + Release 开发包。输入是原始发布归档，不使用系统 OpenCASCADE_DIR。
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SdkArchive,
    [Parameter(Mandatory)][string]$DependenciesArchive
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = (Get-Item "$PSScriptRoot/../..").FullName
$prefix = Join-Path $root '3rd/zhpkg/x64-windows-md-zh'
$dest = Join-Path $prefix 'occt-7.9.1'
if (Test-Path -LiteralPath $dest) { throw "安装目录已存在，未覆盖 $dest" }

function Confirm-OcctArchive([string]$File, [string]$Sha512) {
    $hash = Get-FileHash -LiteralPath $File -Algorithm SHA512
    if ($hash.Hash -ne $Sha512) { throw "归档与官方 V7_9_1 发布包的固定摘要不符 $File" }
    return $hash.Path
}

$sdk = Confirm-OcctArchive $SdkArchive '0aee8d7bf11f4023cc065abd80c508a72105160d6b6fa386b4cdcd0f7637d94ccc36a207432929a5f36c93f4c447d6b1b7e752aa96f1c3921219c339ecc0843b'
$dependencies = Confirm-OcctArchive $DependenciesArchive 'd4cab1679d244ec2c4fae789b9b2fa495480b9115daa1a8da3b956e370249b25e2e6e319f9e6b707b5c808a7ad8e313d3f94f8d42a2d94b1ba88a44df3bc9cd0'
$stage = Join-Path $prefix ('.install-' + [guid]::NewGuid().ToString('N'))
[IO.Directory]::CreateDirectory($stage) | Out-Null
[IO.Compression.ZipFile]::ExtractToDirectory($sdk, $stage)
[IO.Compression.ZipFile]::ExtractToDirectory($dependencies, $stage)
$kit = Join-Path $stage 'occt_vc14-64-with-debug'
$third = Join-Path $stage '3rdparty-vc14-64'
# 只引入 TKDESTEP 及其依赖实际需要的 DLL。不要把开发包自带的 Qt 加入搜索路径。
$libs = @('ffmpeg-3.3.4-64/bin/avcodec-57.dll','ffmpeg-3.3.4-64/bin/avformat-57.dll',
    'ffmpeg-3.3.4-64/bin/avutil-55.dll','ffmpeg-3.3.4-64/bin/swscale-4.dll',
    'freeimage-3.18.0-x64/bin/FreeImage.dll','freetype-2.13.3-x64/bin/freetype.dll',
    'jemalloc-vc14-64/bin/jemalloc.dll','openvr-1.14.15-64/bin/win64/openvr_api.dll','tbb-2021.13.0-x64/bin/tbb12.dll')
foreach ($bin in @('bin','bind')) {
    $runtime = Join-Path $kit "win64/vc14/$bin"
    foreach ($lib in $libs) { Copy-Item -LiteralPath (Join-Path $third $lib) -Destination $runtime }
}
# 保留依赖包的许可证及组件信息。完整解压、校验通过后一次发布，避免半成品被 CMake 识别。
[IO.Directory]::Move($third, (Join-Path $kit 'thirdparty'))
[IO.Directory]::Move($kit,$dest)
[IO.Directory]::Delete($stage,$false)
Write-Host "已安装 OCCT 7.9.1 到 $dest"
