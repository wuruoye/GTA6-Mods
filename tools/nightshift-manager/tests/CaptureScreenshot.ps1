param(
    [Parameter(Mandatory=$true)][string]$StageDir,
    [Parameter(Mandatory=$true)][string]$OutPng
)
$ErrorActionPreference = 'Stop'

# Compile a lightweight offscreen renderer referencing NightShiftModManager's exact XAML + C# sources
# (renders in a hidden window on STA thread via RenderTargetBitmap against a synthetic Vodka/Larp folder).
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..\..')).Path
$src = Join-Path $repo 'tools\nightshift-manager\src'
$fp = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'
$csc = Join-Path $fp 'csc.exe'

$tmp = Join-Path ([IO.Path]::GetTempPath()) ('ns-shot-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $tmp | Out-Null
try {
    $mockGame = Join-Path $tmp 'Vodka'
    $mockMods = Join-Path $mockGame 'mods'
    New-Item -ItemType Directory -Force -Path $mockMods | Out-Null
    [IO.File]::WriteAllBytes((Join-Path $mockGame 'vodka.exe'), [byte[]](0x4D,0x5A))
    [IO.File]::WriteAllBytes((Join-Path $mockMods 'ViceHook.dll'), [byte[]](1,2,3,4))
    [IO.File]::WriteAllBytes((Join-Path $mockMods 'Kerosene.asi'), [byte[]](5,6,7,8))
    # Pre-install 3 mods in synthetic dir so sidebar shows realistic Installed / Not Installed badges
    foreach ($f in @('AutosaveRing.asi','HiddenMapBlips.asi','WantedManager.asi')) {
        $p = Join-Path $StageDir "plugins\$f"
        if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination (Join-Path $mockMods $f) }
    }

    $driverCs = Join-Path $tmp 'Shot.cs'
    Set-Content -LiteralPath $driverCs -Encoding UTF8 -Value @'
using System;
using System.IO;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace NightShift {
    internal static class ShotRunner {
        [STAThread]
        public static int Main(string[] args) {
            string gameDir = args[0];
            string pkgDir = args[1];
            string outPng = args[2];
            var app = new Application();
            var eng = new Engine(gameDir, pkgDir, () => false);
            var view = new View(eng, Catalog.All, Path.Combine(gameDir, "nightshift.cfg"));
            var win = view.Win;
            win.ShowInTaskbar = false;
            win.WindowStartupLocation = WindowStartupLocation.Manual;
            win.Left = -32000;
            win.Top = -32000;
            win.Width = 1120;
            win.Height = 865;
            win.ContentRendered += delegate {
                win.Dispatcher.BeginInvoke(DispatcherPriority.ApplicationIdle, new Action(() => {
                    var dirText = view.Get<System.Windows.Controls.TextBlock>("Dir");
                    if (dirText != null) dirText.Text = "目标目录    C:\\Games\\Vodka\\mods";
                    win.UpdateLayout();
                    var rtb = new RenderTargetBitmap((int)win.ActualWidth, (int)win.ActualHeight, 96, 96, PixelFormats.Pbgra32);
                    rtb.Render(win);
                    var enc = new PngBitmapEncoder();
                    enc.Frames.Add(BitmapFrame.Create(rtb));
                    Directory.CreateDirectory(Path.GetDirectoryName(outPng));
                    using (var fs = File.Create(outPng)) enc.Save(fs);
                    win.Close();
                }));
            };
            return app.Run(win);
        }
    }
}
'@
    $shotExe = Join-Path $tmp 'Shot.exe'
    & $csc /nologo /target:winexe /platform:x64 /codepage:65001 /utf8output `
        "/reference:$fp\System.Xaml.dll" "/reference:$fp\System.Windows.Forms.dll" `
        "/reference:$fp\WPF\PresentationCore.dll" "/reference:$fp\WPF\PresentationFramework.dll" "/reference:$fp\WPF\WindowsBase.dll" `
        "/resource:$src\Main.xaml,Main.xaml" /main:NightShift.ShotRunner "/out:$shotExe" `
        "$src\Catalog.cs" "$src\Engine.cs" "$src\Manager.cs" $driverCs
    if ($LASTEXITCODE -ne 0) { throw 'Shot.exe compile failed' }

    $proc = Start-Process -FilePath $shotExe -ArgumentList @($mockGame, $StageDir, $OutPng) -Wait -PassThru
    if ($proc.ExitCode -ne 0 -or !(Test-Path -LiteralPath $OutPng)) { throw "Screenshot render failed (exit $($proc.ExitCode))" }
    Write-Host "[SHOT] Rendered $OutPng ($((Get-Item $OutPng).Length) bytes)"
} finally {
    Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
