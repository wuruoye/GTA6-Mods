using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Markup;
using System.Windows.Media;
using Forms = System.Windows.Forms;

[assembly: AssemblyTitle("NightShift Mod Manager")]
[assembly: AssemblyDescription("Cross-launcher GTA VI (1.0.2.1) Mod Manager for Vodka, Larp, Nerr and VIctory")]
[assembly: AssemblyVersion("1.1.0.0")]
[assembly: AssemblyFileVersion("1.1.0.0")]

namespace NightShift {
    internal sealed class View {
        public readonly Window Win;
        Engine engine;
        readonly string configPath;
        readonly Module[] modules;
        readonly State[] states;
        readonly Button[] navButtons;
        readonly TextBlock[] navCaptions;
        int current, tab;
        Slot from;
        Act pending;
        string feedback = "", previewStamp = "";
        bool failure;

        Module M { get { return modules[current]; } }
        State S { get { return states[current]; } }
        public T Get<T>(string id) where T : FrameworkElement { return (T)Win.FindName(id); }
        static Brush Ink(string c) { return (Brush)new BrushConverter().ConvertFromString(c); }
        void Put(string id, string value) { Get<TextBlock>(id).Text = value; }
        void Click(string id, Action handle) { Get<Button>(id).Click += delegate { handle(); }; }

        void Msg(string text, bool bad) {
            Put("Notice", text);
            Get<TextBlock>("Notice").Foreground = Ink(bad ? "#FFCAA7" : "#B5E8E0");
            Get<Border>("NoticeBar").Background = Ink(bad ? "#392E2B" : "#19353D");
        }

        public View(Engine host, Module[] items, string cfgPath) {
            engine = host;
            modules = items;
            configPath = cfgPath;
            states = new State[items.Length];
            navButtons = new Button[items.Length];
            navCaptions = new TextBlock[items.Length];

            using (var raw = Assembly.GetExecutingAssembly().GetManifestResourceStream("Main.xaml"))
                Win = (Window)XamlReader.Load(raw);
            Win.MaxHeight = Math.Max(Win.MinHeight, SystemParameters.WorkArea.Height);
            Win.MaxWidth = Math.Max(Win.MinWidth, SystemParameters.WorkArea.Width);

            BuildSidebar();
            Click("Guide", delegate { Page(0); });
            Click("Diagnosis", delegate { Page(1); });
            Click("Files", delegate { Page(2); });
            Click("BrowseDir", BrowseDirectory);
            Click("Refresh", delegate { feedback = ""; failure = false; Refresh(); });
            Click("ShowMods", delegate { Reveal(engine.Mods, false); });
            Click("Preview", delegate { Preview(S.Next); });
            Click("Undo", delegate { Preview(Act.Revert); });
            Click("Cancel", ClosePreview);
            Click("Apply", Apply);

            Win.Activated += delegate { if (!InPreview) { feedback = ""; Refresh(); } };
            Win.PreviewKeyDown += delegate(object sender, KeyEventArgs ev) {
                if (InPreview && ev.Key == Key.Escape) { ClosePreview(); ev.Handled = true; }
                else if (!InPreview && Keyboard.Modifiers == ModifierKeys.Control && ev.Key >= Key.D1 && ev.Key <= Key.D9) {
                    int idx = (int)(ev.Key - Key.D1);
                    if (idx >= 0 && idx < modules.Length) {
                        Select(idx);
                        navButtons[idx].Focus();
                        ev.Handled = true;
                    }
                } else if (!InPreview && ev.Key == Key.F5) {
                    feedback = ""; Refresh(); ev.Handled = true;
                }
            };
            Refresh();
        }

