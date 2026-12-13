param([string]$OutDir, [string]$CatalogPath)
$ErrorActionPreference = 'Stop'
$fp = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
$csc = Join-Path $fp 'csc.exe'
if (!(Test-Path -LiteralPath $csc)) { throw '.NET Framework 4.8 C# compiler (csc.exe) not found.' }

$toolRoot = (Resolve-Path -LiteralPath $PSScriptRoot).Path
$src = Join-Path $toolRoot 'src'
$output = if ($OutDir) { $OutDir } else { Join-Path $toolRoot 'release' }
$catalog = if ($CatalogPath) { $CatalogPath } else { Join-Path $src 'Catalog.cs' }
New-Item -ItemType Directory -Force -Path $output | Out-Null

$exePath = Join-Path $output 'NightShiftModManager.exe'
$argsList = @(
    '/nologo', '/target:winexe', '/platform:x64', '/warn:4', '/warnaserror+', '/optimize+',
    '/codepage:65001', '/utf8output',
    "/reference:$fp\System.Xaml.dll",
    "/reference:$fp\System.Windows.Forms.dll",
    "/reference:$fp\WPF\PresentationCore.dll",
    "/reference:$fp\WPF\PresentationFramework.dll",
    "/reference:$fp\WPF\WindowsBase.dll",
    "/resource:$src\Main.xaml,Main.xaml",
    "/win32manifest:$src\app.manifest",
    "/out:$exePath",
    $catalog,
    "$src\Engine.cs",
    "$src\Manager.cs"
)
if (Test-Path -LiteralPath "$src\Night.ico") { $argsList += "/win32icon:$src\Night.ico" }

& $csc @argsList
if ($LASTEXITCODE -ne 0) { throw 'NightShiftModManager.exe build failed.' }
$hash = (Get-FileHash -LiteralPath $exePath -Algorithm SHA256).Hash
Write-Host "[OK] Built $exePath  $hash"
