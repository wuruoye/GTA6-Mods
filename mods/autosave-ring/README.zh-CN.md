# AutosaveRing 自动存档历史环（`v2.0.0`）

[English](./README.md) | [简体中文](./README.zh-CN.md)

面向 **GTA VI 单机故事模式（v1.0.2.1，构建号 `1794606036`）** 的独立 30 槽自动存档历史记录管理器。

## 核心功能

- **实时自动留底**：通过宿主主进程的导入地址表钩子（IAT Hook，拦截 `SetFileInformationByHandle` / `MoveFileExW`）在每次原生自动存档 `SARC0015` 原子提交时自动归档一份副本。
- **零改动手动存档槽**：游玩期间绝不写入或触碰任何手动槽位（`SARC0000..SARC0014`），自动轮转保留最近 30 份历史记录到 `mods\Kerosene\addons\wuruoye.autosave-ring\history\`。
- **Kerosene 1.1 游戏内浏览与防误触回退**：打开 Kerosene（`F4` / `F7`）→ **扩展 → 自动存档历史**，可查看 30 份历史自动存档的时间与任务标题、随时手动留底当前自动档；6 秒内连按两次确认后将所选历史原子回写到 `SARC0015`（回写前会自动先为当前自动档留底）。
- **跨启动器通用**：支持 Vodka、Larp / Larp-Turbo、Nerr 与 VIctory 标准目录；如使用自定义存档路径，可在 `mods\Kerosene\addons\wuruoye.autosave-ring\saves_root.txt` 写入你的 `saves` 根目录路径。

## 安装与使用

1. 确认已安装前置 [ViceHook 0.3.2+](https://github.com/0x000NULL/vicehook/releases) 与 [Kerosene 0.10.1+](https://github.com/ACDevkit/Kerosene/releases)。
2. 将 `AutosaveRing.asi` 复制到启动器的 `mods\` 目录后重启游戏。
3. 在菜单内完成历史回退提示后，立即前往游戏 **暂停菜单 → 游戏 → 载入游戏**，选择 **(自动保存)** 即可读档。

## 卸载

退出游戏后删除 `mods\AutosaveRing.asi` 即可；已归档的历史副本保留在 `mods\Kerosene\addons\wuruoye.autosave-ring\history\`，如需清理可手动删除。

## 编译与离线验证

详见根目录 [BUILDING.md](../../BUILDING.md)，或在本目录运行 `build.cmd`（仅需 `KEROSENE_INC`）。运行 `release\test_harness.exe release\AutosaveRing.asi <临时目录>` 可完整复跑 35 次连续自动档提交、30 份轮转与双按确认回退测试。
