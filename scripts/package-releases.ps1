$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem

$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$buildDir = Join-Path $repo 'build'
$pluginsDir = Join-Path $buildDir 'plugins'
$toolsSaveDir = Join-Path $buildDir 'tools\save'
$bundleDir = Join-Path $buildDir 'bundle'
$distDir = Join-Path $repo 'dist'

if (!(Test-Path -LiteralPath (Join-Path $buildDir 'manifest.json'))) {
    throw 'Run scripts/build-all.ps1 first.'
}
if (Test-Path -LiteralPath $distDir) { Remove-Item -LiteralPath $distDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $distDir | Out-Null

function Make-CleanZip([string]$zipName, [scriptblock]$populate) {
    $stage = Join-Path $buildDir ('pkg-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Force -Path $stage | Out-Null
    try {
        & $populate $stage
        $zipPath = Join-Path $distDir $zipName
        [IO.Compression.ZipFile]::CreateFromDirectory($stage, $zipPath, [IO.Compression.CompressionLevel]::Optimal, $false)

        # Compliance audit on every archive entry
        $zip = [IO.Compression.ZipFile]::OpenRead($zipPath)
        try {
            $forbidden = @('ViceHook.dll','ViceHook.lib','Kerosene.asi','test_harness.exe','verify.exe','check.exe','locations.json','hidden_pois.tsv')
            foreach ($entry in $zip.Entries) {
                $name = Split-Path -Leaf $entry.FullName
                if ($name -in $forbidden -or $name -match '\.(rpf|zmt|pdb|obj|ilk|log)$' -or $entry.FullName -match 'SARC\d{4}') {
                    throw "Compliance violation in $zipName : $($entry.FullName)"
                }
            }
        } finally { $zip.Dispose() }
        Write-Host "[PACK] $zipName ($((Get-Item $zipPath).Length) bytes)"
    } finally {
        Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue
    }
}

$commonDocs = @('LICENSE', 'THIRD-PARTY-NOTICES.md')

# 1. AutosaveRing
Make-CleanZip 'AutosaveRing-v2.0.0-win64.zip' {
    param($s)
    New-Item -ItemType Directory -Force -Path "$s\mods" | Out-Null
    Copy-Item "$pluginsDir\AutosaveRing.asi" "$s\mods\AutosaveRing.asi"
    Copy-Item "$repo\mods\autosave-ring\README.md" "$s\README.md"
    Copy-Item "$repo\mods\autosave-ring\README.zh-CN.md" "$s\README.zh-CN.md"
    foreach ($d in $commonDocs) { Copy-Item "$repo\$d" "$s\$d" }
}

# 2. HiddenMapBlips
Make-CleanZip 'HiddenMapBlips-v4.3.2-no-cards-win64.zip' {
    param($s)
    New-Item -ItemType Directory -Force -Path "$s\mods" | Out-Null
    Copy-Item "$pluginsDir\HiddenMapBlips.asi" "$s\mods\HiddenMapBlips.asi"
    Copy-Item "$repo\mods\hidden-map-blips\README.md" "$s\README.md"
    Copy-Item "$repo\mods\hidden-map-blips\README.zh-CN.md" "$s\README.zh-CN.md"
    foreach ($d in $commonDocs) { Copy-Item "$repo\$d" "$s\$d" }
}

# 3. WantedManager
Make-CleanZip 'WantedManager-v1.0.1-win64.zip' {
    param($s)
    New-Item -ItemType Directory -Force -Path "$s\mods" | Out-Null
    Copy-Item "$pluginsDir\WantedManager.asi" "$s\mods\WantedManager.asi"
    Copy-Item "$repo\mods\wanted-manager\README.md" "$s\README.md"
    Copy-Item "$repo\mods\wanted-manager\README.zh-CN.md" "$s\README.zh-CN.md"
    foreach ($d in $commonDocs) { Copy-Item "$repo\$d" "$s\$d" }
}

# 4. SaveStudio + SaveArchive
Make-CleanZip 'SaveStudio-v3.0.0-win64.zip' {
    param($s)
    New-Item -ItemType Directory -Force -Path "$s\mods", "$s\tools\save\副本收件箱" | Out-Null
    Copy-Item "$pluginsDir\SaveStudio.asi" "$s\mods\SaveStudio.asi"
    Copy-Item "$toolsSaveDir\SaveArchive.exe" "$s\tools\save\SaveArchive.exe"
    Set-Content -LiteralPath "$s\tools\save\副本收件箱\README.txt" -Encoding UTF8 -Value "Copy exported SARC0015 v<N> folders here (containing 0, 1, manifest) before running SaveArchive.exe."
    Copy-Item "$repo\mods\save-studio\README.md" "$s\README.md"
    Copy-Item "$repo\mods\save-studio\README.zh-CN.md" "$s\README.zh-CN.md"
    foreach ($d in $commonDocs) { Copy-Item "$repo\$d" "$s\$d" }
}

# 5. AlwaysNonLethal
Make-CleanZip 'AlwaysNonLethal-v1.1.0-win64.zip' {
    param($s)
    New-Item -ItemType Directory -Force -Path "$s\mods" | Out-Null
    Copy-Item "$pluginsDir\AlwaysNonLethal.asi" "$s\mods\AlwaysNonLethal.asi"
    Copy-Item "$repo\mods\always-non-lethal\README.md" "$s\README.md"
    Copy-Item "$repo\mods\always-non-lethal\README.zh-CN.md" "$s\README.zh-CN.md"
    foreach ($d in $commonDocs) { Copy-Item "$repo\$d" "$s\$d" }
}

# 6. NightShift All-in-One Bundle
Make-CleanZip 'GTA6-Mods-NightShift-Bundle-v1.0.0-win64.zip' {
    param($s)
    New-Item -ItemType Directory -Force -Path "$s\plugins", "$s\tools\save\副本收件箱" | Out-Null
    Copy-Item "$bundleDir\NightShiftModManager.exe" "$s\NightShiftModManager.exe"
    Copy-Item "$pluginsDir\*.asi" "$s\plugins\"
    Copy-Item "$toolsSaveDir\SaveArchive.exe" "$s\tools\save\SaveArchive.exe"
    Set-Content -LiteralPath "$s\tools\save\副本收件箱\README.txt" -Encoding UTF8 -Value "Copy exported SARC0015 v<N> folders here (containing 0, 1, manifest) before running SaveArchive.exe."
    Copy-Item "$repo\README.md" "$s\README.md"
    Copy-Item "$repo\README.zh-CN.md" "$s\README.zh-CN.md"
    Copy-Item "$repo\tools\nightshift-manager\README.md" "$s\MANAGER-README.md"
    Copy-Item "$repo\tools\nightshift-manager\README.zh-CN.md" "$s\MANAGER-README.zh-CN.md"
    foreach ($d in $commonDocs) { Copy-Item "$repo\$d" "$s\$d" }
}

# Generate SHA256SUMS.txt
$lines = Get-ChildItem -LiteralPath $distDir -File -Filter '*.zip' | Sort-Object Name | ForEach-Object {
    $h = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    "$h  $($_.Name)"
}
[IO.File]::WriteAllLines((Join-Path $distDir 'SHA256SUMS.txt'), [string[]]$lines, [Text.UTF8Encoding]::new($false))
Write-Host "`n[OK] All 6 release packages passed compliance audit. Checksums written to dist\SHA256SUMS.txt"
