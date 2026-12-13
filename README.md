# GTA6-Mods

![GTA6-Mods Cover](./assets/screenshots/cover.png)

[English](./README.md) | [简体中文](./README.zh-CN.md)

Open-source quality-of-life plugins (`.asi`) and a cross-launcher desktop mod manager for **GTA VI Story Mode (Xbox Series v1.0.2.1, Build `1794606036`)** running on Windows x64 compatibility layers (**Vodka**, **Larp / Larp-Turbo**, **Nerr**, **VIctory**).

All plugins sit on top of **ViceHook** and **Kerosene 1.1**, so the same compiled `.asi` files work across launchers. **Offline story mode only — no game files, third-party binaries, or saves are included.**

## Included Mods & Tools

| Mod / Tool | Version | Output File | Summary | Docs |
|---|---|---|---|---|
| **AutosaveRing** | `v2.0.0` | `AutosaveRing.asi` | Hooks `SARC0015` autosave commits in real time, archives the newest 30 copies without touching manual slots, and provides safe two-press restore in Kerosene. | [EN](./mods/autosave-ring/README.md) · [中文](./mods/autosave-ring/README.zh-CN.md) |
| **HiddenMapBlips** | `v4.3.2-no-cards` | `HiddenMapBlips.asi` | Zero-menu native map blips for 358 verified locations (rare vehicles, 1010 murals, shipwrecks, scene/puzzle clues) that auto-hide as your save discovers them. | [EN](./mods/hidden-map-blips/README.md) · [中文](./mods/hidden-map-blips/README.zh-CN.md) |
| **WantedManager** | `v1.0.1` | `WantedManager.asi` | One-click wanted clear, timed auto-clear & police ignore (30s / 2m / 5m), vital refill, and emergency stop hotkey (`Ctrl+Shift+End`) with strict safety guards. | [EN](./mods/wanted-manager/README.md) · [中文](./mods/wanted-manager/README.zh-CN.md) |
| **SaveStudio & SaveArchive** | `v3.0.0` | `SaveStudio.asi`, `SaveArchive.exe` | 10-slot exploration location snapshots with 8-way compass + elevation HUD guidance, single-level undo, plus a standalone offline SARC0015 archive verifier. | [EN](./mods/save-studio/README.md) · [中文](./mods/save-studio/README.zh-CN.md) |
| **AlwaysNonLethal** | `v1.1.0` | `AlwaysNonLethal.asi` | Converts lethal damage and fatal state transitions on human NPCs into native knockouts (`DeathState=4`) and blocks negative Temperament penalties, while leaving protagonists and animals untouched. | [EN](./mods/always-non-lethal/README.md) · [中文](./mods/always-non-lethal/README.zh-CN.md) |
| **NightShift Mod Manager** | `v1.1.0` | `NightShiftModManager.exe` | Cross-launcher WPF desktop manager for safely previewing, installing, pausing (`.paused`), and reverting (`.bak`) all 5 plugins with SHA-256 verification. | [EN](./tools/nightshift-manager/README.md) · [中文](./tools/nightshift-manager/README.zh-CN.md) |

> **Menu Language Note**: In-game Kerosene menu labels and NightShift UI text are currently written in Simplified Chinese; core installation, build scripts, and documentation are fully bilingual (English + Chinese).

## Prerequisites

Install the upstream framework matching your compatibility layer first (not bundled in our releases):

1. **Game Build**: GTA VI Story Mode **v1.0.2.1** (PE timestamp `1794606036`, Windows x64)
2. **[ViceHook 0.3.2+](https://github.com/0x000NULL/vicehook/releases)**: place `ViceHook.dll` in your launcher's `mods` folder
3. **[Kerosene 0.10.1-alpha+](https://github.com/ACDevkit/Kerosene/releases)** (Addon ABI 1.1): place `Kerosene.asi` and its `Kerosene/` folder in your launcher's `mods` folder (use the `larp` package for Vodka / Larp / Nerr, or the `victory-darner` package for VIctory)

## Cross-Launcher Installation

Your `.asi` plugins are **launcher-agnostic**. Copy the `.asi` file(s) from [GitHub Releases](https://github.com/wuruoye/GTA6-Mods/releases) into your launcher's `mods` folder (or use `NightShiftModManager.exe` from the all-in-one bundle):

| Compatibility Layer | `mods` Folder Path | Default Kerosene Menu Key |
|---|---|---|
| **Vodka** | `<Vodka folder>\mods\` | `F4` (or `RB/R1 + D-Pad Left`) |
| **Larp / Larp-Turbo** | `<Larp folder>\mods\` | `F4` (or `RB/R1 + D-Pad Left`) |
| **Nerr** | `<Nerr folder>\mods\` | `F4` (or `RB/R1 + D-Pad Left`) |
| **VIctory / foxhound / Ocean Drive** | `%LOCALAPPDATA%\victory\mods\` | `F7` |

Restart the game after copying `.asi` files. Every plugin except `HiddenMapBlips` (which works automatically with zero menu) registers cleanly under **Kerosene → Addons**.

## Building from Source

See [BUILDING.md](./BUILDING.md) for MSVC x64 toolchain requirements, upstream SDK setup, one-command build & offline verification (`scripts/build-all.ps1`), and release packaging (`scripts/package-releases.ps1`).

## Transparency & License

- **License**: All original source code in this repository is licensed under the [MIT License](./LICENSE).
- **Third-Party Attribution**: See [THIRD-PARTY-NOTICES.md](./THIRD-PARTY-NOTICES.md).
- **AI-Assisted Development Disclosure**: Parts of the codebase, offline test harnesses, and documentation were developed with AI coding assistance under human architecture design, code review, and offline/in-game verification.
