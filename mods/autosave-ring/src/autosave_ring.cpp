// AutosaveRing.asi v2.0.0 - GTA VI 1.0.2.1 (Vodka / Larp / Nerr / VIctory + ViceHook + Kerosene 1.1)
// Independent 30-slot autosave history manager:
// 1. Hooks host executable IAT (SetFileInformationByHandle / MoveFileExW) to intercept
//    every atomic SARC0015 autosave commit (v<N>.new -> v<N>) in real time.
// 2. Never modifies any game save slot (SARC0000..SARC0015) during gameplay; archives the
//    newest 30 autosaves atomically under mods\Kerosene\addons\wuruoye.autosave-ring\history\.
// 3. Registers a Kerosene 1.1 F4 page ("自动存档历史") to browse all 30 archived autosaves
//    and safely restore any chosen entry back into SARC0015 (with two-press confirmation and
//    automatic pre-restore safety capture of the current autosave), leaving SARC0000..SARC0014 untouched.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <kerosene_addon.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <cwctype>
#include <string>
#include <vector>

namespace {

constexpr char kAddonId[] = "wuruoye.autosave-ring";
constexpr char kAddonName[] = "自动存档历史";
constexpr char kAddonVersion[] = "2.0.0";

constexpr size_t kArchiveMaxKeep = 30;
constexpr uint64_t kConfirmWindowMs = 6000;
constexpr DWORD kHeaderBlobSize = 296;
constexpr size_t kMinDataBlobSize = 0x180;
constexpr size_t kHeaderTsOffset = 0x10;
constexpr size_t kHeaderTitleOffset = 0x24;

using SetFileInfoFn = BOOL(WINAPI*)(HANDLE, FILE_INFO_BY_HANDLE_CLASS, LPVOID, DWORD);
using MoveFileExWFn = BOOL(WINAPI*)(LPCWSTR, LPCWSTR, DWORD);

struct PatchedSlot {
    void** iatEntry = nullptr;
    void* original = nullptr;
};

struct ArchiveEntry {
    std::wstring folderName;
    std::wstring fullPath;
    uint64_t verNum = 0;
    uint64_t ts64 = 0;
    std::string timeShort;   // "MM-DD HH:MM"
    std::string timeFull;    // "YYYY-MM-DD HH:MM:SS"
    std::string titleUtf8;
};

SRWLOCK g_workLock = SRWLOCK_INIT;
SRWLOCK g_uiLock = SRWLOCK_INIT;
std::atomic<bool> g_shuttingDown{false};
std::atomic<LONG> g_activeCalls{0};
thread_local bool g_inHook = false;

SetFileInfoFn g_origSetFileInfo = nullptr;
MoveFileExWFn g_origMoveFileExW = nullptr;
std::vector<PatchedSlot> g_patchedSlots;

std::wstring g_modsDir;
std::wstring g_logPath;
std::wstring g_addonDataDir;
std::wstring g_cachedScidDir;

uint64_t g_lastArchivedVer = 0;
uint64_t g_lastArchivedTs = 0;
uint64_t g_lastArchivedSize = 0;

// Kerosene 1.1 UI state (all Kerosene API calls stay strictly on UI fiber; disk I/O runs via post_job)
const KeroseneApiV1* g_api = nullptr;
void* g_ctx = nullptr;
KeroMenu g_rootMenu = 0;
int32_t g_menuOpenedSub = 0;

std::atomic<bool> g_historyDirty{false};
std::atomic<bool> g_scanRunning{false};
std::atomic<bool> g_jobRunning{false};
std::atomic<bool> g_uiNeedsRebuild{false};
std::atomic<int> g_cachedArchiveCount{0};

std::vector<ArchiveEntry> g_uiEntries;
std::string g_pendingNotify;

// Two-press confirmation state (UI fiber only)
std::wstring g_armedFolder;
uint64_t g_armedUntilTick = 0;

// Worker request payload (protected by g_uiLock)
std::wstring g_restoreReqPath;
std::string g_restoreReqSummary;

struct ActiveCallGuard {
    ActiveCallGuard() { g_activeCalls.fetch_add(1, std::memory_order_acquire); }
    ~ActiveCallGuard() { g_activeCalls.fetch_sub(1, std::memory_order_release); }
};

struct ReentrancyGuard {
    bool prev;
    ReentrancyGuard() : prev(g_inHook) { g_inHook = true; }
    ~ReentrancyGuard() { g_inHook = prev; }
};

std::string wideToUtf8(const std::wstring& ws) {
    if (ws.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, ws.data(), (int)ws.size(), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out((size_t)len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), (int)ws.size(), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out((size_t)len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), len);
    return out;
}

void writeLogLine(const char* level, const std::string& msg) {
    if (g_logPath.empty()) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char prefix[64];
    std::snprintf(prefix, sizeof(prefix), "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [%s] ",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, level);
    std::string line = std::string(prefix) + msg + "\r\n";

    HANDLE h = CreateFileW(g_logPath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(h, line.data(), (DWORD)line.size(), &written, nullptr);
        CloseHandle(h);
    }
}

void ensureDirRecursive(const std::wstring& dir) {
    if (dir.empty()) return;
    DWORD attrs = GetFileAttributesW(dir.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) return;
    size_t pos = dir.find_last_of(L"\\/");
    if (pos != std::wstring::npos && pos > 2) {
        ensureDirRecursive(dir.substr(0, pos));
    }
    CreateDirectoryW(dir.c_str(), nullptr);
}

void initPaths() {
    wchar_t buf[MAX_PATH * 2]{};
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    DWORD n = 0;
    if (vh) {
        n = GetModuleFileNameW(vh, buf, (DWORD)(sizeof(buf) / sizeof(buf[0]) - 1));
    }
    if (n == 0) {
        n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0]) - 1));
    }
    if (n == 0) return;
    std::wstring path(buf, n);
    size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        path.resize(slash);
    }
    g_modsDir = path;
    g_logPath = g_modsDir + L"\\AutosaveRing.log";
    g_addonDataDir = g_modsDir + L"\\Kerosene\\addons\\wuruoye.autosave-ring";
}

