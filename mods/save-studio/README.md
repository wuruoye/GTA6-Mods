# SaveStudio & SaveArchive (`v3.0.0`)

[English](./README.md) | [简体中文](./README.zh-CN.md)

Safe 10-slot exploration location snapshot manager (`SaveStudio.asi`) and standalone offline SARC0015 archive verifier (`SaveArchive.exe`) for **GTA VI Story Mode (v1.0.2.1, Build `1794606036`)**.

## Features

- **10-Slot Exploration Snapshots**: Record your coordinates, heading, protagonist, in-game clock, and on-foot/vehicle state into 10 integrity-checked slots (`scene-01.ssv` .. `scene-10.ssv`).
- **One-Click Save to Empty Slot & Naming**: Finds unused slots first without overwriting existing records; supports 1–12 character names.
- **8-Way Compass & Elevation Guidance**: Guides you back to any saved spot with horizontal distance, vertical delta (so under-bridge / multi-level spots are never misread), progress bar, and optional world-to-screen marker. Automatically stops within 7m horizontal and 3.5m vertical for 1 second.
- **Safety & Single-Level Undo**: Two-press 5-second confirmation for overwrite, clear, or undo; single-level rollback per slot; SHA-256 integrity checks and atomic staging writes. **Never triggers autosaves, never teleports, never modifies story saves.**
- **SaveArchive (`SaveArchive.exe`)**: Optional standalone Windows utility that inspects exported `SARC0015` copies (`v<N>` containing `0`, `1`, `manifest`) placed in `副本收件箱`, computes SHA-256, and archives verified copies into `历史归档` without ever touching live game saves.

## Installation & Usage

1. Install [ViceHook 0.3.2+](https://github.com/0x000NULL/vicehook/releases) and [Kerosene 0.10.1+](https://github.com/ACDevkit/Kerosene/releases).
2. Make sure legacy `SaveAnywhere.asi` / `SaveAnywhereLite.asi` are removed from `mods\`.
3. Copy `SaveStudio.asi` into your launcher's `mods\` folder (Vodka / Larp / Nerr / VIctory) and restart the game.
4. Open Kerosene (`F4` / `F7` or `RB/R1 + D-Pad Left`) → **Addons → 存档管理**.

> **Important**: Location snapshots do not roll back missions or story progress. Continue using the game's built-in manual save slots for story checkpoints (or pair with `AutosaveRing` for autosave history).

## Building & Offline Verification

Run `build.cmd verify` and `build-archive.cmd` inside this directory (or `scripts/build-all.ps1` from the repository root) to build with `/W4 /WX` and execute 698 mock-host assertions plus 40 `SaveArchive.exe` CLI & concurrency checks.
