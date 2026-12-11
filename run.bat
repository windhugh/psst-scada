@echo off
setlocal
cd /d "%~dp0"
start "" "%~dp0build\psst.exe"
echo PSST started. Open http://127.0.0.1:18080
endlocal