uint64_t fnv1a64(const std::string& s) {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (unsigned char c : s) {
        h ^= (uint64_t)c;
        h *= 0x100000001b3ULL;
    }
    return h;
}

std::wstring makeContainerFolderName(const std::string& containerName) {
    uint64_t h = fnv1a64(containerName);
    wchar_t buf[64];
    std::swprintf(buf, sizeof(buf) / sizeof(buf[0]), L"%hs~%016llx", containerName.c_str(), (unsigned long long)h);
    return std::wstring(buf);
}

std::wstring stripExtendedPrefix(std::wstring p) {
    if (p.rfind(L"\\\\?\\UNC\\", 0) == 0) return L"\\\\" + p.substr(8);
    if (p.rfind(L"\\\\?\\", 0) == 0) return p.substr(4);
    return p;
}

bool startsWithCaseInsensitive(const std::wstring& s, const wchar_t* prefix) {
    size_t i = 0;
    for (; prefix[i] != L'\0'; ++i) {
        if (i >= s.size()) return false;
        if (std::towlower(s[i]) != std::towlower(prefix[i])) return false;
    }
    return true;
}

bool equalsCaseInsensitiveAscii(const char* a, const char* b) {
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

bool parseVersionNumber(const std::wstring& name, uint64_t& outNum) {
    if (name.size() < 2 || name[0] != L'v' || name[1] == L'0') return false;
    uint64_t v = 0;
    for (size_t i = 1; i < name.size(); ++i) {
        if (name[i] < L'0' || name[i] > L'9') return false;
        v = v * 10 + (uint64_t)(name[i] - L'0');
    }
    outNum = v;
    return v > 0;
}

bool fileExistsNonEmpty(const std::wstring& path, uint64_t& outSize) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) return false;
    if ((fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) return false;
    uint64_t sz = ((uint64_t)fad.nFileSizeHigh << 32) | (uint64_t)fad.nFileSizeLow;
    outSize = sz;
    return sz > 0;
}

bool readFileBytes(const std::wstring& path, std::vector<uint8_t>& out, size_t maxBytes) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER li{};
    if (!GetFileSizeEx(h, &li) || li.QuadPart <= 0) {
        CloseHandle(h);
        return false;
    }
    size_t toRead = (size_t)li.QuadPart;
    if (maxBytes > 0 && toRead > maxBytes) toRead = maxBytes;
    out.resize(toRead);
    DWORD rd = 0;
    BOOL ok = ReadFile(h, out.data(), (DWORD)toRead, &rd, nullptr);
    CloseHandle(h);
    return ok && rd == toRead;
}

bool writeFileBytesSync(const std::wstring& path, const void* data, size_t size) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(h, data, (DWORD)size, &written, nullptr);
    if (ok) FlushFileBuffers(h);
    CloseHandle(h);
    return ok && written == size;
}

void removeDirRecursive(const std::wstring& dirPath) {
    WIN32_FIND_DATAW fd{};
    std::wstring pat = dirPath + L"\\*";
    HANDLE hf = FindFirstFileW(pat.c_str(), &fd);
    if (hf != INVALID_HANDLE_VALUE) {
        do {
            if (std::wcscmp(fd.cFileName, L".") == 0 || std::wcscmp(fd.cFileName, L"..") == 0) continue;
            std::wstring child = dirPath + L"\\" + fd.cFileName;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                removeDirRecursive(child);
            } else {
                SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(hf, &fd));
        FindClose(hf);
    }
    RemoveDirectoryW(dirPath.c_str());
}

std::vector<uint8_t> buildManifestBytes(const std::string& containerName) {
    const char* parts[4] = {
        containerName.c_str(),
        containerName.c_str(),
        "Save Game Data",
        "Save Game Header"
    };
    std::vector<uint8_t> out;
    for (const char* p : parts) {
        uint32_t len = (uint32_t)std::strlen(p);
        uint8_t le[4] = {
            (uint8_t)(len & 0xFF),
            (uint8_t)((len >> 8) & 0xFF),
            (uint8_t)((len >> 16) & 0xFF),
            (uint8_t)((len >> 24) & 0xFF)
        };
        out.insert(out.end(), le, le + 4);
        out.insert(out.end(), (const uint8_t*)p, (const uint8_t*)p + len);
    }
    return out;
}

std::string extractTitleUtf8(const std::vector<uint8_t>& blob1) {
    if (blob1.size() < kHeaderBlobSize) return {};
    const wchar_t* wptr = reinterpret_cast<const wchar_t*>(blob1.data() + kHeaderTitleOffset);
    size_t maxChars = (blob1.size() - kHeaderTitleOffset) / sizeof(wchar_t);
    size_t len = 0;
    while (len < maxChars && wptr[len] != L'\0') ++len;
    if (len == 0) return {};
    return wideToUtf8(std::wstring(wptr, len));
}

void formatUnixLocal(uint64_t ts64, std::string& outShort, std::string& outFull) {
    time_t tt = (time_t)ts64;
    struct tm lt{};
    if (localtime_s(&lt, &tt) == 0) {
        char bShort[32], bFull[40];
        std::snprintf(bShort, sizeof(bShort), "%02d-%02d %02d:%02d",
                      lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min);
        std::snprintf(bFull, sizeof(bFull), "%04d-%02d-%02d %02d:%02d:%02d",
                      lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min, lt.tm_sec);
        outShort = bShort;
        outFull = bFull;
    } else {
        outShort = "00-00 00:00";
        outFull = std::to_string(ts64);
    }
}

std::wstring getHistoryDir() {
    return g_addonDataDir + L"\\history";
}

