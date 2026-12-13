# GTA6-Mods

![GTA6-Mods Cover](./assets/screenshots/cover.png)

[English](./README.md) | [简体中文](./README.zh-CN.md)

面向 **GTA VI 单机故事模式（Xbox Series v1.0.2.1，构建号 `1794606036`）** 的开源实用插件合集（`.asi`）与全启动器桌面模组管理器，支持 Windows x64 下的 **Vodka**、**Larp / Larp-Turbo**、**Nerr** 与 **VIctory** 等兼容层。

全部 5 款 `.asi` 插件均构建在 **ViceHook** 与 **Kerosene 1.1** 接口之上，**跨启动器共用同一份编译产物**。**仅限离线单机故事模式使用；本仓库与发行包不含游戏本体、游戏资产、存档或第三方闭源/预编译依赖。**

## 包含的 Mod 与工具

| Mod / 工具 | 版本 | 产物文件 | 功能简介 | 详细文档 |
|---|---|---|---|---|
| **AutosaveRing（自动存档历史环）** | `v2.0.0` | `AutosaveRing.asi` | 实时拦截 `SARC0015` 自动存档提交，独立留底最近 30 份自动档（零改动手动槽），并在 Kerosene 内提供 6 秒双按确认安全回退。 | [English](./mods/autosave-ring/README.md) · [中文](./mods/autosave-ring/README.zh-CN.md) |
| **HiddenMapBlips（隐藏地图标点）** | `v4.3.2-no-cards` | `HiddenMapBlips.asi` | 无菜单纯原生来源 358 处标点（稀有载具、1010 壁画、沉船、解谜与场景线索），实时直读游戏进度，已发现/已收集自动隐藏。 | [English](./mods/hidden-map-blips/README.md) · [中文](./mods/hidden-map-blips/README.zh-CN.md) |
| **WantedManager（通缉管理）** | `v1.0.1` | `WantedManager.asi` | 自由探索一键清星、限时自动清星与警察无视（30 秒 / 2 分钟 / 5 分钟）、单次体征恢复与全局急停热键（`Ctrl+Shift+End`）。 | [English](./mods/wanted-manager/README.md) · [中文](./mods/wanted-manager/README.zh-CN.md) |
| **SaveStudio & SaveArchive（现场快照与副本归档）** | `v3.0.0` | `SaveStudio.asi`、`SaveArchive.exe` | 10 槽探索现场位置记录、八方位与上下高差直线 HUD 引导、单级撤回与原子防损校验；附带离线 `SARC0015` 副本校验归档工具。 | [English](./mods/save-studio/README.md) · [中文](./mods/save-studio/README.zh-CN.md) |
| **AlwaysNonLethal（永远非致命）** | `v1.1.0` | `AlwaysNonLethal.asi` | 通过 8 处近页跳板钩子将人类 NPC 的致命伤害与死亡状态转换全部改为原生击晕（`DeathState=4`），并拦截邪恶值（犯罪画像）负向扣分；主角与动物照常放行。 | [English](./mods/always-non-lethal/README.md) · [中文](./mods/always-non-lethal/README.zh-CN.md) |
| **NightShift 模组管理器** | `v1.1.0` | `NightShiftModManager.exe` | 跨启动器 WPF 桌面工具，支持一键切换启动器目录、SHA-256 校验、先预览后写入、暂停（`.paused`）与撤销备份（`.bak`）管理全部 5 款插件。 | [English](./tools/nightshift-manager/README.md) · [中文](./tools/nightshift-manager/README.zh-CN.md) |

## 前置依赖

请先按你使用的兼容层从上游仓库安装前置框架（本仓库发行包不捆绑第三方文件）：

1. **游戏版本**：GTA VI 单机故事模式 **v1.0.2.1**（构建号 `1794606036`，Windows x64）
2. **[ViceHook 0.3.2+](https://github.com/0x000NULL/vicehook/releases)**：将 `ViceHook.dll` 放入启动器的 `mods` 目录
3. **[Kerosene 0.10.1-alpha+](https://github.com/ACDevkit/Kerosene/releases)**（扩展接口 ABI 1.1）：将 `Kerosene.asi` 及配套 `Kerosene/` 目录放入 `mods` 目录（Vodka / Larp / Nerr 选用 `larp` 包，VIctory 选用 `victory-darner` 包）

## 全启动器安装方式

从 [GitHub Releases](https://github.com/wuruoye/GTA6-Mods/releases) 下载对应插件的 `.zip`，将 `.asi` 文件复制到启动器的 `mods` 目录即可（也可下载完整合集包，运行 `NightShiftModManager.exe` 图形化安装）：

| 兼容层 / 启动器 | `mods` 目录位置 | 默认 Kerosene 菜单按键 |
|---|---|---|
| **Vodka** | `<Vodka 目录>\mods\` | `F4`（或手柄 `RB/R1 + 十字键左`） |
| **Larp / Larp-Turbo** | `<Larp 目录>\mods\` | `F4`（或手柄 `RB/R1 + 十字键左`） |
| **Nerr** | `<Nerr 目录>\mods\` | `F4`（或手柄 `RB/R1 + 十字键左`） |
| **VIctory / foxhound / Ocean Drive** | `%LOCALAPPDATA%\victory\mods\` | `F7` |

复制完成后重启游戏即可生效。`HiddenMapBlips` 为无菜单自动生效插件，其余 4 款插件均可在 **Kerosene → 扩展** 菜单中打开与配置。

## 从源码编译

完整依赖、SDK 环境变量配置、一键全量编译与离线验证（`scripts/build-all.ps1`）以及发行包打包（`scripts/package-releases.ps1`）见 [BUILDING.md](./BUILDING.md)。

## 开源许可与声明

- **许可证**：本仓库所有原创源码均采用 [MIT License](./LICENSE) 开源。
- **第三方声明**：上游 SDK 版权与许可详见 [THIRD-PARTY-NOTICES.md](./THIRD-PARTY-NOTICES.md)。
- **AI 辅助开发声明**：本仓库部分代码、离线测试工具与文档在人工设计、审阅和实测验证下借助 AI 辅助完成。
