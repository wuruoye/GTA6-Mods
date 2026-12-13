# Shared SDK and MSVC toolchain resolver for GTA6-Mods.
# Uses environment variables or a local sdk/ directory (never hardcoded user paths).
$ErrorActionPreference = 'Stop'

function Resolve-MsvcVcvars64 {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $installs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        foreach ($inst in $installs) {
            $vc = Join-Path $inst 'VC\Auxiliary\Build\vcvars64.bat'
            if (Test-Path -LiteralPath $vc) { return $vc }
        }
    }
    throw 'MSVC x64 Build Tools not found. Install Visual Studio 2022/2026 C++ x64 Desktop workload or Build Tools.'
}

function Import-MsvcEnv {
    if (Get-Command cl.exe -ErrorAction SilentlyContinue) { return }
    $vcvars = Resolve-MsvcVcvars64
    $lines = cmd.exe /d /c "`"$vcvars`" >nul && set"
    if ($LASTEXITCODE -ne 0) { throw "Failed to initialize MSVC environment via $vcvars" }
    foreach ($line in $lines) {
        $idx = $line.IndexOf('=')
        if ($idx -gt 0) {
            $k = $line.Substring(0, $idx)
            $v = $line.Substring($idx + 1)
            [Environment]::SetEnvironmentVariable($k, $v, 'Process')
        }
    }
}

function Resolve-GtaSdkPaths {
    param([string]$RepoRoot)

    $vhSdk = $env:VICEHOOK_SDK
    if (-not $vhSdk) { $vhSdk = $env:VH_SDK }
    $keroInc = $env:KEROSENE_INC

    $searchRoots = @()
    if ($env:GTA_MOD_SDK_ROOT) { $searchRoots += $env:GTA_MOD_SDK_ROOT }
    if ($RepoRoot) { $searchRoots += (Join-Path $RepoRoot 'sdk') }

    if (-not $vhSdk) {
        foreach ($r in $searchRoots) {
            foreach ($cand in @(
                (Join-Path $r 'vicehook\SDK'),
                (Join-Path $r 'vicehook\sdk'),
                (Join-Path $r 'extracted\vicehook-0.3.2\SDK'),
                $r
            )) {
                if ((Test-Path -LiteralPath (Join-Path $cand 'inc\main.h')) -and
                    (Test-Path -LiteralPath (Join-Path $cand 'lib\ViceHook.lib'))) {
                    $vhSdk = (Resolve-Path -LiteralPath $cand).Path
                    break
                }
            }
            if ($vhSdk) { break }
        }
    }

    if (-not $keroInc) {
        foreach ($r in $searchRoots) {
            foreach ($cand in @(
                (Join-Path $r 'kerosene\include'),
                (Join-Path $r 'include'),
                $r
            )) {
                if (Test-Path -LiteralPath (Join-Path $cand 'kerosene_addon.h')) {
                    $keroInc = (Resolve-Path -LiteralPath $cand).Path
                    break
                }
            }
            if ($keroInc) { break }
        }
    }

    if (-not $keroInc -or -not (Test-Path -LiteralPath (Join-Path $keroInc 'kerosene_addon.h'))) {
        throw "Kerosene addon header (kerosene_addon.h) not found. Set KEROSENE_INC or GTA_MOD_SDK_ROOT. See BUILDING.md."
    }
    if (-not $vhSdk -or -not (Test-Path -LiteralPath (Join-Path $vhSdk 'lib\ViceHook.lib'))) {
        throw "ViceHook SDK (inc/main.h, inc/natives.h, lib/ViceHook.lib) not found. Set VICEHOOK_SDK or GTA_MOD_SDK_ROOT. See BUILDING.md."
    }

    return [pscustomobject]@{
        ViceHookSdk = $vhSdk
        ViceHookInc = (Join-Path $vhSdk 'inc')
        ViceHookLib = (Join-Path $vhSdk 'lib\ViceHook.lib')
        ViceHookLibDir = (Join-Path $vhSdk 'lib')
        KeroseneInc = $keroInc
    }
}