std::wstring findScidUnderSavesRoot(const std::wstring& savesRoot) {
    if (savesRoot.empty()) return {};
    DWORD attrs = GetFileAttributesW(savesRoot.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) return {};

    // Accept a direct SCID directory if it already contains an SARC0015 container.
    std::wstring directAuto = savesRoot + L"\\" + makeContainerFolderName("SARC0015");
    DWORD directAttrs = GetFileAttributesW(directAuto.c_str());
    if (directAttrs != INVALID_FILE_ATTRIBUTES && (directAttrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return savesRoot;
    }

    WIN32_FIND_DATAW fd1{};
    HANDLE h1 = FindFirstFileW((savesRoot + L"\\*").c_str(), &fd1);
    if (h1 == INVALID_HANDLE_VALUE) return {};
    std::wstring found;
    do {
        if ((fd1.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || fd1.cFileName[0] == L'.') continue;
        std::wstring uidDir = savesRoot + L"\\" + fd1.cFileName;
        WIN32_FIND_DATAW fd2{};
        HANDLE h2 = FindFirstFileW((uidDir + L"\\*").c_str(), &fd2);
        if (h2 != INVALID_HANDLE_VALUE) {
            do {
                if ((fd2.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || fd2.cFileName[0] == L'.') continue;
                found = uidDir + L"\\" + fd2.cFileName;
                break;
            } while (FindNextFileW(h2, &fd2));
            FindClose(h2);
        }
        if (!found.empty()) break;
    } while (FindNextFileW(h1, &fd1));
    FindClose(h1);
    return found;
}

std::wstring discoverScidDirLocked() {
    if (!g_cachedScidDir.empty()) return g_cachedScidDir;

    std::vector<uint8_t> raw;
    if (readFileBytes(g_addonDataDir + L"\\last_scid.txt", raw, 4096)) {
        std::string s(reinterpret_cast<const char*>(raw.data()), raw.size());
        while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ')) s.pop_back();
        std::wstring ws = utf8ToWide(s);
        DWORD a = GetFileAttributesW(ws.c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            g_cachedScidDir = ws;
            return ws;
        }
    }

    // Optional manual override for custom launcher layouts (saves_root.txt -> saves root or SCID folder)
    raw.clear();
    if (readFileBytes(g_addonDataDir + L"\\saves_root.txt", raw, 4096)) {
        std::string s(reinterpret_cast<const char*>(raw.data()), raw.size());
        while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ')) s.pop_back();
        std::wstring found = findScidUnderSavesRoot(utf8ToWide(s));
        if (!found.empty()) {
            g_cachedScidDir = found;
            return found;
        }
    }

    std::vector<std::wstring> candidateRoots;
    size_t slash = g_modsDir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        candidateRoots.push_back(g_modsDir.substr(0, slash) + L"\\data\\7952987A\\saves");
    }

    // Fallback: host executable directory and its parent (e.g. bin\larp.exe or external mods folder)
    wchar_t exeBuf[MAX_PATH * 2]{};
    DWORD exeLen = GetModuleFileNameW(nullptr, exeBuf, (DWORD)(sizeof(exeBuf) / sizeof(exeBuf[0]) - 1));
    if (exeLen > 0) {
        std::wstring exeDir(exeBuf, exeLen);
        size_t s1 = exeDir.find_last_of(L"\\/");
        if (s1 != std::wstring::npos) {
            exeDir.resize(s1);
            candidateRoots.push_back(exeDir + L"\\data\\7952987A\\saves");
            size_t s2 = exeDir.find_last_of(L"\\/");
            if (s2 != std::wstring::npos) {
                candidateRoots.push_back(exeDir.substr(0, s2) + L"\\data\\7952987A\\saves");
            }
        }
    }

    for (const auto& root : candidateRoots) {
        std::wstring found = findScidUnderSavesRoot(root);
        if (!found.empty()) {
            g_cachedScidDir = found;
            return found;
        }
    }
    return {};
}

bool findLatestAutosaveOnDiskLocked(const std::wstring& scidDir, std::wstring& outContainerDir,
                                    uint64_t& outHighestVer, uint64_t& outValidVer, std::wstring& outValidDir) {
    outContainerDir = scidDir + L"\\" + makeContainerFolderName("SARC0015");
    outHighestVer = 0;
    outValidVer = 0;
    outValidDir.clear();

    DWORD attrs = GetFileAttributesW(outContainerDir.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) return false;

    WIN32_FIND_DATAW fd{};
    HANDLE hf = FindFirstFileW((outContainerDir + L"\\*").c_str(), &fd);
    if (hf == INVALID_HANDLE_VALUE) return false;

    std::vector<uint64_t> vers;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
        uint64_t vn = 0;
        if (parseVersionNumber(fd.cFileName, vn)) {
            if (vn > outHighestVer) outHighestVer = vn;
            vers.push_back(vn);
        }
    } while (FindNextFileW(hf, &fd));
    FindClose(hf);

    for (uint64_t vn : vers) {
        if (vn <= outValidVer) continue;
        std::wstring vdir = outContainerDir + L"\\v" + std::to_wstring(vn);
        uint64_t sz0 = 0, sz1 = 0, szm = 0;
        if (fileExistsNonEmpty(vdir + L"\\0", sz0) &&
            fileExistsNonEmpty(vdir + L"\\1", sz1) && sz1 == kHeaderBlobSize &&
            fileExistsNonEmpty(vdir + L"\\manifest", szm)) {
            outValidVer = vn;
            outValidDir = vdir;
        }
    }
    return outValidVer > 0;
}

bool archiveFolderExistsForTimestampLocked(uint64_t ts64, uint64_t verNum) {
    std::wstring histDir = getHistoryDir();
    wchar_t prefix[64];
    std::swprintf(prefix, sizeof(prefix) / sizeof(prefix[0]), L"%012llu_v%06llu",
                  (unsigned long long)ts64, (unsigned long long)verNum);
    return GetFileAttributesW((histDir + L"\\" + prefix).c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool writeArchiveSnapshotLocked(const std::wstring& src0, const std::wstring& src1, uint64_t verNum,
                                uint64_t ts64, const std::string& titleUtf8, const char* reason) {
    std::wstring histDir = getHistoryDir();
    ensureDirRecursive(histDir);

    wchar_t nameBuf[64];
    std::swprintf(nameBuf, sizeof(nameBuf) / sizeof(nameBuf[0]), L"%012llu_v%06llu",
                  (unsigned long long)ts64, (unsigned long long)verNum);
    std::wstring finalDir = histDir + L"\\" + nameBuf;
    if (GetFileAttributesW(finalDir.c_str()) != INVALID_FILE_ATTRIBUTES) {
        finalDir += L"_" + std::to_wstring(GetTickCount64() & 0xFFFF);
    }
    std::wstring stageDir = histDir + L"\\.staging_" + std::to_wstring(GetTickCount64());
    removeDirRecursive(stageDir);

    bool ok = (CreateDirectoryW(stageDir.c_str(), nullptr) != FALSE);
    if (ok) ok = (CopyFileW(src0.c_str(), (stageDir + L"\\0").c_str(), FALSE) != FALSE);
    if (ok) ok = (CopyFileW(src1.c_str(), (stageDir + L"\\1").c_str(), FALSE) != FALSE);
    if (ok) {
        std::string tShort, tFull;
        formatUnixLocal(ts64, tShort, tFull);
        std::string meta =
            "ver=" + std::to_string(verNum) + "\n" +
            "ts=" + std::to_string(ts64) + "\n" +
            "time=" + tFull + "\n" +
            "reason=" + std::string(reason) + "\n" +
            "title=" + titleUtf8 + "\n";
        ok = writeFileBytesSync(stageDir + L"\\meta.txt", meta.data(), meta.size());
    }
    if (ok) {
        ok = (MoveFileExW(stageDir.c_str(), finalDir.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE);
    }
    if (!ok) {
        removeDirRecursive(stageDir);
        writeLogLine("ERROR", "failed to archive v" + std::to_string(verNum) + " reason=" + reason);
        return false;
    }

    // Prune oldest archive folders beyond kArchiveMaxKeep
    std::vector<std::wstring> folders;
    WIN32_FIND_DATAW fd{};
    HANDLE hf = FindFirstFileW((histDir + L"\\*").c_str(), &fd);
    if (hf != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || fd.cFileName[0] == L'.') continue;
            folders.emplace_back(fd.cFileName);
        } while (FindNextFileW(hf, &fd));
        FindClose(hf);
    }
    if (folders.size() > kArchiveMaxKeep) {
        std::sort(folders.begin(), folders.end(), std::greater<std::wstring>());
        for (size_t i = kArchiveMaxKeep; i < folders.size(); ++i) {
            removeDirRecursive(histDir + L"\\" + folders[i]);
        }
    }

    writeLogLine("INFO", "archived SARC0015\\v" + std::to_string(verNum) +
                 " reason=" + reason + " ts=" + std::to_string(ts64) +
                 " title=\"" + titleUtf8 + "\"");
    return true;
}

void onAutosaveCommitted(const std::wstring& committedPathRaw) {
    std::wstring path = stripExtendedPrefix(committedPathRaw);
    while (!path.empty() && (path.back() == L'\\' || path.back() == L'/')) path.pop_back();

    size_t s1 = path.find_last_of(L"\\/");
    if (s1 == std::wstring::npos || s1 == 0) return;
    std::wstring verName = path.substr(s1 + 1);
    uint64_t verNum = 0;
    if (!parseVersionNumber(verName, verNum)) return;

    std::wstring containerDir = path.substr(0, s1);
    size_t s2 = containerDir.find_last_of(L"\\/");
    if (s2 == std::wstring::npos || s2 == 0) return;
    std::wstring containerName = containerDir.substr(s2 + 1);
    if (!startsWithCaseInsensitive(containerName, L"SARC0015~")) return;

    std::wstring scidDir = containerDir.substr(0, s2);

    uint64_t sz0 = 0, sz1 = 0, szm = 0;
    std::wstring src0 = path + L"\\0";
    std::wstring src1 = path + L"\\1";
    std::wstring srcM = path + L"\\manifest";
    if (!fileExistsNonEmpty(src0, sz0) || !fileExistsNonEmpty(src1, sz1) || !fileExistsNonEmpty(srcM, szm)) return;
    if (sz0 < kMinDataBlobSize || sz1 != kHeaderBlobSize) return;

    std::vector<uint8_t> b1;
    if (!readFileBytes(src1, b1, kHeaderBlobSize) || b1.size() != kHeaderBlobSize) return;
    uint64_t ts64 = 0;
    std::memcpy(&ts64, b1.data() + kHeaderTsOffset, 8);
    std::string titleUtf8 = extractTitleUtf8(b1);

    AcquireSRWLockExclusive(&g_workLock);

    if (verNum == g_lastArchivedVer && ts64 == g_lastArchivedTs && sz0 == g_lastArchivedSize) {
        ReleaseSRWLockExclusive(&g_workLock);
        return;
    }

    g_cachedScidDir = scidDir;
    ensureDirRecursive(g_addonDataDir);
    std::string scidUtf8 = wideToUtf8(scidDir);
    writeFileBytesSync(g_addonDataDir + L"\\last_scid.txt", scidUtf8.data(), scidUtf8.size());

    // Purely archive into independent 30-slot history; NEVER write to any game save slot here.
    if (writeArchiveSnapshotLocked(src0, src1, verNum, ts64, titleUtf8, "hook")) {
        g_lastArchivedVer = verNum;
        g_lastArchivedTs = ts64;
        g_lastArchivedSize = sz0;
        g_historyDirty.store(true, std::memory_order_release);
    }

    ReleaseSRWLockExclusive(&g_workLock);
}

BOOL WINAPI Hook_SetFileInformationByHandle(
    HANDLE hFile,
    FILE_INFO_BY_HANDLE_CLASS FileInformationClass,
    LPVOID lpFileInformation,
    DWORD dwBufferSize)
{
    ActiveCallGuard active;
    BOOL ok = g_origSetFileInfo(hFile, FileInformationClass, lpFileInformation, dwBufferSize);
    if (!ok || g_shuttingDown.load(std::memory_order_acquire) || g_inHook) return ok;
    if (FileInformationClass != FileRenameInfo && FileInformationClass != FileRenameInfoEx) return ok;

    ReentrancyGuard guard;
    wchar_t finalPath[1024]{};
    DWORD n = GetFinalPathNameByHandleW(hFile, finalPath, (DWORD)(sizeof(finalPath) / sizeof(finalPath[0]) - 1),
                                        FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (n > 0 && n < sizeof(finalPath) / sizeof(finalPath[0])) {
        onAutosaveCommitted(std::wstring(finalPath, n));
    } else if (lpFileInformation && dwBufferSize >= sizeof(FILE_RENAME_INFO)) {
        const auto* info = reinterpret_cast<const FILE_RENAME_INFO*>(lpFileInformation);
        if (info->RootDirectory == nullptr && info->FileNameLength >= sizeof(wchar_t) &&
            offsetof(FILE_RENAME_INFO, FileName) + info->FileNameLength <= dwBufferSize) {
            onAutosaveCommitted(std::wstring(info->FileName, info->FileNameLength / sizeof(wchar_t)));
        }
    }
    return ok;
}

BOOL WINAPI Hook_MoveFileExW(LPCWSTR lpExistingFileName, LPCWSTR lpNewFileName, DWORD dwFlags) {
    ActiveCallGuard active;
    BOOL ok = g_origMoveFileExW(lpExistingFileName, lpNewFileName, dwFlags);
    if (!ok || !lpNewFileName || g_shuttingDown.load(std::memory_order_acquire) || g_inHook) return ok;

    ReentrancyGuard guard;
    wchar_t fullPath[1024]{};
    DWORD n = GetFullPathNameW(lpNewFileName, (DWORD)(sizeof(fullPath) / sizeof(fullPath[0]) - 1), fullPath, nullptr);
    if (n > 0 && n < sizeof(fullPath) / sizeof(fullPath[0])) {
        onAutosaveCommitted(std::wstring(fullPath, n));
    }
    return ok;
}

bool isTargetKernelDll(const char* dllName) {
    if (!dllName) return false;
    if (equalsCaseInsensitiveAscii(dllName, "kernel32.dll")) return true;
    if (equalsCaseInsensitiveAscii(dllName, "kernelbase.dll")) return true;
    const char* pfx = "api-ms-win-core-file-";
    for (size_t i = 0; pfx[i] != '\0'; ++i) {
        char c = dllName[i];
        if (c == '\0') return false;
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != pfx[i]) return false;
    }
    return true;
}

bool patchIatSlot(void** slot, void* newFn, void*& outOrig) {
    DWORD oldProt = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProt)) return false;
    outOrig = InterlockedExchangePointer(slot, newFn);
    DWORD dummy = 0;
    VirtualProtect(slot, sizeof(void*), oldProt, &dummy);
    g_patchedSlots.push_back(PatchedSlot{slot, outOrig});
    return true;
}

