#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Script,
    [Parameter(Mandatory)][string]$WorkDir,
    [Parameter(Mandatory)][string]$Dll
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Assert-Rejected([scriptblock]$Operation, [string]$Expected) {
    try { & $Operation } catch {
        if ($_.Exception.Message -notmatch $Expected) { throw }
        return
    }
    throw "Expected rejection: $Expected"
}

# 只测试包登记与路径检查。这里的文件不参与任何 CAD 编译或 SDK 验收。
$WorkDir = Join-Path $WorkDir ([guid]::NewGuid().ToString('N'))
$root = Join-Path $WorkDir '登记测试 包'
$pkg = Join-Path $WorkDir 'packages'
[IO.Directory]::CreateDirectory($root) | Out-Null
$dest = Join-Path $pkg 'x64-windows-md-zh/oda-drawings/share/OdaDrawings'
$profile = Join-Path $dest 'Release.json'
# 每次运行用独立工作路径，保留失败时的诊断材料。
$opts = @{
    SdkRoot = $root
    Version = '0.0-test'
    Configuration = 'Release'
    IncludeDirectory = @('.')
    Library = @('import.lib')
    DatabaseDll = 'image.dll'
    ZhpkgRoot = $pkg
}
Assert-Rejected { & $Script @opts } 'OdaCommon'
Set-Content -LiteralPath "$root/OdaCommon.h" -Value 'test'
Set-Content -LiteralPath "$root/DbDatabase.h" -Value 'test'
Assert-Rejected { & $Script @opts } 'import.lib'
Set-Content -LiteralPath "$root/import.lib" -Value 'test'
Set-Content -LiteralPath "$root/image.dll" -Value 'invalid'
Assert-Rejected { & $Script @opts } 'MZ header'
$opts.Library = @('../outside.lib')
Assert-Rejected { & $Script @opts } 'Invalid SDK path'
if (Test-Path $profile) { throw 'An invalid registration left a package' }

$opts.Library = @('import.lib')
# 使用测试依赖的真实 x64 PE 文件覆盖正向分支，不加载它。
Copy-Item -LiteralPath $Dll -Destination "$root/image.dll" -Force
$opts.AdditionalRuntime = @('render.txv')
Assert-Rejected { & $Script @opts } 'render.txv'
Copy-Item -LiteralPath $Dll -Destination "$root/render.txv" -Force
& $Script @opts
$before = (Get-FileHash -LiteralPath $profile).Hash
Assert-Rejected { & $Script @opts } 'already registered'
$opts.DatabaseDll = 'absent.dll'
Assert-Rejected { & $Script @opts -Replace } 'absent.dll'
if ((Get-FileHash -LiteralPath $profile).Hash -ne $before) { throw 'Failure damaged prior registration' }

function Invoke-PackageCheck([string]$Config, [string]$ExpectedFailure = '') {
    $report = & cmake -S $PSScriptRoot -B "$WorkDir/check" "-DPackagePath=$dest" "-DMode=$Config" 2>&1
    if ($ExpectedFailure) {
        if (!$LASTEXITCODE -or ($report -join ' ') -notmatch $ExpectedFailure) { throw ($report -join [Environment]::NewLine) }
    } elseif ($LASTEXITCODE) { throw ($report -join [Environment]::NewLine) }
}
Invoke-PackageCheck 'Release'
Invoke-PackageCheck 'Debug' 'not registered'
Add-Content -LiteralPath "$root/render.txv" -Value 'modified'
Invoke-PackageCheck 'Release' 'changed since registration'
Copy-Item -LiteralPath $Dll -Destination "$root/render.txv" -Force
Add-Content -LiteralPath "$root/import.lib" -Value 'modified'
Invoke-PackageCheck 'Release' 'changed since registration'
Write-Output 'Registration, isolation and integrity checks passed.'
