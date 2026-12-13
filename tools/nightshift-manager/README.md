# NightShift Mod Manager (`v1.1.0`)

![NightShift Mod Manager](../../assets/screenshots/nightshift-manager.png)

[English](./README.md) | [简体中文](./README.zh-CN.md)

Lightweight cross-launcher WPF desktop manager (`.NET Framework 4.8`, zero external dependencies) for safely installing, pausing, and reverting all 5 plugins in **GTA6-Mods** across **Vodka**, **Larp / Larp-Turbo**, **Nerr**, and **VIctory**.

## Features

- **Cross-Launcher Directory Support**: Auto-detects common Vodka / Larp / Nerr / VIctory folders on startup, lets you browse to any custom launcher or `mods` directory (`选择目录`), and remembers your selection in `nightshift.cfg`.
- **Manages All 5 Plugins**: `AutosaveRing`, `HiddenMapBlips`, `WantedManager`, `SaveStudio` (plus quick launch for `SaveArchive.exe`), and `AlwaysNonLethal`, with `Ctrl + 1..5` shortcuts.
- **Preview Before Write & SHA-256 Verification**: Displays exact target paths and SHA-256 digests before touching disk; blocks operations while game/launcher processes are running; refuses to overwrite unrecognized files or follow symbolic links.
- **Safe Pause & Revert**: Pausing moves a plugin to `<root>\mods-backup\*.paused` for one-click re-enable; reverting creates a timestamped `.bak` copy while keeping your Kerosene settings, snapshots, and autosave history intact.
- **Read-Only CLI Check**: Run `NightShiftModManager.exe --check [--game-dir <path>]` to audit all 5 plugins and host prerequisites without modifying files.

## Usage

1. Extract the complete `GTA6-Mods-NightShift-Bundle-*.zip` archive to a normal local folder.
2. Double-click `NightShiftModManager.exe`.
3. Click **选择目录** if your compatibility layer is in a custom location.
4. Select any mod on the left, click **预览安装** (or **预览停用** / **撤销安装**), review the path and SHA-256 digest, and confirm.

## Building

Run `build.ps1` in Windows PowerShell (uses built-in `.NET Framework 4.8` `csc.exe`, compiled with `/warn:4 /warnaserror+`).