void installIatHooks() {
    HMODULE exe = GetModuleHandleW(nullptr);
    if (!exe) return;
    auto* base = reinterpret_cast<uint8_t*>(exe);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;

    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (dir.VirtualAddress == 0 || dir.Size == 0) return;

    int hookedSetInfo = 0;
    int hookedMoveEx = 0;
    auto* imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
    for (; imp->Name != 0; ++imp) {
        const char* dllName = reinterpret_cast<const char*>(base + imp->Name);
        if (!isTargetKernelDll(dllName)) continue;

        auto* origThunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto* iatThunk  = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->FirstThunk);
        for (; origThunk->u1.AddressOfData != 0; ++origThunk, ++iatThunk) {
            if (IMAGE_SNAP_BY_ORDINAL(origThunk->u1.Ordinal)) continue;
            auto* byName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
            const char* fnName = reinterpret_cast<const char*>(byName->Name);

            if (std::strcmp(fnName, "SetFileInformationByHandle") == 0) {
                void* orig = nullptr;
                if (patchIatSlot(reinterpret_cast<void**>(&iatThunk->u1.Function),
                                 reinterpret_cast<void*>(&Hook_SetFileInformationByHandle), orig)) {
                    if (!g_origSetFileInfo) g_origSetFileInfo = reinterpret_cast<SetFileInfoFn>(orig);
                    ++hookedSetInfo;
                }
            } else if (std::strcmp(fnName, "MoveFileExW") == 0) {
                void* orig = nullptr;
                if (patchIatSlot(reinterpret_cast<void**>(&iatThunk->u1.Function),
                                 reinterpret_cast<void*>(&Hook_MoveFileExW), orig)) {
                    if (!g_origMoveFileExW) g_origMoveFileExW = reinterpret_cast<MoveFileExWFn>(orig);
                    ++hookedMoveEx;
                }
            }
        }
    }

    writeLogLine("INFO", "AutosaveRing v2.0.0 ready (independent 30-slot manager): hooked SetFileInformationByHandle=" +
                 std::to_string(hookedSetInfo) + " MoveFileExW=" + std::to_string(hookedMoveEx));
}

