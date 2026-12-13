// Module catalog for NightShift Mod Manager (cross-launcher GTA VI 1.0.2.1).
// Release builds populate SHA-256 hashes via scripts/build-all.ps1; empty hashes fall back to local file digest.
namespace NightShift {
    internal static class Catalog {
        public static readonly Module[] All = {
            new Module(
                "autosave-ring", "自动存档历史", "实时留底最近 30 份自动存档，零改动手动槽，支持 Kerosene 内连按两下安全回退。",
                "wuruoye.autosave-ring", "AutosaveRing.asi", "2.0.0", "",
                "src\\autosave_ring.cpp", "#74E1D0",
                "M12,3 A9,9 0 1,1 4.2,7.5 M4,3 V8 H9 M12,7 V12 L15.5,14", false,
                new[] {
                    new[] { "01", "自动留底最近 30 份自动存档", "实时拦截 SARC0015 自动保存提交，归档到 addons\\wuruoye.autosave-ring\\history，全程不碰手动存档槽。" },
                    new[] { "02", "Kerosene 菜单内安全回退", "进入游戏打开 Kerosene（F4 / F7）→ 扩展 → 自动存档历史，6 秒内连按两次可将任意历史自动档回写到 SARC0015（写前自动备份当前进度）。" },
                    new[] { "03", "跨启动器通用", "支持 Vodka、Larp / Larp-Turbo、Nerr 与 VIctory 标准目录；如自定义了存档位置，可在插件数据目录放 saves_root.txt 指定。" }
                },
                "不触碰 SARC0000..SARC0014 手动槽；回退后前往游戏暂停菜单 → 载入游戏 → 选择自动保存即可。"
            ),
            new Module(
                "hidden-map-blips", "隐藏地图标点", "纯原生来源 358 条稀有载具、壁画、沉船与解谜线索标点，直读进度自动隐藏。",
                "wuruoye.hidden-map-blips", "HiddenMapBlips.asi", "4.3.2-no-cards", "",
                "src\\hidden_map_blips.cpp", "#89C4FF",
                "M12,2 C7.8,2 4.5,5.3 4.5,9.5 C4.5,14.8 12,22 12,22 C12,22 19.5,14.8 19.5,9.5 C19.5,5.3 16.2,2 12,2 Z M12,12 A2.5,2.5 0 1,0 12,7 A2.5,2.5 0 1,0 12,12 Z", true,
                new[] {
                    new[] { "01", "零菜单开箱即用", "放入 mods 即可自动生效，不占用热键、不弹独立菜单、不修改迷雾，只在暂停大地图与小地图显示原生风格标点。" },
                    new[] { "02", "实时读取游戏完成进度", "覆盖 5 处 1010 壁画、45 处沉船、214 处稀有载具位及 45 处解谜/奇遇线索，已收集或已发现目标自动隐藏。" },
                    new[] { "03", "纯净原生数据源", "无卡精简版仅使用本机游戏 1.0.2.1 原生表与坐标，不含社区估算坐标或第三方图标素材。" }
                },
                "面向 GTA VI 1.0.2.1（Build 1794606036）；通过 ViceHook 动态读取基址，Vodka / Larp / Nerr / VIctory 通用。"
            ),
            new Module(
                "wanted-manager", "通缉管理", "自由探索一键清星、限时自动清星、警察无视与单次体征补给，支持热键急停。",
                "wuruoye.wanted-manager", "WantedManager.asi", "1.0.1", "",
                "src\\wanted_manager.cpp", "#FFAB84",
                "M12,1 L15.6,8 L23.3,9.1 L17.7,14.5 L19.1,22.3 L12,18.6 L4.9,22.3 L6.3,14.5 L0.7,9.1 L8.4,8 Z", true,
                new[] {
                    new[] { "01", "Kerosene → 扩展 → 通缉管理", "默认不接管通缉；自动清星与警察无视按需限时开启（30 秒 / 2 分钟 / 5 分钟），自动清星单轮最多触发 5 次。" },
                    new[] { "02", "急停与组合键", "默认按 Ctrl + Shift + End 立即停止所有临时辅助（菜单内也有效）；清星快捷键可在「按键与补给」中自定义。" },
                    new[] { "03", "安全边界", "不改全局通缉上限、不写存档；检测切人、读档或回调中断会自动暂停，任务中请先停用。" }
                },
                "纯原生 Native + Kerosene 1.1 扩展，不依赖启动器，退出游戏后临时开关不会持久化。"
            ),
            new Module(
                "save-studio", "现场快照管理", "10 槽探索现场位置记录、八方位高差直线引导、单级撤回，附独立副本校验工具。",
                "wuruoye.save-studio", "SaveStudio.asi", "3.0.0", "",
                "src\\save_studio.cpp", "#7FE3B2",
                "M3,2 H16 L22,8 V22 H3 Z M7,2 V9 H16 V2 M7,22 V14 H18 V22 M13,4 V7", false,
                new[] {
                    new[] { "01", "一键存到空位", "在 Kerosene → 扩展 → 存档管理 记录当前位置、朝向、角色与游戏时刻，最多 10 槽，支持 1～12 字命名。" },
                    new[] { "02", "八方位与高差直线引导", "开启引导后屏幕顶部显示方向、水平距离与上下高差（桥下/高架不误判），靠近目标 7 米内自动结束。" },
                    new[] { "03", "安全防损 + 离线副本校验", "写前双检 + 原子替换 + 单级撤销；附带 SaveArchive.exe 仅用于离线校验/归档已导出的 SARC 副本。" }
                },
                "现场快照只记录探索坐标，不回滚剧情任务；请勿与旧版 SaveAnywhere.asi 同时启用。"
            ),
            new Module(
                "always-non-lethal", "永远非致命", "8 处底层调用点钩子，全部致死伤害转为原生击晕（不死 NPC）并阻止邪恶值扣分。",
                "wuruoye.always-non-lethal", "AlwaysNonLethal.asi", "1.1.0", "",
                "src\\always_non_lethal.cpp", "#D8A6FF",
                "M12,2 L20,5 V11 C20,16.5 16.6,20.7 12,22 C7.4,20.7 4,16.5 4,11 V5 Z M9,12 L11.2,14.2 L15.5,9.8", false,
                new[] {
                    new[] { "01", "8 处近页跳板钩子", "拦截爆头瞬杀、致死扣血、倒地流血与死亡状态总闸，强制保持人类 NPC 在原生击晕态（DeathState=4），主角与动物照常放行。" },
                    new[] { "02", "阻止犯罪画像（邪恶值）降分", "拦截全部负向 Temperament 扣分，冲突击倒不再降低专业度或弹出负向图标，正向加分照常保留。" },
                    new[] { "03", "Kerosene 扩展实时开关", "可在 Kerosene → 扩展 → 杀人永远非致命 中随时切换生效范围（全部人类 NPC / 仅玩家）或临时关闭以配合强杀剧情任务。" }
                },
                "严格校验 16 条 1.0.2.1 特征字节后再挂钩，卸载时无损还原全部原始字节；跨启动器通用。"
            ),
        };
    }
}
