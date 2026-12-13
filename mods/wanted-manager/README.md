# WantedManager (`v1.0.1`)

[English](./README.md) | [简体中文](./README.zh-CN.md)

Safe, bounded story-mode wanted-level utility plugin for **GTA VI (v1.0.2.1, Build `1794606036`)** built on Kerosene 1.1 and ViceHook 0.3.2.

## Features

- **One-Click Clear Wanted**: Requests wanted-level clear and verifies zero stars by readback before reporting success.
- **Timed Free-Roam Assists (Off by Default)**: Optional **Auto-Clear** and **Police Ignore** with a shared timer (`30s`, `2m`, or `5m`). Auto-clear caps itself at 5 requests per session and yields immediately if a mission or script repeatedly reapplies stars.
- **Emergency Stop Hotkey**: Press `Ctrl + Shift + End` (customizable to `Ctrl + Shift + PgDn` or off) while the game window is focused — works even while menus are open.
- **Optional Clear Hotkey & Single Vital Refill**: Configure `Ctrl + Shift + Home` / `PgUp` for quick clear, or trigger a one-time health & vitals refill (no god-mode loop, no auto-revive).
- **Strict Safety Guards**: Never alters global max wanted cap, never writes saves, refuses online/network scripts, and pauses automatically on character switches, loading screens, teleports, or ≥1s callback gaps.

## Installation & Usage

1. Install [ViceHook 0.3.2+](https://github.com/0x000NULL/vicehook/releases) and [Kerosene 0.10.1+](https://github.com/ACDevkit/Kerosene/releases).
2. Copy `WantedManager.asi` into your launcher's `mods\` folder (Vodka / Larp / Nerr / VIctory).
3. In story mode free-roam, open Kerosene (`F4` / `F7` or `RB/R1 + D-Pad Left`) → **Addons → 通缉管理**.
4. Stop active assists before starting story missions or loading saves.

## Building & Offline Tests

Run `build.cmd` inside this directory (or `scripts/build-all.ps1` at the repo root). The build compiles with `/W4 /WX`, audits PE imports/exports, and runs the full mock ViceHook/Kerosene offline test suite including a real 30-second expiration test.
