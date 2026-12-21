#requires -Version 7.0
param([Parameter(Mandatory)][string]$Tool, [Parameter(Mandatory)][string]$WorkDir)
$ErrorActionPreference = 'Stop'
$path = Join-Path $WorkDir "测试 样图-$([guid]::NewGuid()).agcad"
try {
    # 人造的文件字节仅用于验证命令行输出，不宣称存在合法 工程模型。
    [IO.File]::WriteAllBytes($path, [Text.Encoding]::ASCII.GetBytes('AGCAD1-fixture'))
    $expected = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    $json = & $Tool $path
    $record = $json | ConvertFrom-Json
    if ($LASTEXITCODE -ne 0 -or $record.sha256 -ne $expected -or $record.bytes -ne 14 -or
        $record.signature -ne 'AGCAD1' -or $json.Contains($path)) { throw "Bad output: $json" }
    $match = & $Tool --expect $expected $path | ConvertFrom-Json
    if ($LASTEXITCODE -ne 0 -or !$match.matches) { throw 'Expected a digest match' }
    Add-Content -LiteralPath $path -Value 'x'
    $changed = & $Tool --expect $expected $path | ConvertFrom-Json
    if ($LASTEXITCODE -ne 4 -or $changed.matches) { throw 'Undetected change' }
    $invalid = & $Tool --expect wrong $path | ConvertFrom-Json
    if ($LASTEXITCODE -ne 2 -or $invalid.error -ne 'invalid_arguments') { throw 'Invalid digest was accepted' }
} finally {
    if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
}
$missing = & $Tool $path | ConvertFrom-Json
if ($LASTEXITCODE -ne 3 -or $missing.error -ne 'not_found') { throw 'File error was not reported' }
exit 0
