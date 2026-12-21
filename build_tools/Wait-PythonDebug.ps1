# 等待嵌入式 CPython 的 debugpy 监听端口，供 VS Code compound 调试使用。
[CmdletBinding()]
param(
    [int]$Port = 5678,
    [int]$TimeoutSeconds = 180
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$deadline = [DateTime]::UtcNow.AddSeconds($TimeoutSeconds)

while ([DateTime]::UtcNow -lt $deadline) {
    $client = [System.Net.Sockets.TcpClient]::new()
    try {
        $connect = $client.ConnectAsync('127.0.0.1', $Port)
        if ($connect.Wait(250) -and $client.Connected) {
            exit 0
        }
    }
    catch {
    }
    finally {
        $client.Dispose()
    }
    Start-Sleep -Milliseconds 100
}

throw "等待 Python 调试端口超时：127.0.0.1:$Port"
