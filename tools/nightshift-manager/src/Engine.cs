using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace NightShift {
    internal sealed class Module {
        public readonly string Key, Name, Subtitle, Id, File, Version, Hash, MainSource, Accent, IconData;
        public readonly bool IconFilled;
        public readonly string[][] GuideRows;
        public readonly string FooterTip;

        public Module(string key, string name, string subtitle, string id, string file, string version,
                      string hash, string main, string accent, string iconData, bool iconFilled,
                      string[][] guideRows, string footerTip) {
            Key = key; Name = name; Subtitle = subtitle; Id = id; File = file; Version = version;
            Hash = hash; MainSource = main; Accent = accent; IconData = iconData; IconFilled = iconFilled;
            GuideRows = guideRows; FooterTip = footerTip;
        }
    }

    internal enum Slot { Missing, Installed, Paused, Unknown }
    internal enum Act { Install, Pause, Enable, Revert }

    internal sealed class State {
        public Slot Slot = Slot.Unknown;
        public bool Busy, Available, Host, SettingsKnown = true, Saved = true, Enabled = true;
        public string Error = "", Conflict = "", HostNote = "", LoadNote = "", History = "", LastBuild = "", Launcher = "";
        public string Caption {
            get {
                if (Slot == Slot.Installed && !SettingsKnown) return "已安装 · 设置未知";
                if (Slot == Slot.Installed) return Enabled ? "已安装" : "游戏内已关闭";
                if (Slot == Slot.Paused) return "已停用";
                if (Slot == Slot.Missing) return "未安装";
                return "需检查";
            }
        }
        public string Block(Act action) {
            if (Busy) return "游戏或启动器正在运行，退出后再操作。";
            if (Error != "") return Error;
            if (Slot == Slot.Unknown) return "本机存在未登记的同名文件，已跳过覆盖。";
            if (!SettingsKnown) return "扩展设置文件异常或被占用，请检查后再点「重新检测」。";
            if (action == Act.Revert && (Slot == Slot.Installed || Slot == Slot.Paused)) return "";
            if (action == Act.Pause && Slot == Slot.Installed) return "";
            if (!(action == Act.Install && Slot == Slot.Missing || action == Act.Enable && Slot == Slot.Paused))
                return "文件状态已变化，请重新检测。";
            if (!Available && action == Act.Install) return "发行包中缺少对应插件或校验不符，请完整解压。";
            if (!Host) return HostNote;
            if (Conflict != "") return Conflict;
            return "";
        }
        public Act Next { get { return Slot == Slot.Paused ? Act.Enable : Slot == Slot.Installed ? Act.Pause : Act.Install; } }
    }

    internal sealed class Engine {
        public readonly string Root, Package, Mods, Archive;
        readonly Func<bool> playing;

        public Engine(string gameOrModsDir, string pkg, Func<bool> check) {
            Root = NormalizeRoot(gameOrModsDir);
            Package = Path.GetFullPath(pkg);
            Mods = Path.Combine(Root, "mods");
            Archive = Path.Combine(Root, "mods-backup");
            playing = check;
        }

        public static string NormalizeRoot(string dir) {
            string full = Path.GetFullPath(dir).TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
            if (string.Equals(Path.GetFileName(full), "mods", StringComparison.OrdinalIgnoreCase)) {
                string parent = Path.GetDirectoryName(full);
                if (!string.IsNullOrEmpty(parent)) return parent;
            }
            return full;
        }

        public static string DetectDefaultGameDir(string configFile) {
            try {
                if (File.Exists(configFile)) {
                    string saved = File.ReadAllText(configFile, Encoding.UTF8).Trim();
                    if (!string.IsNullOrEmpty(saved) && Directory.Exists(saved)) {
                        return NormalizeRoot(saved);
                    }
                }
            } catch {}

            string profile = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
            string localApp = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            string[] candidates = {
                Path.Combine(profile, "game", "Vodka"),
                Path.Combine(profile, "game", "Larp-Turbo"),
                Path.Combine(profile, "game", "Larp"),
                Path.Combine(profile, "game", "Nerr"),
                Path.Combine(localApp, "victory"),
            };
            foreach (string c in candidates) {
                if (Directory.Exists(Path.Combine(c, "mods"))) return c;
            }
            foreach (string c in candidates) {
                if (Directory.Exists(c)) return c;
            }
            return candidates[0];
        }

        public static string DetectLauncherName(string root) {
            if (File.Exists(Path.Combine(root, "vodka.exe"))) return "Vodka";
            if (File.Exists(Path.Combine(root, "bin", "larp.exe")) || File.Exists(Path.Combine(root, "larp.exe"))) return "Larp";
            if (File.Exists(Path.Combine(root, "nerr.exe")) || File.Exists(Path.Combine(root, "bin", "nerr.exe"))) return "Nerr";
            string localVictory = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "victory");
            if (string.Equals(root, localVictory, StringComparison.OrdinalIgnoreCase)) return "VIctory";
            return "兼容层";
        }

        public static bool IsPlaying() {
            foreach (var name in new[] { "vodka", "vodka-launcher", "larp", "Larp-Turbo", "nerr", "victory", "GTAVI", "GTA6" }) {
                var list = Process.GetProcessesByName(name);
                foreach (Process process in list) process.Dispose();
                if (list.Length != 0) return true;
            }
            return false;
        }

        public string Source(Module mod) {
            string p1 = Path.Combine(Package, "plugins", mod.File);
            if (File.Exists(p1)) return p1;
            return Path.Combine(Package, mod.File);
        }
        public string Active(Module mod) { return Path.Combine(Mods, mod.File); }
        public string Paused(Module mod) { return Path.Combine(Archive, mod.File + ".paused"); }
        public string Code(Module mod) { return Path.Combine(Package, "mods", mod.Key, mod.MainSource); }

        public static void Guard(string path) {
            for (string cur = Path.GetFullPath(path); cur != null; cur = Path.GetDirectoryName(cur)) {
                try {
                    if ((File.GetAttributes(cur) & FileAttributes.ReparsePoint) != 0)
                        throw new IOException("路径包含链接或重定向，已停止操作。");
                } catch (FileNotFoundException) {} catch (DirectoryNotFoundException) {}
            }
        }

        public static string Hash(string path) {
            Guard(path);
            if (Directory.Exists(path)) throw new IOException("文件名与现有文件夹冲突。");
            if (!File.Exists(path)) return "";
            using (var input = File.OpenRead(path))
            using (var sha = SHA256.Create())
                return BitConverter.ToString(sha.ComputeHash(input)).Replace("-", "");
        }

        static bool HasFile(string path) {
            Guard(path);
            return File.Exists(path) && !Directory.Exists(path);
        }

        bool Identified(string file, Module mod) {
            Guard(file);
            if (new FileInfo(file).Length > (16 << 20)) return false;
            var image = Encoding.ASCII.GetString(File.ReadAllBytes(file));
            if (image.IndexOf(mod.Id, StringComparison.Ordinal) >= 0) return true;
            if (mod.Key == "save-studio" && image.IndexOf("wuruoye.save-anywhere", StringComparison.Ordinal) >= 0) return true;
            if (mod.Key == "wanted-manager" && image.IndexOf("wuruoye.quick-assist", StringComparison.Ordinal) >= 0) return true;
            return false;
        }

        string DetectConflict(Module mod) {
            foreach (string file in Directory.EnumerateFiles(Mods, "*.asi", SearchOption.TopDirectoryOnly)) {
                var name = Path.GetFileName(file);
                if (name.Equals(mod.File, StringComparison.OrdinalIgnoreCase) ||
                    name.Equals("Kerosene.asi", StringComparison.OrdinalIgnoreCase)) continue;
                if (mod.Key == "save-studio" &&
                    (name.Equals("SaveAnywhere.asi", StringComparison.OrdinalIgnoreCase) ||
                     name.Equals("SaveAnywhereLite.asi", StringComparison.OrdinalIgnoreCase)))
                    return "发现旧存档插件 " + name + "，请先移出 mods 并保留备份。";
                if (Identified(file, mod))
                    return name + " 内已有同类模块，请勿重复加载。";
            }
            return "";
        }

        string CheckLog(Module m, State subject) {
            var path = Path.Combine(Mods, "ViceHook.log");
            const string no = "近期日志中暂无这版扩展的加载记录。";
            try {
                Guard(path);
                if (!File.Exists(path)) return no;
                string state = no;
                string id = "[Kerosene] addon " + m.Id;
                using (var stream = File.Open(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) {
                    const int cap = 2 * 1024 * 1024;
                    if (stream.Length > cap) stream.Seek(-cap, SeekOrigin.End);
                    using (var reader = new StreamReader(stream, Encoding.UTF8)) {
                        string line;
                        int n = 0;
                        while ((line = reader.ReadLine()) != null && n < cap) {
                            n += line.Length + 1;
                            var sep = line.IndexOf(']');
                            if (sep < 0 || sep > 22 || !line.StartsWith("[", StringComparison.Ordinal)) continue;
                            line = line.Substring(sep + 1).TrimStart();
                            if (line.StartsWith("[Kerosene] v", StringComparison.Ordinal) && line.Contains(" ready (game ")) {
                                var build = Regex.Match(line, @"^\[Kerosene\] v[^ ]+ ready \(game (\d{1,12}), ViceHook ");
                                if (build.Success) {
                                    subject.LastBuild = build.Groups[1].Value;
                                    state = no;
                                }
                                continue;
                            }
                            if (!line.StartsWith(id, StringComparison.Ordinal)) continue;
                            if (line.Contains(": loaded"))
                                state = "近期日志：该扩展已成功注册到 Kerosene。";
                            else if (line.Contains("switched off"))
                                state = "近期日志：扩展曾被关闭，可在 Kerosene「扩展设置」中重新打开。";
                            else if (line.Contains("rejected") || line.Contains("kerosene_addon_init"))
                                state = "近期日志：扩展曾初始化失败，请核对游戏版本 1.0.2.1 与前置。";
                        }
                    }
                }
                return state;
            } catch (IOException) { return "暂时无法读取 ViceHook.log。"; }
              catch (UnauthorizedAccessException) { return "没有读取 ViceHook.log 的权限。"; }
        }

        void ReadSettings(Module mod, State s) {
            var settings = Path.Combine(Mods, "Kerosene", "settings.ini");
            Guard(settings);
            if (Directory.Exists(settings)) { s.SettingsKnown = false; return; }
            if (!File.Exists(settings)) return;
            if (new FileInfo(settings).Length > (1 << 20)) { s.SettingsKnown = false; return; }
            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (string line in File.ReadLines(settings)) {
                int sep = line.IndexOf('=');
                if (sep < 0) continue;
                string key = line.Substring(0, sep).Trim(), val = line.Substring(sep + 1).Trim();
                if (key != "addons_enabled" && key != "addon_save_values" && key != "addon_disabled") continue;
                if (!seen.Add(key)) s.SettingsKnown = false;
                if (key != "addon_disabled" && val != "0" && val != "1") s.SettingsKnown = false;
                if (key == "addons_enabled" && val == "0") s.Enabled = false;
                if (key == "addon_save_values" && val == "0") s.Saved = false;
                if (key == "addon_disabled")
                    foreach (string id in val.Split(','))
                        if (id.Trim().Equals(mod.Id, StringComparison.OrdinalIgnoreCase)) s.Enabled = false;
            }
        }

        public State Read(Module mod) {
            var s = new State();
            try {
                s.Busy = playing();
                s.Launcher = DetectLauncherName(Root);
                bool hasHash = Regex.IsMatch(mod.Hash, "^[0-9A-F]{64}$");
                string srcHash = Hash(Source(mod));
                s.Available = srcHash != "" && (!hasHash || srcHash == mod.Hash);
                string targetHash = hasHash ? mod.Hash : srcHash;

                Guard(Root); Guard(Mods); Guard(Archive);
                if (!Directory.Exists(Mods))
                    throw new IOException("未找到 mods 目录，请点右上角「选择目录」指向你的 Vodka / Larp / Nerr / VIctory 目录。");

                bool hasVice = HasFile(Path.Combine(Mods, "ViceHook.dll"));
                bool hasKero = HasFile(Path.Combine(Mods, "Kerosene.asi"));
                s.Host = hasVice && hasKero;
                s.HostNote = s.Host
                    ? s.Launcher + "  ·  ViceHook + Kerosene 已就绪"
                    : (!hasVice && !hasKero ? "缺少 ViceHook.dll 与 Kerosene.asi" :
                       !hasVice ? "缺少 ViceHook.dll（请先安装上游 ViceHook 0.3.2+）" :
                       "缺少 Kerosene.asi（请先安装上游 Kerosene 0.10.1+）") + "。";

                var a = Hash(Active(mod));
                var p = Hash(Paused(mod));
                if (a == "" && p == "") s.Slot = Slot.Missing;
                else if (targetHash == "" || (a != "" && p != "") || (a != "" ? a : p) != targetHash)
                    throw new IOException("目标位置已存在不同版本或重复副本，为保护原文件已跳过覆盖。");
                else s.Slot = a == "" ? Slot.Paused : Slot.Installed;

                if (!Directory.Exists(Archive) && File.Exists(Archive))
                    throw new IOException("备份目录名 mods-backup 被同名文件占用。");

                s.Conflict = DetectConflict(mod);
                try { ReadSettings(mod, s); }
                catch (IOException) { s.SettingsKnown = false; }
                catch (UnauthorizedAccessException) { s.SettingsKnown = false; }

                var history = CheckLog(mod, s);
                if (s.Slot == Slot.Installed) s.History = history;
                if (s.Host && s.LastBuild != "" && s.LastBuild != "1794606036") {
                    s.Host = false;
                    s.HostNote = "最近日志的游戏构建号为 " + s.LastBuild + "，本套插件面向 1.0.2.1（1794606036）。";
                }
                if (!s.SettingsKnown) s.LoadNote = "无法解析 Kerosene/settings.ini，请进游戏核对「扩展设置」。";
                else if (!s.Enabled) s.LoadNote = "该扩展在 Kerosene 中处于关闭状态，请在游戏内「扩展设置」开启。";
                else if (!s.Saved) s.LoadNote = "Kerosene 已关闭「保存扩展数值」，重启后设置将恢复默认。";
            } catch (Exception ex) {
                s.Error = "检查未通过：" + Explain(ex);
            }
            return s;
        }

        public static string Explain(Exception ex) {
            var io = ex as IOException;
            if (ex is UnauthorizedAccessException) return "当前账户没有写入权限，请检查文件夹权限。";
            if (io != null) {
                switch (io.HResult & 65535) {
                    case 5: return "拒绝访问目标目录，请先核对权限。";
                    case 32: case 33: return "文件正被游戏或其他程序占用，请先关闭后重试。";
                    case 80: case 183: return "目标文件已存在，已停止覆盖，请重新检测。";
                    case 112: case 39: return "磁盘空间不足。";
                    case 206: return "路径过长，请将发行包移到更短的目录。";
                }
            }
            return ex.Message;
        }

        public string Fingerprint(Module mod) {
            var settings = Path.Combine(Mods, "Kerosene", "settings.ini");
            var log = Path.Combine(Mods, "ViceHook.log");
            Guard(settings); Guard(log);
            var meta = new FileInfo(log);
            string run = meta.Exists ? meta.Length + ":" + meta.LastWriteTimeUtc.Ticks : "no-log";
            return string.Join("|", Root, Hash(settings), HasFile(Path.Combine(Mods, "Kerosene.asi")),
                               HasFile(Path.Combine(Mods, "ViceHook.dll")),
                               Hash(Active(mod)), Hash(Paused(mod)), Hash(Source(mod)), run);
        }

        void CheckPreview(Module mod, string preview) {
            if (preview != Fingerprint(mod))
                throw new IOException("预览后目标文件或运行状态已变化，请重新检测并预览。");
        }

        public string Apply(Module mod, Act action, Slot expected, string preview) {
            using (var mutex = new System.Threading.Mutex(false, @"Local\NightShift.Mods.Once")) {
                try { if (!mutex.WaitOne(0)) throw new IOException("另一个管理器窗口正在操作，请稍候。"); }
                catch (System.Threading.AbandonedMutexException) {}
                try {
                    var now = Read(mod);
                    if (now.Slot != expected) throw new IOException("文件状态已变化，请刷新后重试。");
                    string block = now.Block(action);
                    if (block != "") throw new IOException(block);
                    CheckPreview(mod, preview);
                    return Commit(mod, action, expected, preview);
                } finally { mutex.ReleaseMutex(); }
            }
        }

        string Commit(Module mod, Act action, Slot expected, string preview) {
            var active = Active(mod);
            var paused = Paused(mod);
            string expectedHash = Regex.IsMatch(mod.Hash, "^[0-9A-F]{64}$") ? mod.Hash : Hash(Source(mod));
            var safeName = mod.File + "." + DateTime.UtcNow.ToString("yyyyMMdd-HHmmss") + "-" + Guid.NewGuid().ToString("N").Substring(0, 8);
            string from = action == Act.Install ? Path.Combine(Archive, safeName + ".stage") : expected == Slot.Paused ? paused : active;
            string to = action == Act.Revert ? Path.Combine(Archive, safeName + ".bak") : action == Act.Pause ? paused : active;
            Guard(to); Guard(from);
            Directory.CreateDirectory(Archive);
            Guard(Archive);
            if (action == Act.Install) {
                File.Copy(Source(mod), from, false);
            }
            try {
                if (Hash(from) != expectedHash) throw new IOException("文件 SHA-256 校验未通过，已中止。");
                if (playing()) throw new IOException("检测到游戏启动，已中止。");
                CheckPreview(mod, preview);
                Guard(to); Guard(from);
                File.Move(from, to);
                if (Hash(to) != expectedHash || File.Exists(from))
                    throw new IOException("写入后校验未通过，请检查目标目录。");
                return to;
            } finally {
                if (action == Act.Install && File.Exists(from)) {
                    try { File.Delete(from); } catch {}
                }
            }
        }
    }
}
