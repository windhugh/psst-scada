$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $PSScriptRoot
$QtDir = "C:\Qt\6.8.3\mingw_64"
$MingwDir = "C:\Qt\Tools\mingw1310_64"
$PythonScripts = "C:\Users\Dell\AppData\Local\Programs\Python\Python312\Scripts"
$NodeDir = "C:\Users\Dell\tools\node"

$env:Path = "$MingwDir\bin;$QtDir\bin;$PythonScripts;$NodeDir;$env:Path"

if (-not (Test-Path "$Root\web\dist\index.html")) {
    if (Test-Path "$NodeDir\npm.cmd") {
        Write-Host "构建前端 web/dist ..."
        Push-Location "$Root\web"
        & "$NodeDir\npm.cmd" install
        if ($LASTEXITCODE -ne 0) { Pop-Location; throw "npm install 失败" }
        & "$NodeDir\npm.cmd" run build
        if ($LASTEXITCODE -ne 0) { Pop-Location; throw "前端构建失败" }
        Pop-Location
    } else {
        Write-Warning "未找到 web/dist 与 npm，前端将显示后端提示页"
    }
}

Write-Host "配置 CMake ..."
cmake -S $Root -B "$Root\build" -G Ninja `
    -DCMAKE_BUILD_TYPE=Release `
    "-DCMAKE_PREFIX_PATH=$QtDir" `
    "-DCMAKE_CXX_COMPILER=$MingwDir\bin\g++.exe" `
    "-DCMAKE_C_COMPILER=$MingwDir\bin\gcc.exe"
if ($LASTEXITCODE -ne 0) { throw "CMake 配置失败" }

Write-Host "编译 ..."
cmake --build "$Root\build"
if ($LASTEXITCODE -ne 0) { throw "编译失败" }

Write-Host "部署 Qt 运行库 ..."
& "$QtDir\bin\windeployqt.exe" --no-translations "$Root\build\psst.exe"

Write-Host ""
Write-Host "构建完成: $Root\build\psst.exe"
Write-Host "运行: scripts\run.ps1 或直接启动 exe，浏览器访问 http://127.0.0.1:18080"
