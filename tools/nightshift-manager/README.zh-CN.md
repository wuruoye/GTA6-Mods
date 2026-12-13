# NightShift 模组管理器（`v1.1.0`）

![NightShift 模组管理器界面](../../assets/screenshots/nightshift-manager.png)

[English](./README.md) | [简体中文](./README.zh-CN.md)

基于 Windows 内置 `.NET Framework 4.8`（零额外运行库依赖）的跨启动器桌面模组管理工具，面向 **Vodka**、**Larp / Larp-Turbo**、**Nerr** 与 **VIctory** 兼容层，统一安全管理本仓库全部 5 款 GTA VI 1.0.2.1 插件。

## 核心功能

- **全启动器目录自由切换**：首次启动自动探测常见 Vodka / Larp / Nerr / VIctory 路径，也可随时点击右上角「选择目录」指定任意兼容层目录或其 `mods` 文件夹，并将选择保存在同目录 `nightshift.cfg`。
- **统一管理全部 5 款自研插件**：支持 `AutosaveRing`、`HiddenMapBlips`、`WantedManager`、`SaveStudio`（可一键打开 `SaveArchive.exe` 离线副本工具）与 `AlwaysNonLethal`，支持 `Ctrl + 1～5` 快速切换与 `F5` 重新检测。
- **先预览后写入与严格防护**：每次安装/停用/启用/撤销前展示完整目标路径与 SHA-256 校验值；游戏或启动器运行中自动进入只读保护；拒绝覆盖未识别的同名旧文件、拒绝操作符号链接目录。
- **可逆停用与备份回退**：停用将单个插件移入 `<根目录>\mods-backup\*.paused` 以便一键恢复；撤销安装留存带时间戳的 `.bak` 备份，绝不删除你的快照、自动存档历史与 Kerosene 配置。
- **只读命令行核查**：支持 `NightShiftModManager.exe --check [--game-dir <目录>]` 只读检查全部插件与前置环境状态。

## 使用方式

1. 将完整的 `GTA6-Mods-NightShift-Bundle-*.zip` 解压到本地普通目录（勿在压缩包内直接双击运行）。
2. 双击运行 `NightShiftModManager.exe`。
3. 核对底部显示的目标 `mods` 目录，如需切换请点右上角「选择目录」。
4. 在左侧选中任意插件，点击右上角「预览安装 / 预览停用 / 撤销安装」，确认弹窗中的路径与 SHA-256 后提交即可。

## 编译说明

在 Windows PowerShell 运行本目录的 `build.ps1`（调用系统自带 `.NET Framework 4.8` `csc.exe`，启用 `/warn:4 /warnaserror+`）。
