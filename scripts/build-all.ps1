param([switch]$SkipSlowTests)
$ErrorActionPreference = 'Stop'

$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
. (Join-Path $PSScriptRoot 'resolve-sdk.ps1')
Import-MsvcEnv
$sdk = Resolve-GtaSdkPaths $repo

$buildDir = Join-Path $repo 'build'
if (Test-Path -LiteralPath $buildDir) { Remove-Item -LiteralPath $buildDir -Recurse -Force }
$pluginsDir = Join-Path $buildDir 'plugins'
$toolsSaveDir = Join-Path $buildDir 'tools\save'
$bundleDir = Join-Path $buildDir 'bundle'
New-Item -ItemType Directory -Force -Path $pluginsDir, $toolsSaveDir, (Join-Path $toolsSaveDir '副本收件箱'), (Join-Path $bundleDir 'plugins') | Out-Null

function Get-Sha([string]$path) {
    return (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
}

function Assert-PeExports([string]$asiPath, [string[]]$requiredExports, [string[]]$forbiddenTokens) {
    $pe = (& dumpbin.exe /nologo /headers /exports /dependents $asiPath) -join [Environment]::NewLine
    if ($LASTEXITCODE -ne 0) { throw "dumpbin failed on $asiPath" }
    if ($pe -notmatch '8664 machine \(x64\)') { throw "$asiPath is not x64" }
    foreach ($exp in $requiredExports) {
        if ($pe -notmatch [regex]::Escape($exp)) { throw "$asiPath missing required export: $exp" }
    }
    foreach ($bad in $forbiddenTokens) {
        if ($pe -match [regex]::Escape($bad)) { throw "$asiPath contains forbidden PE token: $bad" }
    }
}

function Resolve-Python3 {
    $candidates = @()
    foreach ($cmd in (Get-Command python.exe -All -ErrorAction SilentlyContinue)) {
        if ($cmd.Source -and $cmd.Source -notmatch 'WindowsApps\\python\.exe$') { $candidates += $cmd.Source }
    }
    foreach ($dir in (Get-ChildItem "$env:LOCALAPPDATA\Programs\Python" -Directory -Filter 'Python3*' -ErrorAction SilentlyContinue | Sort-Object Name -Descending)) {
        $p = Join-Path $dir.FullName 'python.exe'
        if (Test-Path -LiteralPath $p) { $candidates += $p }
    }
    foreach ($cand in $candidates) {
        try {
            & $cand --version 2>&1 | Out-Null
            if ($LASTEXITCODE -eq 0) { return $cand }
        } catch {}
    }
    throw 'Python 3 executable not found (excluding WindowsApps stub).'
}
$py = Resolve-Python3

Write-Host "=== [1/6] Building & Verifying AutosaveRing v2.0.0 ==="
Push-Location (Join-Path $repo 'mods\autosave-ring')
try {
    $stage = Join-Path $buildDir 'stage-autosave'
    New-Item -ItemType Directory -Force -Path $stage | Out-Null
    & cl.exe /nologo /std:c++17 /O2 /W3 /EHsc /MT /LD /utf-8 /D_CRT_SECURE_NO_WARNINGS "/I$($sdk.KeroseneInc)" src\autosave_ring.cpp "/Fo:$stage\autosave_ring.obj" "/Fe:$pluginsDir\AutosaveRing.asi" /link /NOLOGO /Brepro "/IMPLIB:$stage\AutosaveRing.lib" kernel32.lib
    if ($LASTEXITCODE -ne 0) { throw 'AutosaveRing.asi compile failed' }
    Assert-PeExports "$pluginsDir\AutosaveRing.asi" @('kerosene_addon_info','kerosene_addon_init','kerosene_addon_shutdown') @('wuruoye_hub')

    & cl.exe /nologo /std:c++17 /O2 /W3 /EHsc /MT /utf-8 /D_CRT_SECURE_NO_WARNINGS "/I$($sdk.KeroseneInc)" tests\test_harness.cpp "/Fo:$stage\test_harness.obj" "/Fe:$stage\test_harness.exe" /link /NOLOGO kernel32.lib
    if ($LASTEXITCODE -ne 0) { throw 'AutosaveRing test_harness compile failed' }
    $tmpRun = Join-Path $stage 'run'
    & "$stage\test_harness.exe" "$pluginsDir\AutosaveRing.asi" $tmpRun
    if ($LASTEXITCODE -ne 0) { throw 'AutosaveRing offline test failed' }
} finally { Pop-Location }

Write-Host "`n=== [2/6] Building & Verifying HiddenMapBlips v4.3.2-no-cards ==="
Push-Location (Join-Path $repo 'mods\hidden-map-blips')
try {
    foreach ($case in @('baseline','0','1','2','3','negative')) {
        & $py -B tests\offline.py $case
        if ($LASTEXITCODE -ne 0) { throw "HiddenMapBlips offline test failed on case=$case" }
    }
    $stage = Join-Path $buildDir 'stage-hmb'
    New-Item -ItemType Directory -Force -Path $stage | Out-Null
    & cl.exe /nologo /std:c++17 /O2 /W3 /EHsc /MT /LD /utf-8 /D_CRT_SECURE_NO_WARNINGS "/I$($sdk.KeroseneInc)" "/I$($sdk.ViceHookInc)" src\hidden_map_blips.cpp "/Fo:$stage\hidden_map_blips.obj" "/Fe:$pluginsDir\HiddenMapBlips.asi" /link /NOLOGO /Brepro "/IMPLIB:$stage\HiddenMapBlips.lib" "/LIBPATH:$($sdk.ViceHookLibDir)" ViceHook.lib user32.lib gdi32.lib gdiplus.lib
    if ($LASTEXITCODE -ne 0) { throw 'HiddenMapBlips.asi compile failed' }
    Assert-PeExports "$pluginsDir\HiddenMapBlips.asi" @('kerosene_addon_info','kerosene_addon_init','kerosene_addon_shutdown','ViceHook.dll') @('wuruoye_hub')
} finally { Pop-Location }

Write-Host "`n=== [3/6] Building & Verifying WantedManager v1.0.1 ==="
Push-Location (Join-Path $repo 'mods\wanted-manager')
try {
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File '.\build.ps1'
    if ($LASTEXITCODE -ne 0) { throw 'WantedManager build/verify failed' }
    Copy-Item -LiteralPath '.\release\WantedManager.asi' -Destination "$pluginsDir\WantedManager.asi" -Force
    Remove-Item -LiteralPath '.\release' -Recurse -Force -ErrorAction SilentlyContinue
} finally { Pop-Location }

Write-Host "`n=== [4/6] Building & Verifying SaveStudio & SaveArchive v3.0.0 ==="
Push-Location (Join-Path $repo 'mods\save-studio')
try {
    & cmd.exe /d /c 'build.cmd verify'
    if ($LASTEXITCODE -ne 0) { throw 'SaveStudio build/verify failed' }
    & cmd.exe /d /c 'build-archive.cmd'
    if ($LASTEXITCODE -ne 0) { throw 'SaveArchive build failed' }
    & $py -B tests\archive.py '.\release\SaveArchive.exe'
    if ($LASTEXITCODE -ne 0) { throw 'SaveArchive offline tests failed' }
    Copy-Item -LiteralPath '.\release\SaveStudio.asi' -Destination "$pluginsDir\SaveStudio.asi" -Force
    Copy-Item -LiteralPath '.\release\SaveArchive.exe' -Destination "$toolsSaveDir\SaveArchive.exe" -Force
    Remove-Item -LiteralPath '.\release', '.\.work' -Recurse -Force -ErrorAction SilentlyContinue
} finally { Pop-Location }

Write-Host "`n=== [5/6] Building & Verifying AlwaysNonLethal v1.1.0 ==="
Push-Location (Join-Path $repo 'mods\always-non-lethal')
try {
    $stage = Join-Path $buildDir 'stage-anl'
    New-Item -ItemType Directory -Force -Path $stage | Out-Null
    & cl.exe /nologo /std:c++17 /O2 /W3 /EHsc /MT /LD /utf-8 /D_CRT_SECURE_NO_WARNINGS "/I$($sdk.KeroseneInc)" "/I$($sdk.ViceHookInc)" src\always_non_lethal.cpp "/Fo:$stage\always_non_lethal.obj" "/Fe:$pluginsDir\AlwaysNonLethal.asi" /link /NOLOGO /Brepro "/IMPLIB:$stage\AlwaysNonLethal.lib" "/LIBPATH:$($sdk.ViceHookLibDir)" ViceHook.lib user32.lib
    if ($LASTEXITCODE -ne 0) { throw 'AlwaysNonLethal.asi compile failed' }
    Assert-PeExports "$pluginsDir\AlwaysNonLethal.asi" @('kerosene_addon_info','kerosene_addon_init','kerosene_addon_shutdown','ViceHook.dll') @('wuruoye_hub')
} finally { Pop-Location }

Write-Host "`n=== [6/6] Building & Verifying NightShiftModManager v1.1.0 ==="
$hashes = @{
    'AutosaveRing.asi'   = Get-Sha "$pluginsDir\AutosaveRing.asi"
    'HiddenMapBlips.asi' = Get-Sha "$pluginsDir\HiddenMapBlips.asi"
    'WantedManager.asi'  = Get-Sha "$pluginsDir\WantedManager.asi"
    'SaveStudio.asi'     = Get-Sha "$pluginsDir\SaveStudio.asi"
    'AlwaysNonLethal.asi'= Get-Sha "$pluginsDir\AlwaysNonLethal.asi"
}

$catalogSrc = Get-Content -LiteralPath (Join-Path $repo 'tools\nightshift-manager\src\Catalog.cs') -Raw -Encoding UTF8
$catalogPopulated = $catalogSrc
foreach ($kv in $hashes.GetEnumerator()) {
    $pattern = '("' + [regex]::Escape($kv.Key) + '",\s*"[^"]+",\s*)""'
    $replacement = '${1}"' + $kv.Value + '"'
    $catalogPopulated = [regex]::Replace($catalogPopulated, $pattern, $replacement)
}
$tempCatalog = Join-Path $buildDir 'Catalog.generated.cs'
[IO.File]::WriteAllText($tempCatalog, $catalogPopulated, [Text.UTF8Encoding]::new($false))

& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $repo 'tools\nightshift-manager\build.ps1') -OutDir $bundleDir -CatalogPath $tempCatalog
if ($LASTEXITCODE -ne 0) { throw 'NightShiftModManager build failed' }

