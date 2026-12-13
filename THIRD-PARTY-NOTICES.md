# Third-Party Notices

This repository contains original source code authored by `wuruoye` under the MIT License (see [LICENSE](./LICENSE)).

No game executables, game assets, encryption keys, player saves, or compiled third-party binaries are included in this repository or its release packages.

## External Build & Runtime Prerequisites

To compile or run the plugins in this collection, users obtain the following upstream open-source projects directly from their respective repositories:

### 1. ViceHook

- Upstream repository: [0x000NULL/vicehook](https://github.com/0x000NULL/vicehook)
- Author: Ethan Aldrich
- License:
  - ViceHook source code and SDK headers (`main.h`, `types.h`, `ViceHook.lib`): **MIT License** (`Copyright (c) 2026 Ethan Aldrich`)
  - Native database (`data/`) and generated `sdk/inc/natives.h`: **Creative Commons Attribution 4.0 International (CC BY 4.0)**
- Usage: Referenced at compile time (`ViceHook.lib`, `main.h`, `natives.h`) and loaded dynamically at runtime via `ViceHook.dll`. Neither `ViceHook.dll` nor `ViceHook.lib` is redistributed here.

### 2. Kerosene

- Upstream repository: [ACDevkit/Kerosene](https://github.com/ACDevkit/Kerosene)
- Authors: ACDevkit and Kerosene contributors (Addon ABI v1.1 contributed by NaVAWU)
- License: **MIT License** (`Copyright (c) 2026 ACDevkit and the Kerosene contributors`)
- Usage: Referenced at compile time via `include/kerosene_addon.h` (Kerosene Addon ABI 1.1) and hosted at runtime by `Kerosene.asi`. Neither `Kerosene.asi` nor its bundled assets are redistributed here.

### 3. Platform & Compiler Libraries

- Windows SDK / Win32 APIs (`kernel32`, `user32`, `gdi32`, `gdiplus`, `bcrypt`, `ole32`, `shell32`) and .NET Framework 4.8 WPF/WinForms assemblies provided by Microsoft Windows.
