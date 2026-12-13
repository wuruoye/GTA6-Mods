# HiddenMapBlips (`v4.3.2-no-cards`)

[English](./README.md) | [简体中文](./README.zh-CN.md)

Pure-native hidden world map blips plugin for **GTA VI Story Mode (v1.0.2.1, Build `1794606036`)**.

## Features

- **Zero Menu, Zero Hotkey Conflicts**: Drop into `mods\` and play — no extra F1/F4 menu, no gamepad hooks, no fog-of-war edits, and no world 3D clutter.
- **358 Native-Verified Catalog Entries** (up to 354 active anchors on a fresh save after folding 3 duplicate mural leads and suppressing 1 point overlapping a vanilla quest marker):
  - **45** unique/permanent weapons
  - **214** unique vehicle spawn locations (207 presets)
  - **5** 1010 murals
  - **45** underwater shipwrecks
  - **45** investigation, puzzle, and scene clues
- **Live Save Progress Auto-Hide**: Queries native `CDiscoverableManager::IsDiscovered`, protagonist inventories, and collectible counts on load and nearby updates, hiding entries as soon as your save obtains or discovers them.
- **Clean Native Map Styling**: Uses vanilla store blip style with a no-minimap-edge clamp modifier so blips never pile up around your minimap border, while staying hoverable on the Pause Map.
- **Pure Native Data Only**: Contains no community-estimated coordinates, no collectible card lists, and no extracted texture packs.

## Installation

1. Ensure [ViceHook 0.3.2+](https://github.com/0x000NULL/vicehook/releases) and [Kerosene 0.10.1+](https://github.com/ACDevkit/Kerosene/releases) are installed.
2. Copy `HiddenMapBlips.asi` into your launcher's `mods\` folder (Vodka / Larp / Nerr / VIctory).
3. Launch the game — markers sync cleanly onto the Pause Map and nearby Minimap.

## Uninstallation

Exit the game and remove `mods\HiddenMapBlips.asi`. Your save files are never modified.

## Building & Offline Tests

See [BUILDING.md](../../BUILDING.md) or run `build.cmd`. Run `python tests/offline.py baseline` (and cases `0`, `1`, `2`, `3`, `negative`) in an MSVC x64 environment to execute all offline catalog and state-machine assertions.
