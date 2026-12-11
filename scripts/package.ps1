$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
$QtDir = "C:\Qt\6.8.3\mingw_64"
$env:Path = "$QtDir\bin;$env:Path"

$Dist = "$Root\build\package"
if (Test-Path $Dist) { Remove-Item $Dist -Recurse -Force }
New-Item -ItemType Directory -Path $Dist | Out-Null

$apps = @(
    @{ Name = "sim";    Exe = "psst-sim";    Title = "Simulator";           Hint = "Modbus 127.0.0.1:15020, HTTP 18084" },
    @{ Name = "fep";    Exe = "psst-fep";    Title = "Front-end processor"; Hint = "IEC104 0.0.0.0:2404" },
    @{ Name = "master"; Exe = "psst-master"; Title = "Master station";      Hint = "http://127.0.0.1:18080" }
)

foreach ($app in $apps) {
    $dir = "$Dist\$($app.Name)"
    New-Item -ItemType Directory -Path $dir | Out-Null

    $exe = "$Root\build\$($app.Exe).exe"
    if (-not (Test-Path $exe)) { throw "未找到 $exe，请先执行 scripts\build-all.ps1" }
    Copy-Item $exe $dir

    $cfgDir = "$dir\config\$($app.Name)"
    New-Item -ItemType Directory -Path $cfgDir -Force | Out-Null
    Copy-Item "$Root\config\$($app.Name)\*" $cfgDir -Recurse -Force

    if ($app.Name -eq "master") {
        if (Test-Path "$Root\web\dist\index.html") {
            New-Item -ItemType Directory -Path "$dir\web" -Force | Out-Null
            Copy-Item "$Root\web\dist" "$dir\web\dist" -Recurse -Force
        } else {
            Write-Warning "缺少 web/dist，主站包将显示后端提示页"
        }
    }

    Write-Host "部署 Qt 运行库: $($app.Exe) ..."
    & "$QtDir\bin\windeployqt.exe" --no-translations "$dir\$($app.Exe).exe"
    if ($LASTEXITCODE -ne 0) { throw "windeployqt 失败: $($app.Exe)" }

    $bat = @"
@echo off
cd /d "%~dp0"
start "" $($app.Exe).exe
echo $($app.Title) started. $($app.Hint)
"@
    Set-Content -Path "$dir\run-$($app.Name).bat" -Value $bat -Encoding ASCII
    Write-Host "已生成 $dir\run-$($app.Name).bat"
}

Write-Host ""
Write-Host "打包完成: $Dist"
Write-Host "  master\run-master.bat  主站（浏览器访问 http://127.0.0.1:18080）"
Write-Host "  fep\run-fep.bat        前置机（IEC104 2404）"
Write-Host "  sim\run-sim.bat        装置模拟器（Modbus 15020 / HTTP 18084）"
Write-Host "启动顺序: sim -> fep -> master"