        void BuildSidebar() {
            var list = Get<StackPanel>("ModuleList");
            list.Children.Clear();
            var entryStyle = (Style)Win.FindResource("entry");
            for (int i = 0; i < modules.Length; ++i) {
                int idx = i;
                var m = modules[i];
                var btn = new Button {
                    Style = entryStyle,
                    ToolTip = "Ctrl + " + (i + 1) + "  " + m.Name,
                };
                var grid = new Grid();
                grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(32) });
                grid.ColumnDefinitions.Add(new ColumnDefinition());
                grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(14) });

                var icon = new System.Windows.Shapes.Path {
                    Width = 20, Height = 20, Stretch = Stretch.Uniform,
                    Data = Geometry.Parse(m.IconData),
                    HorizontalAlignment = HorizontalAlignment.Left,
                    VerticalAlignment = VerticalAlignment.Center
                };
                if (m.IconFilled) {
                    icon.Fill = Ink(m.Accent);
                } else {
                    icon.Stroke = Ink(m.Accent);
                    icon.StrokeThickness = 1.8;
                    icon.StrokeLineJoin = PenLineJoin.Round;
                }
                grid.Children.Add(icon);

                var labels = new StackPanel();
                Grid.SetColumn(labels, 1);
                labels.Children.Add(new TextBlock { Text = m.Name, FontSize = 15, FontWeight = FontWeights.Bold });
                var cap = new TextBlock { FontSize = 12, Margin = new Thickness(0, 3, 0, 0), Foreground = Ink("#BBCAD6") };
                labels.Children.Add(cap);
                grid.Children.Add(labels);

                var arrow = new System.Windows.Shapes.Path {
                    Stroke = Ink("#BFD4D8"), StrokeThickness = 1.5,
                    VerticalAlignment = VerticalAlignment.Center,
                    Data = Geometry.Parse("M0,0 L5,5 L0,10")
                };
                Grid.SetColumn(arrow, 2);
                grid.Children.Add(arrow);

                btn.Content = grid;
                btn.Click += delegate { Select(idx); };
                navButtons[i] = btn;
                navCaptions[i] = cap;
                list.Children.Add(btn);
            }
        }

        void BrowseDirectory() {
            using (var dlg = new Forms.FolderBrowserDialog()) {
                dlg.Description = "选择 GTA VI 兼容层根目录（如 Vodka / Larp-Turbo / Nerr / %LOCALAPPDATA%\\victory）或其 mods 文件夹";
                dlg.ShowNewFolderButton = false;
                if (Directory.Exists(engine.Root)) dlg.SelectedPath = engine.Root;
                if (dlg.ShowDialog() != Forms.DialogResult.OK || string.IsNullOrWhiteSpace(dlg.SelectedPath)) return;
                string normalized = Engine.NormalizeRoot(dlg.SelectedPath);
                engine = new Engine(normalized, engine.Package, Engine.IsPlaying);
                try { File.WriteAllText(configPath, normalized, Encoding.UTF8); } catch {}
                feedback = "已切换目标目录：" + engine.Mods;
                failure = false;
                Refresh();
            }
        }

        public void Select(int i) { current = i; tab = 0; feedback = ""; Refresh(); Get<ScrollViewer>("Scroller").ScrollToHome(); }
        public void Page(int i) { tab = i; feedback = ""; Render(); }

        public void Refresh() {
            for (int i = 0; i < modules.Length; ++i) states[i] = engine.Read(modules[i]);
            Render();
        }

        public void Row(string number, string head, string detail) {
            var row = new Grid { Margin = new Thickness(0, 7, 0, 7) };
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(36) });
            row.ColumnDefinitions.Add(new ColumnDefinition());
            var mark = new TextBlock {
                Text = number, Foreground = Ink(M.Accent),
                FontFamily = new FontFamily("Segoe UI Semibold"), FontSize = 13, Margin = new Thickness(0, 1, 0, 0)
            };
            var copy = new StackPanel();
            Grid.SetColumn(copy, 1);
            copy.Children.Add(new TextBlock { Text = head, FontWeight = FontWeights.SemiBold, FontSize = 14, TextWrapping = TextWrapping.Wrap });
            copy.Children.Add(new TextBlock { Text = detail, Style = (Style)Win.FindResource("sub"), Margin = new Thickness(0, 3, 0, 0) });
            row.Children.Add(mark);
            row.Children.Add(copy);
            Get<StackPanel>("ContentArea").Children.Add(row);
        }

        void Reveal(string path, bool edit) {
            try {
                Engine.Guard(path);
                bool dir = Directory.Exists(path);
                if (!dir && !File.Exists(path)) throw new IOException("找不到目标文件或目录。");
                var cmd = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows), edit ? "System32\\notepad.exe" : "explorer.exe");
                var args = (edit || dir ? "" : "/select,") + "\"" + path + "\"";
                Process.Start(new ProcessStartInfo(cmd, args) { UseShellExecute = false });
            } catch (Exception e) { Msg(e.Message, true); }
        }

        void FileButton(StackPanel pane, string label, string file, bool edit) {
            var b = new Button {
                Content = label, Margin = new Thickness(0, 5, 7, 4),
                IsEnabled = File.Exists(file) || Directory.Exists(file),
                FontSize = 13, Padding = new Thickness(13, 8, 13, 8), ToolTip = file
            };
            b.Click += delegate { Reveal(file, edit); };
            pane.Children.Add(b);
        }

        string ArchiveTool {
            get {
                string p1 = Path.Combine(engine.Package, "tools", "save", "SaveArchive.exe");
                if (File.Exists(p1)) return p1;
                return Path.Combine(engine.Package, "save", "SaveArchive.exe");
            }
        }

        void StartArchive() {
            try {
                if (!File.Exists(ArchiveTool)) { Msg("未在发行包中找到 SaveArchive.exe。", true); return; }
                Process.Start(new ProcessStartInfo(ArchiveTool) {
                    UseShellExecute = false,
                    WorkingDirectory = Path.GetDirectoryName(ArchiveTool)
                });
            } catch (Exception ex) { Msg(Engine.Explain(ex), true); }
        }

        void ChooseButton(Button b, bool selected, bool nav) {
            b.Foreground = Ink(selected ? "#F1FAFF" : "#B0BECD");
            b.Background = Ink(selected ? (nav ? "#273B46" : "#283948") : "Transparent");
            b.BorderBrush = Ink(selected && nav ? "#49707A" : "Transparent");
            b.FontWeight = selected && !nav ? FontWeights.SemiBold : FontWeights.Normal;
        }

        public void Render() {
            var state = S;
            var mod = M;
            Put("Game", state.Busy ? "游戏运行中 · 只读" : "游戏未运行");
            Get<System.Windows.Shapes.Ellipse>("Dot").Fill = Ink(state.Busy ? "#FFB98C" : "#74E1D0");

            for (int i = 0; i < modules.Length; ++i) {
                navCaptions[i].Text = states[i].Caption;
                ChooseButton(navButtons[i], i == current, true);
            }

            Put("Host", state.Host ? state.Launcher + " 环境已就绪" : "运行环境待检查");
            Put("Version", state.Host ? "GTA VI 1.0.2.1 (1794606036)\nViceHook + Kerosene 1.1" : "请查看「安装检查」或切换目录");
            Put("Dir", "目标目录    " + engine.Mods);
            Get<TextBlock>("Dir").ToolTip = engine.Mods;

            ChooseButton(Get<Button>("Guide"), tab == 0, false);
            ChooseButton(Get<Button>("Diagnosis"), tab == 1, false);
            ChooseButton(Get<Button>("Files"), tab == 2, false);

            Put("ModuleName", mod.Name);
            Put("ModuleVersion", "v" + mod.Version);
            Put("Description", mod.Subtitle);

            var block = state.Block(state.Next);
            var primary = Get<Button>("Preview");
            primary.Content = "预览" + Verb(state.Next);
            primary.IsEnabled = block == "";
            primary.ToolTip = block == "" ? "先预览变更路径和 SHA-256，确认后才写入磁盘。" : block;

            var undo = Get<Button>("Undo");
            undo.Visibility = state.Slot == Slot.Installed || state.Slot == Slot.Paused ? Visibility.Visible : Visibility.Collapsed;
            undo.IsEnabled = state.Block(Act.Revert) == "";
            Get<Button>("ShowMods").IsEnabled = Directory.Exists(engine.Mods);

            var panel = Get<StackPanel>("ContentArea");
            panel.Children.Clear();

            if (tab == 0) {
                foreach (var r in mod.GuideRows) Row(r[0], r[1], r[2]);
            } else if (tab == 1) {
                Row("01", state.Slot == Slot.Unknown ? "本机文件待核对" : state.Caption + "  ·  " + mod.File,
                    state.Error != "" ? state.Error :
                    state.Available ? "发行文件 SHA-256 校验通过。当前安装状态以磁盘为准。" : "发行包 plugins 目录缺少对应 .asi 或摘要不符。");
                Row("02", state.HostNote != "" ? state.HostNote : "运行环境未就绪",
                    state.Conflict != "" ? state.Conflict :
                    state.LoadNote != "" ? state.LoadNote : "在游戏内 Kerosene「扩展设置」可随时启用或关闭单个模块。");
                Row("03", "安全停用与回退",
                    "停用会将插件移至 mods-backup\\*.paused 以便一键恢复；撤销安装则保留带时间戳的 .bak 备份，均不删除玩家配置与快照。");
            } else {
                Row("01", "插件文件：" + mod.File,
                    "手动安装只需将该文件复制到兼容层的 mods 目录；源码与构建说明位于 GitHub 仓库 wuruoye/GTA6-Mods。");
                Row("02", "目标目录与备份",
                    "当前目标：" + engine.Mods + "；备份目录：" + engine.Archive + "。");
                var buttons = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(36, 4, 0, 0) };
                FileButton(buttons, "打开插件目录", Path.Combine(engine.Package, "plugins"), false);
                FileButton(buttons, "打开 mods 目录", engine.Mods, false);
                if (File.Exists(engine.Code(mod))) FileButton(buttons, "查看源码", engine.Code(mod), true);
                if (mod.Key == "save-studio" && File.Exists(ArchiveTool)) {
                    var archive = new Button {
                        Content = "检查存档副本", FontSize = 13,
                        Padding = new Thickness(13, 8, 13, 8), Margin = new Thickness(0, 5, 7, 4),
                        ToolTip = "启动离线 SARC0015 副本校验归档工具（SaveArchive.exe）"
                    };
                    archive.Click += delegate { StartArchive(); };
                    buttons.Children.Add(archive);
                }
                panel.Children.Add(buttons);
            }

            if (feedback != "") Msg(feedback, failure);
            else if (state.Error != "") Msg(state.Error, true);
            else if (state.Conflict != "") Msg(state.Conflict, true);
            else if (block != "" && !state.Busy) Msg(block, true);
            else if (!state.Host && state.HostNote != "") Msg(state.HostNote, true);
            else if (state.LoadNote != "") Msg(state.LoadNote, true);
            else if (tab == 1 && state.History != "") Msg(state.History, false);
            else Msg(mod.FooterTip, false);
        }

        static string Verb(Act a) { return a == Act.Install ? "安装" : a == Act.Revert ? "撤销安装" : a == Act.Enable ? "启用" : "停用"; }
        public bool InPreview { get { return Get<Grid>("Overlay").Visibility == Visibility.Visible; } }

        public void Preview(Act action) {
            Refresh();
            string reason = S.Block(action);
            if (reason != "") { Msg(reason, true); return; }
            try { previewStamp = engine.Fingerprint(M); } catch (Exception ex) { Msg(Engine.Explain(ex), true); return; }
            pending = action;
            from = S.Slot;
            string digest = M.Hash != "" ? M.Hash : Engine.Hash(engine.Source(M));
            Put("ConfirmTitle", Verb(action) + "预览  ·  " + M.Name);
            Put("ConfirmSummary",
                action == Act.Install ? "将 " + M.File + " 写入目标 mods 目录。重启游戏即可加载。" :
                action == Act.Pause ? "将 " + M.File + " 移出 mods 至 mods-backup\\*.paused，之后可随时一键重新启用。" :
                action == Act.Enable ? "将已停用的 " + M.File + " 移回 mods 目录，下次启动游戏时生效。" :
                "将 " + M.File + " 移入 mods-backup 并保留 .bak 备份。玩家设置、快照与历史归档不受影响。");
            Put("PathLabel", action == Act.Revert ? "备份目录" : "目标文件");
            Put("PathValue", action == Act.Revert ? engine.Archive : action == Act.Pause ? engine.Paused(M) : engine.Active(M));
            Put("Digest", digest);
            Put("ConfirmHint", "尚未写入任何文件。此操作仅处理当前选中的单个 .asi 插件，不会修改前置框架或剧情存档。");
            Get<Button>("Apply").Content = "确认" + Verb(action);
            Get<ScrollViewer>("Scroller").IsEnabled = false;
            Get<Grid>("Overlay").Visibility = Visibility.Visible;
            Get<Button>("Cancel").Focus();
        }

        public void ClosePreview() {
            Get<Grid>("Overlay").Visibility = Visibility.Collapsed;
            Get<ScrollViewer>("Scroller").IsEnabled = true;
            Get<Button>("Preview").Focus();
        }

        public void Apply() {
            if (!InPreview) return;
            ClosePreview();
            try {
                var path = engine.Apply(M, pending, from, previewStamp);
                feedback = Verb(pending) + "完成，文件校验通过。" +
                    (pending == Act.Revert ? "备份位置：" + path :
                     pending == Act.Pause ? "可随时重新启用。" : "下次启动游戏后生效。");
                failure = false;
            } catch (Exception ex) {
                feedback = Engine.Explain(ex);
                failure = true;
            }
            Refresh();
        }
    }

    internal static class Program {
        [STAThread]
        public static int Main(string[] args) {
            try {
                string baseDir = AppDomain.CurrentDomain.BaseDirectory;
                string cfgPath = Path.Combine(baseDir, "nightshift.cfg");
                string gameDir = Engine.DetectDefaultGameDir(cfgPath);
                bool checkMode = false;

                for (int i = 0; i < args.Length; ++i) {
                    if (args[i] == "--check") {
                        checkMode = true;
                    } else if (args[i] == "--game-dir" && i + 1 < args.Length) {
                        gameDir = args[++i];
                    } else {
                        Console.Error.WriteLine("Usage: NightShiftModManager.exe [--check] [--game-dir <path>]");
                        return 2;
                    }
                }

                var runtime = new Engine(gameDir, baseDir, Engine.IsPlaying);
                if (checkMode) {
                    int result = 0;
                    foreach (var m in Catalog.All) {
                        var s = runtime.Read(m);
                        var warn = s.Block(s.Next);
                        var line = m.Key + " | " + m.Name + " | " + s.Caption + " | " +
                                   (s.Available ? "OK" : "MISSING") + " | " + s.HostNote + " | " + warn;
                        var encoded = Encoding.UTF8.GetBytes(line + Environment.NewLine);
                        Console.OpenStandardOutput().Write(encoded, 0, encoded.Length);
                        if (!s.Available || !s.Host || s.Error != "" || s.Conflict != "" || !s.SettingsKnown) result = 3;
                    }
                    return result;
                }

                var app = new Application();
                var window = new View(runtime, Catalog.All, cfgPath);
                return app.Run(window.Win);
            } catch (Exception ex) {
                if (args.Length == 0)
                    MessageBox.Show(ex.Message, "NightShift Mod Manager", MessageBoxButton.OK, MessageBoxImage.Warning);
                else
                    Console.Error.WriteLine(ex.Message);
                return 1;
            }
        }
    }
}