void uninstallIatHooks() {
    g_shuttingDown.store(true, std::memory_order_release);
    for (const auto& p : g_patchedSlots) {
        DWORD oldProt = 0;
        if (VirtualProtect(p.iatEntry, sizeof(void*), PAGE_READWRITE, &oldProt)) {
            InterlockedExchangePointer(p.iatEntry, p.original);
            DWORD dummy = 0;
            VirtualProtect(p.iatEntry, sizeof(void*), oldProt, &dummy);
        }
    }
    g_patchedSlots.clear();
    for (int i = 0; i < 200 && g_activeCalls.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(1);
    }
    writeLogLine("INFO", "AutosaveRing unloaded cleanly");
}

// ---------------- Kerosene 1.1 Independent Save Manager Page ----------------

void setPendingNotify(const std::string& msg) {
    AcquireSRWLockExclusive(&g_uiLock);
    g_pendingNotify = msg;
    ReleaseSRWLockExclusive(&g_uiLock);
}

void KEROSENE_CALL jobScanHistory(void*) {
    std::vector<ArchiveEntry> scanned;
    std::wstring histDir = getHistoryDir();

    AcquireSRWLockShared(&g_workLock);
    std::vector<std::wstring> dirs;
    WIN32_FIND_DATAW fd{};
    HANDLE hf = FindFirstFileW((histDir + L"\\*").c_str(), &fd);
    if (hf != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || fd.cFileName[0] == L'.') continue;
            dirs.emplace_back(fd.cFileName);
        } while (FindNextFileW(hf, &fd));
        FindClose(hf);
    }
    std::sort(dirs.begin(), dirs.end(), std::greater<std::wstring>());

    for (const auto& name : dirs) {
        if (scanned.size() >= kArchiveMaxKeep) break;
        std::wstring full = histDir + L"\\" + name;
        uint64_t sz0 = 0, sz1 = 0;
        if (!fileExistsNonEmpty(full + L"\\0", sz0) || !fileExistsNonEmpty(full + L"\\1", sz1) || sz1 != kHeaderBlobSize) {
            continue;
        }
        std::vector<uint8_t> b1;
        if (!readFileBytes(full + L"\\1", b1, kHeaderBlobSize) || b1.size() != kHeaderBlobSize) continue;

        ArchiveEntry e;
        e.folderName = name;
        e.fullPath = full;
        std::memcpy(&e.ts64, b1.data() + kHeaderTsOffset, 8);
        formatUnixLocal(e.ts64, e.timeShort, e.timeFull);
        e.titleUtf8 = extractTitleUtf8(b1);
        if (e.titleUtf8.empty()) e.titleUtf8 = "(自动保存)";

        size_t vp = name.find(L"_v");
        if (vp != std::wstring::npos) {
            uint64_t v = 0;
            for (size_t i = vp + 2; i < name.size() && name[i] >= L'0' && name[i] <= L'9'; ++i) {
                v = v * 10 + (uint64_t)(name[i] - L'0');
            }
            e.verNum = v;
        }
        scanned.push_back(std::move(e));
    }
    ReleaseSRWLockShared(&g_workLock);

    AcquireSRWLockExclusive(&g_uiLock);
    g_uiEntries = std::move(scanned);
    g_cachedArchiveCount.store((int)g_uiEntries.size(), std::memory_order_release);
    ReleaseSRWLockExclusive(&g_uiLock);

    g_historyDirty.store(false, std::memory_order_release);
    g_uiNeedsRebuild.store(true, std::memory_order_release);
    g_scanRunning.store(false, std::memory_order_release);
}

