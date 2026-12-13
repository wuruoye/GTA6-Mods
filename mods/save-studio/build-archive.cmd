@echo off
setlocal
cd /d "%~dp0" || exit /b 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command ^
  ". '%~dp0..\..\scripts\resolve-sdk.ps1'; Import-MsvcEnv; " ^
  "New-Item -ItemType Directory -Force '.work','release' | Out-Null; " ^
  "& cl /nologo /std:c++17 /O2 /W4 /WX /EHsc /MT /utf-8 /permissive- /DUNICODE /D_UNICODE src\save_archive.cpp /Fo:.work\SaveArchive.obj /Fe:release\SaveArchive.exe /link /SUBSYSTEM:WINDOWS /NOLOGO /Brepro /INCREMENTAL:NO; if ($LASTEXITCODE) { exit $LASTEXITCODE }; " ^
  "Write-Host '[OK] Built release\SaveArchive.exe'"
exit /b %errorlevel%
