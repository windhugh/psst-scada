$Root = Split-Path -Parent $PSScriptRoot
$QtDir = "C:\Qt\6.8.3\mingw_64"
$env:Path = "$QtDir\bin;$env:Path"

if (-not (Test-Path "$Root\build\psst-master.exe")) {
    throw "未找到 build\psst-master.exe，请先执行 scripts\build-all.ps1"
}

Set-Location "$Root\build"
Write-Host "启动主站：浏览器访问 http://127.0.0.1:18080，IEC104 客户端接入 127.0.0.1:2404"
& "$Root\build\psst-master.exe"