void KEROSENE_CALL jobCaptureCurrentAutosave(void*) {
    AcquireSRWLockExclusive(&g_workLock);
    std::wstring scidDir = discoverScidDirLocked();
    if (scidDir.empty()) {
        ReleaseSRWLockExclusive(&g_workLock);
        setPendingNotify("未找到游戏存档目录");
        g_jobRunning.store(false, std::memory_order_release);
        return;
    }

    std::wstring cDir, validDir;
    uint64_t highestVer = 0, validVer = 0;
    if (!findLatestAutosaveOnDiskLocked(scidDir, cDir, highestVer, validVer, validDir)) {
        ReleaseSRWLockExclusive(&g_workLock);
        setPendingNotify("未检测到有效的自动存档 SARC0015");
        g_jobRunning.store(false, std::memory_order_release);
        return;
    }

    std::vector<uint8_t> b1;
    if (!readFileBytes(validDir + L"\\1", b1, kHeaderBlobSize) || b1.size() != kHeaderBlobSize) {
        ReleaseSRWLockExclusive(&g_workLock);
        setPendingNotify("读取当前自动存档头失败");
        g_jobRunning.store(false, std::memory_order_release);
        return;
    }
    uint64_t ts64 = 0;
    std::memcpy(&ts64, b1.data() + kHeaderTsOffset, 8);
    std::string titleUtf8 = extractTitleUtf8(b1);

    if (archiveFolderExistsForTimestampLocked(ts64, validVer)) {
        ReleaseSRWLockExclusive(&g_workLock);
        setPendingNotify("当前自动存档已在历史列表中");
        g_historyDirty.store(true, std::memory_order_release);
        g_jobRunning.store(false, std::memory_order_release);
        return;
    }

    bool ok = writeArchiveSnapshotLocked(validDir + L"\\0", validDir + L"\\1", validVer, ts64, titleUtf8, "manual-capture");
    ReleaseSRWLockExclusive(&g_workLock);

    if (ok) {
        setPendingNotify("已留底当前自动存档：" + titleUtf8);
        g_historyDirty.store(true, std::memory_order_release);
    } else {
        setPendingNotify("留底当前自动存档失败，详见 AutosaveRing.log");
    }
    g_jobRunning.store(false, std::memory_order_release);
}

