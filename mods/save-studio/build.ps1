param([string]$Mode)
$ErrorActionPreference = 'Stop'
$base = (Resolve-Path -LiteralPath $PSScriptRoot).Path
$repo = (Resolve-Path -LiteralPath (Join-Path $base '..\..')).Path
. (Join-Path $repo 'scripts\resolve-sdk.ps1')
Import-MsvcEnv
$sdk = Resolve-GtaSdkPaths $repo

$work = Join-Path $base '.work'
$rel = Join-Path $base 'release'
New-Item -ItemType Directory -Force -Path $work, $rel | Out-Null

& cl.exe /nologo /std:c++17 /O2 /W4 /WX /EHsc /MT /LD /utf-8 /permissive- /external:W0 `
    "/external:I$($sdk.KeroseneInc)" "/external:I$($sdk.ViceHookInc)" `
    "$base\src\save_studio.cpp" "/Fo:$work\SaveStudio.obj" "/Fe:$rel\SaveStudio.asi" `
    /link /NOLOGO /Brepro /INCREMENTAL:NO "/IMPLIB:$work\SaveStudio.lib" "/LIBPATH:$($sdk.ViceHookLibDir)" ViceHook.lib
if ($LASTEXITCODE -ne 0) { throw 'SaveStudio.asi compile failed' }
$hash = (Get-FileHash -LiteralPath "$rel\SaveStudio.asi" -Algorithm SHA256).Hash
Write-Host "[OK] Built release\SaveStudio.asi  $hash"

if ($Mode -ieq 'verify') {
    $vdir = Join-Path $work 'verify'
    New-Item -ItemType Directory -Force -Path $vdir | Out-Null
    Push-Location $vdir
    try {
        & cl.exe /nologo /EHsc /W4 /WX /O2 /MT /std:c++17 /utf-8 /LD /permissive- /external:W0 `
            "/external:I$($sdk.ViceHookInc)" "$base\tests\mock.cpp" /Fe:ViceHook.dll /link /NOLOGO /IMPLIB:fake.lib
        if ($LASTEXITCODE -ne 0) { throw 'SaveStudio mock ViceHook build failed' }
        & cl.exe /nologo /EHsc /W4 /WX /wd4191 /O2 /MT /std:c++17 /utf-8 /permissive- /external:W0 `
            "/external:I$($sdk.KeroseneInc)" "$base\tests\host.cpp" /Fe:check.exe /link /NOLOGO fake.lib
        if ($LASTEXITCODE -ne 0) { throw 'SaveStudio host verify build failed' }
        & .\check.exe "$rel\SaveStudio.asi"
        if ($LASTEXITCODE -ne 0) { throw 'SaveStudio offline verification failed' }
    } finally { Pop-Location }
}
