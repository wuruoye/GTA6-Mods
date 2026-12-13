param([Parameter(Mandatory=$true)][string]$StageDir)
$ErrorActionPreference = 'Stop'

$exe = Join-Path $StageDir 'NightShiftModManager.exe'
if (!(Test-Path -LiteralPath $exe)) { throw "Missing $exe" }

function Invoke-WinExeSync([string]$ExePath, [string]$Arguments) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $ExePath
    $psi.Arguments = $Arguments
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = [Text.Encoding]::UTF8
    $psi.StandardErrorEncoding = [Text.Encoding]::UTF8
    $psi.CreateNoWindow = $true
    $p = [System.Diagnostics.Process]::Start($psi)
    $stdout = $p.StandardOutput.ReadToEnd()
    $stderr = $p.StandardError.ReadToEnd()
    $p.WaitForExit()
    return [pscustomobject]@{ ExitCode = $p.ExitCode; StdOut = $stdout; StdErr = $stderr }
}

$tmp = Join-Path ([IO.Path]::GetTempPath()) ('nightshift-smoke-' + [guid]::NewGuid().ToString('N'))
try {
    foreach ($launcher in @('Vodka', 'Larp-Turbo', 'victory')) {
        $root = Join-Path $tmp $launcher
        $mods = Join-Path $root 'mods'
        New-Item -ItemType Directory -Force -Path $mods | Out-Null
        if ($launcher -eq 'Vodka') { [IO.File]::WriteAllBytes((Join-Path $root 'vodka.exe'), [byte[]](0x4D,0x5A)) }
        elseif ($launcher -eq 'Larp-Turbo') {
            New-Item -ItemType Directory -Force -Path (Join-Path $root 'bin') | Out-Null
            [IO.File]::WriteAllBytes((Join-Path $root 'bin\larp.exe'), [byte[]](0x4D,0x5A))
        }
        [IO.File]::WriteAllBytes((Join-Path $mods 'ViceHook.dll'), [byte[]](1,2,3,4))
        [IO.File]::WriteAllBytes((Join-Path $mods 'Kerosene.asi'), [byte[]](5,6,7,8))

        $res = Invoke-WinExeSync $exe "--check --game-dir `"$root`""
        $lines = @($res.StdOut -split "`r?`n" | Where-Object { $_.Trim() -ne '' })
        if ($res.ExitCode -ne 0) {
            throw "NightShift --check failed for $launcher (exit $($res.ExitCode)): $($res.StdOut) $($res.StdErr)"
        }
        if ($lines.Count -ne 5) {
            throw "Expected 5 modules in --check output, got $($lines.Count): $($res.StdOut)"
        }
        Write-Host "[PASS] NightShift --check ($launcher): 5/5 mods validated"
    }
} finally {
    Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
