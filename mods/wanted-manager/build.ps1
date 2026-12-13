$ErrorActionPreference = 'Stop'
$base = (Resolve-Path -LiteralPath $PSScriptRoot).Path
$repo = (Resolve-Path -LiteralPath (Join-Path $base '..\..')).Path
. (Join-Path $repo 'scripts\resolve-sdk.ps1')
Import-MsvcEnv
$sdk = Resolve-GtaSdkPaths $repo

$stage = Join-Path $base ('.verify-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $stage
$common = @('/nologo','/std:c++17','/utf-8','/EHsc','/MT','/O2','/W4','/WX','/permissive-',"/I$($sdk.KeroseneInc)","/I$base\src")

function Compile-Cpp {
    & cl.exe @common @args
    if ($LASTEXITCODE -ne 0) { throw 'MSVC build failed' }
}

Push-Location -LiteralPath $stage
try {
    Compile-Cpp /LD "/external:I$($sdk.ViceHookInc)" /external:W0 "$base\src\wanted_manager.cpp" /Fe:WantedManager.asi /link /NOLOGO /Brepro "$($sdk.ViceHookLib)" user32.lib
    $pe = (& dumpbin.exe /nologo /headers /exports /imports WantedManager.asi) -join [Environment]::NewLine
    if ($LASTEXITCODE) { throw 'dumpbin failed' }
    foreach ($token in @('8664 machine','kerosene_addon_info','kerosene_addon_init','kerosene_addon_shutdown','ViceHook.dll','nativeExists','nativeInit','nativePush64','nativeCall')) {
        if (!$pe.Contains($token) -and $pe -notmatch [regex]::Escape($token)) { throw "Bad PE: $token" }
    }
    if ($pe -match 'scriptRegister|keyboardHandlerRegister|blockGameInput|wuruoye_hub|WriteProcessMemory|CreateRemoteThread') { throw 'Unexpected import' }

    Compile-Cpp /LD "$base\tests\offline.cpp" /Fe:ViceHook.dll /link /NOLOGO /IMPLIB:offline.lib
    Compile-Cpp /DTEST_RUNNER "$base\tests\offline.cpp" /Fe:verify.exe /link /NOLOGO offline.lib
    $report = & '.\verify.exe'
    if ($LASTEXITCODE -ne 0) { throw "Offline tests failed: $report" }
    $report | Write-Host

    $dest = Join-Path $base 'release'
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    Copy-Item -LiteralPath '.\WantedManager.asi' -Destination "$dest\WantedManager.asi" -Force
    $hash = (Get-FileHash -LiteralPath "$dest\WantedManager.asi" -Algorithm SHA256).Hash
    Write-Host "[OK] release\WantedManager.asi  $hash"
} finally {
    Pop-Location
    Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
}
