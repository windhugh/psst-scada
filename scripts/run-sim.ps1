$Root = Split-Path -Parent $PSScriptRoot
try { . "$PSScriptRoot\common.ps1" } catch { Write-Warning $_.Exception.Message }

if (-not (Test-Path "$Root\build\psst-sim.exe")) {
    throw "未找到 build\psst-sim.exe，请先执行 scripts\build-all.ps1"
}

Set-Location "$Root\build"
Write-Host "启动装置模拟器：Modbus 127.0.0.1:15020，控制接口 http://127.0.0.1:18084/api/sim/status"
& "$Root\build\psst-sim.exe"
