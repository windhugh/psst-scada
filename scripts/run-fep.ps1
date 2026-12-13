$Root = Split-Path -Parent $PSScriptRoot
try { . "$PSScriptRoot\common.ps1" } catch { Write-Warning $_.Exception.Message }

if (-not (Test-Path "$Root\build\psst-fep.exe")) {
    throw "未找到 build\psst-fep.exe，请先执行 scripts\build-all.ps1"
}

Set-Location "$Root\build"
Write-Host "启动前置机：IEC104 服务端 0.0.0.0:2404，采集装置 Modbus 127.0.0.1:15020"
& "$Root\build\psst-fep.exe"
