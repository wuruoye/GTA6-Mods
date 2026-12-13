# Building from Source / 从源码编译说明

## Prerequisites / 环境要求

- **OS**: Windows 10 / 11 (x64)
- **C++ Toolchain**: Visual Studio 2022 or newer with the **Desktop development with C++** (MSVC x64) workload and Windows 10/11 SDK
- **.NET Compiler** (for NightShift Mod Manager): Built-in Windows `.NET Framework 4.8` (`csc.exe`, preinstalled on Windows 10/11)
- **Python 3.10+** (for offline verification suites)
- **Upstream SDKs** (download from upstream — not bundled in this repo):
  1. [ViceHook 0.3.2+ Release / SDK](https://github.com/0x000NULL/vicehook/releases): provides `SDK/inc/main.h`, `SDK/inc/natives.h`, `SDK/inc/types.h`, and `SDK/lib/ViceHook.lib`
  2. [Kerosene 0.10.1+ Source](https://github.com/ACDevkit/Kerosene): provides `include/kerosene_addon.h` (Addon ABI 1.1)

## SDK Layout / SDK 路径配置

Choose either option below (no source edits required):

### Option A: Environment Variables (Recommended / 推荐)

Set `VICEHOOK_SDK` and `KEROSENE_INC` in PowerShell before building:

```powershell
$env:VICEHOOK_SDK = "D:\sdks\vicehook-0.3.2\SDK"
$env:KEROSENE_INC = "D:\sdks\Kerosene\include"
```

Or set a single parent folder `GTA_MOD_SDK_ROOT` containing `vicehook\SDK\` and `kerosene\include\`:

```powershell
$env:GTA_MOD_SDK_ROOT = "D:\sdks"
```

### Option B: Local `sdk/` Folder (Git-Ignored / 本地忽略目录)

Place the upstream files under the repository's git-ignored `sdk/` directory:

- `sdk/vicehook/SDK/inc/` (`main.h`, `natives.h`, `types.h`)
- `sdk/vicehook/SDK/lib/ViceHook.lib`
- `sdk/kerosene/include/kerosene_addon.h`

## One-Command Full Build & Offline Verification / 一键全量编译与离线验证

From the repository root in Windows PowerShell:

```powershell
.\scripts\build-all.ps1
```

This script builds and verifies all 6 components in isolated staging directories (without launching the game or reading any real saves):

| Component | Output | Verification Executed |
|---|---|---|
| AutosaveRing | `build/plugins/AutosaveRing.asi` | 35 hooked autosave commits, 30-slot archive rotation, two-press restore confirmation, clean IAT unload |
| HiddenMapBlips | `build/plugins/HiddenMapBlips.asi` | All 6 `tests/offline.py` suites (`baseline`, `0`, `1`, `2`, `3`, `negative`) + PE export/import check |
| WantedManager | `build/plugins/WantedManager.asi` | `/W4 /WX` build, PE audit, full mock ViceHook/Kerosene offline suite including 30s real-time timeout |
| SaveStudio & SaveArchive | `build/plugins/SaveStudio.asi`, `build/tools/save/SaveArchive.exe` | `/W4 /WX` build, 698 mock host assertions + 40 CLI/concurrency archive tests |
| AlwaysNonLethal | `build/plugins/AlwaysNonLethal.asi` | Clean x64 DLL build + Kerosene 1.1 PE export/import verification |
| NightShift Mod Manager | `build/bundle/NightShiftModManager.exe` | `/warn:4 /warnaserror+` build with embedded release SHA-256 digests + multi-launcher `--check` smoke tests |

## Packaging Release Archives / 打包玩家发行压缩包

After `build-all.ps1` completes, generate clean player-ready ZIPs and `dist/SHA256SUMS.txt` (including an automated compliance scan that blocks any third-party binaries or game files):

```powershell
.\scripts\package-releases.ps1
```

## Building a Single Mod / 单独编译单个插件

Each subdirectory contains its own standalone build script:

- `mods\autosave-ring\build.cmd`
- `mods\hidden-map-blips\build.cmd`
- `mods\wanted-manager\build.cmd`
- `mods\save-studio\build.cmd` and `mods\save-studio\build-archive.cmd`
- `mods\always-non-lethal\build.cmd`
- `tools\nightshift-manager\build.ps1`
