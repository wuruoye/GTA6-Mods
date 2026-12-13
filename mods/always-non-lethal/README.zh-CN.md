# AlwaysNonLethal 永远非致命 + 防邪恶值（`v1.1.0`）

[English](./README.md) | [简体中文](./README.zh-CN.md)

面向 **GTA VI 单机故事模式（v1.0.2.1，构建号 `1794606036`）** 的底层非致命击倒与防邪恶值（犯罪画像保护）插件，全启动器通用。

## 核心机制

加载时先通过 `getGameBase()` 核对 1.0.2.1 的 PE 时间戳、镜像大小与 16 处精确特征字节，确认一致后在镜像 ±1.4 GB 近页建立 8 处 5 字节调用点跳板钩子（关闭或卸载时无损还原全部原始字节）：

1. **爆头与处决瞬杀转击晕**：将原本的瞬杀标记转换为游戏原生击晕标记（`SHOULD_KNOCK_OUT`）。
2. **主伤害与近战管线致死转击晕**：致死扣血直接转为原生击晕函数 `ApplyKnockOutHit`。
3. **阻止倒地流血致死**：拦截倒地挣扎后的归零扣血与转死调用，改为维持击晕态。
4. **死亡状态机总闸兜底**：拦截 `CPedHealthComponent::SetDeathState` 唯一出口，封堵撞击、流弹、火焰等旁路写入 `DeathState=5/6`，强制保持为原生昏迷击晕（`DeathState=4`）并保留存活血量。
5. **拦截邪恶值（Temperament）负向扣分**：拦截全程序仅有的 2 处犯罪画像扣分入口，屏蔽所有 `delta < 0` 的扣分与负向提示图标，正向加分与 Kerosene 手动调节照常生效。
6. **安全边界**：始终放行主角与动物，不复活已死亡尸体；全部选项持久化保存到 `AlwaysNonLethal.ini`。

## 安装与菜单设置

1. 确认已安装前置 [ViceHook 0.3.2+](https://github.com/0x000NULL/vicehook/releases) 与 [Kerosene 0.10.1+](https://github.com/ACDevkit/Kerosene/releases)。
2. 将 `AlwaysNonLethal.asi` 复制到启动器的 `mods\` 目录（Vodka / Larp / Nerr / VIctory 通用），重启游戏。
3. 打开 Kerosene（`F4` / `F7`）→ **扩展 → 杀人永远非致命**，可实时切换：
   - 非致命总开关（如遇强依赖目标死亡判定的主线/支线任务，可随时临时关闭）
   - 阻止积累邪恶值（不降犯罪画像）
   - 生效范围（全部人类 NPC / 仅玩家造成的伤害）
   - 保护已击晕目标（防补枪） / 阻止倒地流血致死
   - 实时查看杰森与露西亚的犯罪画像分数及本次拦截统计

## 编译说明

详见根目录 [BUILDING.md](../../BUILDING.md)，或在本目录运行 `build.cmd`。