Copy-Item -Path "$pluginsDir\*.asi" -Destination (Join-Path $bundleDir 'plugins') -Force
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $repo 'tools\nightshift-manager\tests\SmokeTest.ps1') -StageDir $bundleDir
if ($LASTEXITCODE -ne 0) { throw 'NightShiftModManager smoke test failed' }

$manifest = [ordered]@{
    built_at = (Get-Date).ToString('o')
    game_build = '1.0.2.1 (1794606036)'
    artifacts = [ordered]@{
        'AutosaveRing.asi'        = [ordered]@{ version = '2.0.0'; size = (Get-Item "$pluginsDir\AutosaveRing.asi").Length; sha256 = $hashes['AutosaveRing.asi'] }
        'HiddenMapBlips.asi'      = [ordered]@{ version = '4.3.2-no-cards'; size = (Get-Item "$pluginsDir\HiddenMapBlips.asi").Length; sha256 = $hashes['HiddenMapBlips.asi'] }
        'WantedManager.asi'       = [ordered]@{ version = '1.0.1'; size = (Get-Item "$pluginsDir\WantedManager.asi").Length; sha256 = $hashes['WantedManager.asi'] }
        'SaveStudio.asi'          = [ordered]@{ version = '3.0.0'; size = (Get-Item "$pluginsDir\SaveStudio.asi").Length; sha256 = $hashes['SaveStudio.asi'] }
        'SaveArchive.exe'         = [ordered]@{ version = '3.0.0'; size = (Get-Item "$toolsSaveDir\SaveArchive.exe").Length; sha256 = (Get-Sha "$toolsSaveDir\SaveArchive.exe") }
        'AlwaysNonLethal.asi'     = [ordered]@{ version = '1.1.0'; size = (Get-Item "$pluginsDir\AlwaysNonLethal.asi").Length; sha256 = $hashes['AlwaysNonLethal.asi'] }
        'NightShiftModManager.exe'= [ordered]@{ version = '1.1.0'; size = (Get-Item "$bundleDir\NightShiftModManager.exe").Length; sha256 = (Get-Sha "$bundleDir\NightShiftModManager.exe") }
    }
}
$manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $buildDir 'manifest.json') -Encoding UTF8

Write-Host "`n=== ALL 6 COMPONENTS BUILT & VERIFIED SUCCESSFULLY ==="
$manifest.artifacts.GetEnumerator() | ForEach-Object {
    Write-Host ("  {0,-26} v{1,-15} {2,9:N0} B  {3}" -f $_.Key, $_.Value.version, $_.Value.size, $_.Value.sha256.Substring(0,16))
}
