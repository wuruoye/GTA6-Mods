# AutosaveRing (`v2.0.0`)

[English](./README.md) | [简体中文](./README.zh-CN.md)

Independent 30-slot autosave history archiver for **GTA VI Story Mode (v1.0.2.1, Build `1794606036`)**.

## Features

- **Real-Time Autosave Capture**: Installs a clean IAT hook on the host process (`SetFileInformationByHandle` / `MoveFileExW`) to intercept every atomic `SARC0015` autosave commit (`v<N>.new -> v<N>`).
- **Zero Impact on Manual Save Slots**: Never writes to or touches `SARC0000..SARC0014` during gameplay. Archives the newest 30 autosaves atomically under `mods\Kerosene\addons\wuruoye.autosave-ring\history\`.
- **In-Game Kerosene 1.1 Browser & Two-Press Restore**: Open Kerosene (`F4` / `F7`) → **Addons → 自动存档历史** to view timestamps and mission titles of all 30 archived autosaves, capture the current autosave on demand, or double-press within 6 seconds to atomically restore an older autosave back into `SARC0015` (automatically backing up the live autosave first).
- **Cross-Launcher Save Discovery**: Automatically detects saves from the hooked commit path, `<launcher root>\data\7952987A\saves`, host executable parent folders, or an optional `saves_root.txt` override in the addon data folder.

## Installation

1. Ensure [ViceHook 0.3.2+](https://github.com/0x000NULL/vicehook/releases) and [Kerosene 0.10.1+](https://github.com/ACDevkit/Kerosene/releases) are installed.
2. Copy `AutosaveRing.asi` into your launcher's `mods\` folder (Vodka / Larp / Nerr / VIctory).
3. Launch the game. After triggering a restore in the Kerosene menu, immediately open **Pause Menu → Game → Load Game** and load the **(Autosave)** slot.

## Uninstallation

Exit the game and remove `mods\AutosaveRing.asi`. Archived snapshots in `mods\Kerosene\addons\wuruoye.autosave-ring\history\` are preserved unless you delete them manually.

## Building & Testing

See [BUILDING.md](../../BUILDING.md) or run `build.cmd` inside this directory (requires `KEROSENE_INC` only; no `ViceHook.lib` link dependency). Run `release\test_harness.exe release\AutosaveRing.asi <tempDir>` to execute the 35-commit isolated offline test suite.
