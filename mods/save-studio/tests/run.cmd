@echo off
setlocal
cd /d "%~dp0.." || exit /b 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\build.ps1" verify
exit /b %errorlevel%