void KEROSENE_CALL jobRestoreToAutosave(void*) {
    std::wstring srcDir;
    std::string summary;
    AcquireSRWLockShared(&g_uiLock);
    srcDir = g_restoreReqPath;
    summary = g_restoreReqSummary;
    ReleaseSRWLockShared(&g_uiLock);

    if (srcDir.empty()) {
        g_jobRunning.store(false, std::memory_order_release);
        return;
    }

    AcquireSRWLockExclusive(&g_workLock);
    std::wstring scidDir = discoverScidDirLocked();
    if (scidDir.empty()) {
        ReleaseSRWLockExclusive(&g_workLock);
        writeLogLine("ERROR", "restore failed: saves directory not found");
        setPendingNotify("未找到游戏存档目录");
        g_jobRunning.store(false, std::memory_order_release);
        return;
    }

    // 1. Safety: archive current live SARC0015 before overwriting it, if not already archived.
    std::wstring cDir, curValidDir;
    uint64_t highestVer = 0, curValidVer = 0;
    bool hasCur = findLatestAutosaveOnDiskLocked(scidDir, cDir, highestVer, curValidVer, curValidDir);
    if (hasCur) {
        std::vector<uint8_t> curB1;
        if (readFileBytes(curValidDir + L"\\1", curB1, kHeaderBlobSize) && curB1.size() == kHeaderBlobSize) {
            uint64_t curTs = 0;
            std::memcpy(&curTs, curB1.data() + kHeaderTsOffset, 8);
            if (!archiveFolderExistsForTimestampLocked(curTs, curValidVer)) {
                writeArchiveSnapshotLocked(curValidDir + L"\\0", curValidDir + L"\\1", curValidVer, curTs,
                                           extractTitleUtf8(curB1), "pre-restore");
            }
        }
    }

    // 2. Atomically write chosen snapshot into SARC0015\v<highestVer+1> (never touches SARC0000..SARC0014!)
    ensureDirRecursive(cDir);
    uint64_t nextVer = highestVer + 1;
    std::wstring stageDir = cDir + L"\\v" + std::to_wstring(nextVer) + L".new";
    std::wstring finalDir = cDir + L"\\v" + std::to_wstring(nextVer);
    removeDirRecursive(stageDir);

    bool ok = (CreateDirectoryW(stageDir.c_str(), nullptr) != FALSE);
    if (ok) ok = (CopyFileW((srcDir + L"\\0").c_str(), (stageDir + L"\\0").c_str(), FALSE) != FALSE);
    if (ok) ok = (CopyFileW((srcDir + L"\\1").c_str(), (stageDir + L"\\1").c_str(), FALSE) != FALSE);
    if (ok) {
        std::vector<uint8_t> mf = buildManifestBytes("SARC0015");
        ok = writeFileBytesSync(stageDir + L"\\manifest", mf.data(), mf.size());
    }
    if (ok) {
        uint32_t blobCount = 2;
        ok = writeFileBytesSync(stageDir + L"\\blobs", &blobCount, sizeof(blobCount));
    }
    if (ok) {
        // Direct kernel32 MoveFileExW from DLL IAT: bypasses host IAT so it won't double-archive.
        ok = (MoveFileExW(stageDir.c_str(), finalDir.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE);
    }

    if (ok) {
        if (hasCur && curValidVer > 0 && curValidVer != nextVer) {
            removeDirRecursive(cDir + L"\\v" + std::to_wstring(curValidVer));
        }
        g_lastArchivedVer = nextVer;
        writeLogLine("INFO", "restored archive " + wideToUtf8(srcDir) + " -> SARC0015\\v" + std::to_string(nextVer));
        ReleaseSRWLockExclusive(&g_workLock);
        setPendingNotify("已准备好 [" + summary + "]，请立即去暂停菜单→载入游戏选(自动保存)读取");
        g_historyDirty.store(true, std::memory_order_release);
    } else {
        DWORD err = GetLastError();
        removeDirRecursive(stageDir);
        writeLogLine("ERROR", "restore into SARC0015 failed win32_err=" + std::to_string(err));
        ReleaseSRWLockExclusive(&g_workLock);
        setPendingNotify("回退写入失败，请查看 AutosaveRing.log");
    }
    g_jobRunning.store(false, std::memory_order_release);
}

void triggerAsyncScan() {
    if (!g_api || !g_ctx) return;
    bool expected = false;
    if (!g_scanRunning.compare_exchange_strong(expected, true)) return;
    if (g_api->post_job(g_ctx, "AutosaveRing: scan", &jobScanHistory, nullptr) != KEROSENE_OK) {
        g_scanRunning.store(false, std::memory_order_release);
    }
}

void KEROSENE_CALL onStatusInfo(void*, char* out, uint32_t capacity) {
    int count = g_cachedArchiveCount.load(std::memory_order_acquire);
    std::snprintf(out, capacity, "已归档 %d / 30 份（零改动手动槽）", count);
}

void KEROSENE_CALL onCaptureNowAction(void*) {
    if (!g_api || !g_ctx) return;
    bool expected = false;
    if (!g_jobRunning.compare_exchange_strong(expected, true)) {
        g_api->notify(g_ctx, "正在处理中，请稍候");
        return;
    }
    if (g_api->post_job(g_ctx, "AutosaveRing: capture", &jobCaptureCurrentAutosave, nullptr) != KEROSENE_OK) {
        g_jobRunning.store(false, std::memory_order_release);
        g_api->notify(g_ctx, "队列繁忙，请重试");
    }
}

void KEROSENE_CALL onRefreshAction(void*) {
    triggerAsyncScan();
}

void KEROSENE_CALL onRestoreEntryAction(void* user) {
    if (!g_api || !g_ctx) return;
    size_t idx = reinterpret_cast<size_t>(user);

    std::wstring folderName, fullPath;
    std::string summary;
    AcquireSRWLockShared(&g_uiLock);
    if (idx < g_uiEntries.size()) {
        folderName = g_uiEntries[idx].folderName;
        fullPath = g_uiEntries[idx].fullPath;
        summary = g_uiEntries[idx].timeShort + " " + g_uiEntries[idx].titleUtf8;
    }
    ReleaseSRWLockShared(&g_uiLock);
    if (fullPath.empty()) return;

    uint64_t now = GetTickCount64();
    if (g_armedFolder != folderName || now > g_armedUntilTick) {
        g_armedFolder = folderName;
        g_armedUntilTick = now + kConfirmWindowMs;
        std::string tip = "6 秒内再次点击确认回退到 [" + summary + "]（会自动保留当前进度）";
        g_api->notify(g_ctx, tip.c_str());
        return;
    }

    // Confirmed within window!
    g_armedFolder.clear();
    g_armedUntilTick = 0;

    bool expected = false;
    if (!g_jobRunning.compare_exchange_strong(expected, true)) {
        g_api->notify(g_ctx, "正在处理中，请稍候");
        return;
    }
    AcquireSRWLockExclusive(&g_uiLock);
    g_restoreReqPath = fullPath;
    g_restoreReqSummary = summary;
    ReleaseSRWLockExclusive(&g_uiLock);

    if (g_api->post_job(g_ctx, "AutosaveRing: restore", &jobRestoreToAutosave, nullptr) != KEROSENE_OK) {
        g_jobRunning.store(false, std::memory_order_release);
        g_api->notify(g_ctx, "队列繁忙，请重试");
    }
}

void rebuildMenuUi() {
    if (!g_api || !g_ctx || g_rootMenu == 0) return;
    if (KEROSENE_API_HAS(g_api, menu_clear)) {
        g_api->menu_clear(g_ctx, g_rootMenu);
    }

    g_api->add_info(g_ctx, g_rootMenu, "归档状态",
                    "游戏每次自动保存落盘时实时 Hook 单独留底最近 30 份，绝不触碰任何手动存档槽。",
                    &onStatusInfo, nullptr);
    g_api->add_action(g_ctx, g_rootMenu, "立即留底当前自动存档",
                      "手动将磁盘上最新的自动存档 SARC0015 立刻加入历史列表。",
                      &onCaptureNowAction, nullptr);
    g_api->add_action(g_ctx, g_rootMenu, "刷新历史列表",
                      "重新扫描最近 30 份历史自动存档。",
                      &onRefreshAction, nullptr);
    if (KEROSENE_API_HAS(g_api, add_header)) {
        g_api->add_header(g_ctx, g_rootMenu, "最近 30 份自动存档（连按两次回退）");
    }

    AcquireSRWLockShared(&g_uiLock);
    if (g_uiEntries.empty()) {
        g_api->add_info(g_ctx, g_rootMenu, "暂无历史记录",
                        "点上方「立即留底当前自动存档」或等游戏触发自动保存后即可出现。",
                        [](void*, char* out, uint32_t cap) { std::snprintf(out, cap, "等待自动保存"); }, nullptr);
    } else {
        for (size_t i = 0; i < g_uiEntries.size(); ++i) {
            const auto& e = g_uiEntries[i];
            char label[KEROSENE_MAX_LABEL];
            std::snprintf(label, sizeof(label), "#%02zu %s · %s",
                          i + 1, e.timeShort.c_str(), e.titleUtf8.c_str());
            char desc[KEROSENE_MAX_DESCRIPTION];
            std::snprintf(desc, sizeof(desc),
                          "保存时间：%s | 版本：v%llu | 6秒内连按两次载入自动槽 SARC0015（回退前自动备份当前进度，不动任何手动槽）。",
                          e.timeFull.c_str(), (unsigned long long)e.verNum);
            g_api->add_action(g_ctx, g_rootMenu, label, desc, &onRestoreEntryAction, reinterpret_cast<void*>(i));
        }
    }
    ReleaseSRWLockShared(&g_uiLock);
}

void KEROSENE_CALL onKeroseneEvent(void*, const KeroEventV1* ev) {
    if (!ev) return;
    if (ev->type == KEROSENE_EVENT_MENU_OPENED) {
        g_armedFolder.clear();
        g_armedUntilTick = 0;
        triggerAsyncScan();
    }
}

void KEROSENE_CALL onKeroseneTick(void*, double) {
    if (!g_api || !g_ctx) return;

    std::string note;
    AcquireSRWLockExclusive(&g_uiLock);
    if (!g_pendingNotify.empty()) {
        note.swap(g_pendingNotify);
    }
    ReleaseSRWLockExclusive(&g_uiLock);
    if (!note.empty()) {
        g_api->notify(g_ctx, note.c_str());
    }

    if (g_historyDirty.load(std::memory_order_acquire) && !g_scanRunning.load(std::memory_order_acquire)) {
        triggerAsyncScan();
    }

    if (g_uiNeedsRebuild.exchange(false, std::memory_order_acq_rel)) {
        rebuildMenuUi();
    }
}

}  // namespace

