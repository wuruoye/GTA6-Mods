# SaveStudio & SaveArchive 现场快照与副本归档（`v3.0.0`）

[English](./README.md) | [简体中文](./README.zh-CN.md)

面向 **GTA VI 单机故事模式（v1.0.2.1，构建号 `1794606036`）** 的 10 槽探索现场快照插件（`SaveStudio.asi`）与独立离线副本校验工具（`SaveArchive.exe`），跨启动器通用。

## 核心功能

- **10 槽探索现场快照**：记录发现的秘境、桥下入口或收集点坐标、朝向、角色、游戏时刻与出行方式（`scene-01.ssv` 至 `scene-10.ssv`）。
- **一键存到空位与命名**：自动优先选用空白槽，满槽停止不覆写；支持 1～12 字自定义名称。
- **八方位与上下高差直线引导**：开启引导后屏幕顶部显示方位、水平距离、上下高差（区分桥面与桥下）与接近进度，并在可投影时绘制场景光标；靠近水平 7 米且高差 3.5 米内保持约 1 秒自动结束。
- **防误操作与单级撤销**：覆盖、清空与还原均需 5 秒内再次确认；每槽自带上一份历史可互换还原；写入前检查原文件并原子替换，带 SHA-256 校验保护损坏槽位。**绝不调用自动存档、不传送、不修改原生存档。**
- **离线副本校验归档工具（`SaveArchive.exe`）**：独立可选工具，仅用于校验你手动导出并放入 `save\副本收件箱` 的 `SARC0015` 副本文件夹（含 `0`、`1`、`manifest`），确认后归档到 `历史归档`，无任何写回游戏存档入口。

## 安装与使用

1. 确认已安装前置 [ViceHook 0.3.2+](https://github.com/0x000NULL/vicehook/releases) 与 [Kerosene 0.10.1+](https://github.com/ACDevkit/Kerosene/releases)。
2. 确认 `mods\` 中未同时保留旧版 `SaveAnywhere.asi` 或 `SaveAnywhereLite.asi`。
3. 将 `SaveStudio.asi` 复制到启动器的 `mods\` 目录（Vodka / Larp / Nerr / VIctory 通用），重启游戏。
4. 按 `F4` / `F7`（或手柄 `RB/R1 + 十字键左`）进入 **扩展 → 存档管理**。

> **说明**：现场快照用于标记探索位置而非剧情回档，保留剧情进度请使用游戏内手动存档（或搭配 `AutosaveRing` 留底自动档历史）。

## 编译与离线验证

在本目录运行 `build.cmd verify` 与 `build-archive.cmd`（或根目录 `scripts/build-all.ps1`），使用 `/W4 /WX` 编译并自动执行 698 项模拟宿主断言与 40 项 `SaveArchive.exe` 命令行及并发竞争校验。
