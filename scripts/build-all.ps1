$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
$QtDir = "C:\Qt\6.8.3\mingw_64"
$MingwDir = "C:\Qt\Tools\mingw1310_64"
$PythonScripts = "C:\Users\Dell\AppData\Local\Programs\Python\Python312\Scripts"
$NodeDir = @("C:\Users\Dell\tools\node", "C:\Users\Dell\.cache\node20\node-v20.19.0-win-x64") |
    Where-Object { Test-Path "$_\npm.cmd" } | Select-Object -First 1

$env:Path = "$MingwDir\bin;$QtDir\bin;$PythonScripts;$NodeDir;$env:Path"

# 主站前端静态资源；缺失时自动构建
if (-not (Test-Path "$Root\web\dist\index.html")) {
    if ($NodeDir) {
        Write-Host "构建前端 web/dist ..."
        Push-Location "$Root\web"
        & "$NodeDir\npm.cmd" install
        if ($LASTEXITCODE -ne 0) { Pop-Location; throw "npm install 失败" }
        & "$NodeDir\npm.cmd" run build
        if ($LASTEXITCODE -ne 0) { Pop-Location; throw "前端构建失败" }
        Pop-Location
    } else {
        Write-Warning "未找到 web/dist 与 npm，主站将显示后端提示页"
    }
}

Write-Host "配置 CMake ..."
cmake -S $Root -B "$Root\build" -G Ninja `
    -DCMAKE_BUILD_TYPE=Release `
    "-DCMAKE_PREFIX_PATH=$QtDir" `
    "-DCMAKE_CXX_COMPILER=$MingwDir\bin\g++.exe" `
    "-DCMAKE_C_COMPILER=$MingwDir\bin\gcc.exe"
if ($LASTEXITCODE -ne 0) { throw "CMake 配置失败" }

Write-Host "编译三个进程 ..."
cmake --build "$Root\build"
if ($LASTEXITCODE -ne 0) { throw "编译失败" }

foreach ($app in @("psst-master", "psst-fep", "psst-sim")) {
    $exe = "$Root\build\$app.exe"
    if (-not (Test-Path $exe)) { throw "未找到 $exe" }
    Write-Host "部署 Qt 运行库到 $app.exe ..."
    & "$QtDir\bin\windeployqt.exe" --no-translations $exe
    if ($LASTEXITCODE -ne 0) { throw "windeployqt 失败: $app" }
}

Write-Host ""
Write-Host "构建完成:"
Write-Host "  模拟器: $Root\build\psst-sim.exe     (Modbus 15020 / HTTP 18084)"
Write-Host "  前置机: $Root\build\psst-fep.exe     (IEC104 2404)"
Write-Host "  主站:   $Root\build\psst-master.exe  (HTTP 18080)"
Write-Host "启动: scripts\run-sim.ps1 / run-fep.ps1 / run-master.ps1"