extern "C" {

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    if (!out || out->size < sizeof(KeroseneAddonInfoV1)) return KEROSENE_BAD_ARG;
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = KEROSENE_ADDON_ABI_MINOR;
    out->flags = 0;
    std::snprintf(out->id, sizeof(out->id), "%s", kAddonId);
    std::snprintf(out->name, sizeof(out->name), "%s", kAddonName);
    std::snprintf(out->version, sizeof(out->version), "%s", kAddonVersion);
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (!api || api->abi_major != KEROSENE_ADDON_ABI_MAJOR) return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    g_ctx = api->context;

    if (KEROSENE_API_HAS(api, get_data_dir)) {
        char dataDirUtf8[1024]{};
        if (api->get_data_dir(g_ctx, dataDirUtf8, sizeof(dataDirUtf8)) == KEROSENE_OK && dataDirUtf8[0] != '\0') {
            std::wstring ws = utf8ToWide(dataDirUtf8);
            while (!ws.empty() && (ws.back() == L'\\' || ws.back() == L'/')) ws.pop_back();
            if (!ws.empty()) {
                AcquireSRWLockExclusive(&g_workLock);
                g_addonDataDir = ws;
                ReleaseSRWLockExclusive(&g_workLock);
            }
        }
    }

    g_rootMenu = api->menu_create(g_ctx, kAddonName);
    if (g_rootMenu == 0) return KEROSENE_ERROR;

    rebuildMenuUi();

    if (KEROSENE_API_HAS(api, subscribe)) {
        g_menuOpenedSub = api->subscribe(g_ctx, KEROSENE_EVENT_MENU_OPENED, &onKeroseneEvent, nullptr);
    }
    api->register_tick(g_ctx, &onKeroseneTick, nullptr);
    triggerAsyncScan();

    api->log(g_ctx, KEROSENE_LOG_INFO, "AutosaveRing v2.0.0 独立自动存档历史页已就绪（30 槽轮转，零改动手动存档）");
    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    if (g_api && g_ctx) {
        if (g_menuOpenedSub > 0 && KEROSENE_API_HAS(g_api, unsubscribe)) {
            g_api->unsubscribe(g_ctx, g_menuOpenedSub);
        }
        g_api->register_tick(g_ctx, nullptr, nullptr);
    }
    g_menuOpenedSub = 0;
    g_rootMenu = 0;
    g_api = nullptr;
    g_ctx = nullptr;
}

}  // extern "C"

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpReserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        initPaths();
        installIatHooks();
    } else if (reason == DLL_PROCESS_DETACH) {
        if (lpReserved == nullptr) {
            uninstallIatHooks();
        }
    }
    return TRUE;
}
