@echo off
setlocal
cd /d "%~dp0" || exit /b 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command ^
  ". '%~dp0..\..\scripts\resolve-sdk.ps1'; Import-MsvcEnv; $sdk = Resolve-GtaSdkPaths (Resolve-Path '%~dp0..\..'); " ^
  "New-Item -ItemType Directory -Force 'release' | Out-Null; " ^
  "& cl /nologo /std:c++17 /O2 /W3 /EHsc /MT /LD /utf-8 /D_CRT_SECURE_NO_WARNINGS /I`"$($sdk.KeroseneInc)`" src\autosave_ring.cpp /Fo:release\autosave_ring.obj /Fe:release\AutosaveRing.asi /link /NOLOGO /Brepro kernel32.lib; if ($LASTEXITCODE) { exit $LASTEXITCODE }; " ^
  "& cl /nologo /std:c++17 /O2 /W3 /EHsc /MT /utf-8 /D_CRT_SECURE_NO_WARNINGS /I`"$($sdk.KeroseneInc)`" tests\test_harness.cpp /Fo:release\test_harness.obj /Fe:release\test_harness.exe /link /NOLOGO kernel32.lib; if ($LASTEXITCODE) { exit $LASTEXITCODE }; " ^
  "Remove-Item release\*.obj, release\*.exp, release\*.lib -ErrorAction SilentlyContinue; " ^
  "Write-Host '[OK] Built release\AutosaveRing.asi and release\test_harness.exe'"
exit /b %errorlevel%
