@echo off
setlocal
cd /d "%~dp0" || exit /b 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command ^
  ". '%~dp0..\..\scripts\resolve-sdk.ps1'; Import-MsvcEnv; $sdk = Resolve-GtaSdkPaths (Resolve-Path '%~dp0..\..'); " ^
  "New-Item -ItemType Directory -Force 'release' | Out-Null; " ^
  "& cl /nologo /std:c++17 /O2 /W3 /EHsc /MT /LD /utf-8 /D_CRT_SECURE_NO_WARNINGS /I`"$($sdk.KeroseneInc)`" /I`"$($sdk.ViceHookInc)`" src\always_non_lethal.cpp /Fo:release\always_non_lethal.obj /Fe:release\AlwaysNonLethal.asi /link /NOLOGO /Brepro /LIBPATH:`"$($sdk.ViceHookLibDir)`" ViceHook.lib user32.lib; if ($LASTEXITCODE) { exit $LASTEXITCODE }; " ^
  "Remove-Item release\*.obj, release\*.exp, release\*.lib -ErrorAction SilentlyContinue; " ^
  "Write-Host '[OK] Built release\AlwaysNonLethal.asi'"
exit /b %errorlevel%
