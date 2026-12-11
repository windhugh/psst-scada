$Root = Split-Path -Parent $PSScriptRoot
$QtDir = "C:\Qt\6.8.3\mingw_64"
$env:Path = "$QtDir\bin;$env:Path"

if (-not (Test-Path "$Root\build\psst.exe")) {
    throw "未找到 build\psst.exe，请先执行 scripts\build.ps1"
}

Set-Location $Root
Write-Host "启动 PSST，浏览器访问 http://127.0.0.1:18080"
& "$Root\build\psst.exe"
