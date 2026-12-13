// Isolated offline verification harness for AutosaveRing.asi v2.0.0 (Independent 30-slot manager).
// Verifies:
// 1. 35 rapid hooked SARC0015 commits (alternating SetFileInformationByHandle & MoveFileExW)
// 2. ZERO modification to any manual save slot SARC0000..SARC0014 (only SARC0000 and SARC0015 exist)
// 3. Independent history\ folder keeps EXACTLY 30 copies (#6..#35), pruning oldest #1..#5
// 4. Kerosene 1.1 UI: two-press confirmation required; 1st click arms only, 2nd click restores #16
//    into SARC0015\v236 atomically with manifest='SARC0015' while leaving SARC0000 untouched
// 5. Clean kerosene_addon_shutdown + FreeLibrary IAT restore

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <kerosene_addon.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static uint64_t fnv1a64(const std::string& s) {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 0x100000001b3ULL;
    }
    return h;
}

static std::wstring slotFolder(const std::string& name) {
    wchar_t buf[64];
    std::swprintf(buf, 64, L"%hs~%016llx", name.c_str(), (unsigned long long)fnv1a64(name));
    return buf;
}

static void writeBin(const fs::path& p, const std::vector<uint8_t>& data) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(data.data()), (std::streamsize)data.size());
}

static std::vector<uint8_t> makeManifest(const std::string& name) {
    const char* ss[4] = {name.c_str(), name.c_str(), "Save Game Data", "Save Game Header"};
    std::vector<uint8_t> out;
    for (const char* s : ss) {
        uint32_t ln = (uint32_t)std::strlen(s);
        for (int i = 0; i < 4; ++i) out.push_back((uint8_t)((ln >> (i * 8)) & 0xFF));
        out.insert(out.end(), (const uint8_t*)s, (const uint8_t*)s + ln);
    }
    return out;
}

static void writeSyntheticSaveFiles(const fs::path& dir, const std::string& containerName,
                                    uint64_t ts64, uint8_t isAutosave, const std::wstring& title) {
    fs::create_directories(dir);
    std::vector<uint8_t> b0(0x300, 0xAA);
    std::memcpy(b0.data(), "ASAV", 4);
    b0[0x152] = isAutosave;
    std::memcpy(b0.data() + 0x20, &ts64, 8);

    std::vector<uint8_t> b1(296, 0);
    uint32_t ver = 6;
    uint32_t sz0 = (uint32_t)b0.size();
    std::memcpy(b1.data() + 0x00, &ver, 4);
    std::memcpy(b1.data() + 0x04, &sz0, 4);
    std::memcpy(b1.data() + 0x10, &ts64, 8);
    std::memcpy(b1.data() + 0x24, title.data(), title.size() * sizeof(wchar_t));

    writeBin(dir / L"0", b0);
    writeBin(dir / L"1", b1);
    writeBin(dir / L"manifest", makeManifest(containerName));
    writeBin(dir / L"blobs", {2, 0, 0, 0});
}

static bool renameViaSetFileInfo(const fs::path& src, const fs::path& dst) {
    HANDLE h = CreateFileW(src.c_str(), DELETE | SYNCHRONIZE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    std::wstring dstStr = dst.wstring();
    size_t nameBytes = dstStr.size() * sizeof(wchar_t);
    std::vector<uint8_t> buf(sizeof(FILE_RENAME_INFO) + nameBytes, 0);
    auto* info = reinterpret_cast<FILE_RENAME_INFO*>(buf.data());
    info->ReplaceIfExists = TRUE;
    info->RootDirectory = nullptr;
    info->FileNameLength = (DWORD)nameBytes;
    std::memcpy(info->FileName, dstStr.data(), nameBytes);
    BOOL ok = SetFileInformationByHandle(h, FileRenameInfo, info, (DWORD)buf.size());
    CloseHandle(h);
    return ok != FALSE;
}

static uint64_t readTsFromSlot(const fs::path& scidDir, int slotNum, uint64_t& outVer, std::string& outManifestName) {
    char nb[16];
    std::snprintf(nb, sizeof(nb), "SARC%04d", slotNum);
    fs::path cdir = scidDir / slotFolder(nb);
    outVer = 0;
    if (!fs::exists(cdir)) return 0;
    for (auto& e : fs::directory_iterator(cdir)) {
        if (!e.is_directory()) continue;
        std::wstring fn = e.path().filename().wstring();
        if (fn.size() >= 2 && fn[0] == L'v') {
            uint64_t v = std::stoull(fn.substr(1));
            if (v > outVer) outVer = v;
        }
    }
    if (outVer == 0) return 0;
    fs::path vdir = cdir / (L"v" + std::to_wstring(outVer));
    std::ifstream f1(vdir / L"1", std::ios::binary);
    std::vector<uint8_t> b1(296, 0);
    f1.read(reinterpret_cast<char*>(b1.data()), 296);
    uint64_t ts = 0;
    std::memcpy(&ts, b1.data() + 0x10, 8);

    std::ifstream fm(vdir / L"manifest", std::ios::binary);
    uint32_t ln = 0;
    fm.read(reinterpret_cast<char*>(&ln), 4);
    outManifestName.resize(ln);
    fm.read(outManifestName.data(), ln);
    return ts;
}

struct MockAction { std::string label; KeroActionFn fn; void* user; };
struct MockHost {
    std::string dataDirUtf8;
    KeroTickFn tickFn = nullptr;
    void* tickUser = nullptr;
    std::vector<MockAction> actions;
    std::string lastNotify;
    uint32_t nextItem = 1;
} g_mock;

static int32_t KEROSENE_CALL m_register_tick(void*, KeroTickFn fn, void* user) { g_mock.tickFn = fn; g_mock.tickUser = user; return KEROSENE_OK; }
static int32_t KEROSENE_CALL m_post_job(void*, const char*, KeroJobFn fn, void* user) { if (fn) fn(user); return KEROSENE_OK; }
static KeroMenu KEROSENE_CALL m_menu_create(void*, const char*) { return 1; }
static int32_t KEROSENE_CALL m_menu_clear(void*, KeroMenu) { g_mock.actions.clear(); return KEROSENE_OK; }
static KeroItem KEROSENE_CALL m_add_action(void*, KeroMenu, const char* label, const char*, KeroActionFn fn, void* user) {
    g_mock.actions.push_back(MockAction{label ? label : "", fn, user}); return g_mock.nextItem++;
}
static KeroItem KEROSENE_CALL m_add_info(void*, KeroMenu, const char*, const char*, KeroTextFn, void*) { return g_mock.nextItem++; }
static KeroItem KEROSENE_CALL m_add_header(void*, KeroMenu, const char*) { return g_mock.nextItem++; }
static void KEROSENE_CALL m_notify(void*, const char* msg) { g_mock.lastNotify = msg ? msg : ""; }
static void KEROSENE_CALL m_log(void*, int32_t, const char*) {}
static int32_t KEROSENE_CALL m_subscribe(void*, uint32_t, KeroEventFn, void*) { return 1; }
static int32_t KEROSENE_CALL m_unsubscribe(void*, int32_t) { return KEROSENE_OK; }
static int32_t KEROSENE_CALL m_get_data_dir(void*, char* out, uint32_t cap) {
    if (g_mock.dataDirUtf8.size() + 1 > cap) return KEROSENE_LIMIT;
    std::memcpy(out, g_mock.dataDirUtf8.c_str(), g_mock.dataDirUtf8.size() + 1);
    return KEROSENE_OK;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { std::printf("usage: test_harness.exe <AutosaveRing.asi> <tempRoot>\n"); return 2; }
    fs::path asiPath = argv[1];
    fs::path tempRoot = argv[2];
    fs::remove_all(tempRoot);
    fs::path scidDir = tempRoot / L"data" / L"7952987A" / L"saves" / L"0009000000000001" / L"00000000-0000-0000-0000-00007952987a";
    fs::path addonData = tempRoot / L"addon_data";
    fs::create_directories(scidDir);
    fs::create_directories(addonData);

    writeSyntheticSaveFiles(scidDir / slotFolder("SARC0000") / L"v6", "SARC0000", 1700000000ULL, 0, L"Manual0");

    HMODULE mod = LoadLibraryW(asiPath.c_str());
    if (!mod) { std::printf("FAIL: LoadLibraryW err=%lu\n", GetLastError()); return 1; }

    auto fnInfo = reinterpret_cast<KeroseneAddonInfoFn>(GetProcAddress(mod, "kerosene_addon_info"));
    auto fnInit = reinterpret_cast<KeroseneAddonInitFn>(GetProcAddress(mod, "kerosene_addon_init"));
    auto fnShut = reinterpret_cast<KeroseneAddonShutdownFn>(GetProcAddress(mod, "kerosene_addon_shutdown"));
    if (!fnInfo || !fnInit || !fnShut) { std::printf("FAIL: missing Kerosene exports\n"); return 1; }

    KeroseneAddonInfoV1 info{};
    info.size = sizeof(info);
    if (fnInfo(&info) != KEROSENE_OK || std::strcmp(info.id, "wuruoye.autosave-ring") != 0) {
        std::printf("FAIL: info mismatch\n"); return 1;
    }

    std::wstring wdata = addonData.wstring() + L"\\";
    int nUtf8 = WideCharToMultiByte(CP_UTF8, 0, wdata.data(), (int)wdata.size(), nullptr, 0, nullptr, nullptr);
    g_mock.dataDirUtf8.resize(nUtf8);
    WideCharToMultiByte(CP_UTF8, 0, wdata.data(), (int)wdata.size(), g_mock.dataDirUtf8.data(), nUtf8, nullptr, nullptr);

    KeroseneApiV1 api{};
    api.size = sizeof(api);
    api.abi_major = KEROSENE_ADDON_ABI_MAJOR;
    api.abi_minor = KEROSENE_ADDON_ABI_MINOR;
    api.context = &g_mock;
    api.register_tick = &m_register_tick;
    api.post_job = &m_post_job;
    api.menu_create = &m_menu_create;
    api.menu_clear = &m_menu_clear;
    api.add_action = &m_add_action;
    api.add_info = &m_add_info;
    api.add_header = &m_add_header;
    api.notify = &m_notify;
    api.log = &m_log;
    api.subscribe = &m_subscribe;
    api.unsubscribe = &m_unsubscribe;
    api.get_data_dir = &m_get_data_dir;
    if (fnInit(&api) != KEROSENE_OK) { std::printf("FAIL: init\n"); return 1; }

    // Commit 35 rapid hooked autosaves
    fs::path autoDir = scidDir / slotFolder("SARC0015");
    fs::create_directories(autoDir);
    for (int i = 1; i <= 35; ++i) {
        fs::path stage = autoDir / (L"v" + std::to_wstring(200 + i) + L".new");
        fs::path committed = autoDir / (L"v" + std::to_wstring(200 + i));
        uint64_t ts = 1797200000ULL + (uint64_t)i * 60;
        writeSyntheticSaveFiles(stage, "SARC0015", ts, 1, L"Mission_" + std::to_wstring(i));

        bool ok = (i % 2 == 1)
            ? renameViaSetFileInfo(stage, committed)
            : (MoveFileExW(stage.c_str(), committed.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE);
        if (!ok) { std::printf("FAIL: commit %d\n", i); return 1; }
        if (i > 1) fs::remove_all(autoDir / (L"v" + std::to_wstring(199 + i)));
    }

    // 1. Verify ZERO manual slots created or touched (only SARC0000 and SARC0015 exist!)
    size_t saveContainers = 0;
    for (auto& e : fs::directory_iterator(scidDir)) {
        if (e.is_directory()) ++saveContainers;
    }
    if (saveContainers != 2) { std::printf("FAIL: expected only 2 save containers, got %zu\n", saveContainers); return 1; }
    uint64_t v = 0; std::string mf;
    if (readTsFromSlot(scidDir, 0, v, mf) != 1700000000ULL || v != 6) { std::printf("FAIL: SARC0000 altered\n"); return 1; }

    // 2. Verify independent archive holds EXACTLY 30 entries (#6..#35)
    size_t histCount = 0;
    for (auto& e : fs::directory_iterator(addonData / L"history")) {
        if (e.is_directory()) ++histCount;
    }
    if (histCount != 30) { std::printf("FAIL: expected 30 archives, got %zu\n", histCount); return 1; }

    // 3. Drive Kerosene tick -> 2 top actions (capture + refresh) + 30 entries = 32 actions
    g_mock.tickFn(g_mock.tickUser, 0.016);
    g_mock.tickFn(g_mock.tickUser, 0.016);
    if (g_mock.actions.size() != 32) { std::printf("FAIL: expected 32 actions, got %zu\n", g_mock.actions.size()); return 1; }

    // 4. Two-press confirm test on entry #20 (index 19 in descending #35..#6 => commit #16!)
    MockAction& pick = g_mock.actions[2 + 19];
    // 1st click -> arm only, MUST NOT modify SARC0015 yet!
    pick.fn(pick.user);
    if (readTsFromSlot(scidDir, 15, v, mf) != 1797200000ULL + 35 * 60 || v != 235) {
        std::printf("FAIL: 1st click modified SARC0015 before confirmation!\n"); return 1;
    }
    // 2nd click -> confirms & atomically restores commit #16 into SARC0015\v236!
    pick.fn(pick.user);
    g_mock.tickFn(g_mock.tickUser, 0.016);
    uint64_t restoredTs = readTsFromSlot(scidDir, 15, v, mf);
    if (restoredTs != 1797200000ULL + 16 * 60 || v != 236 || mf != "SARC0015") {
        std::printf("FAIL: restored SARC0015 expected v236 ts=%llu got v%llu ts=%llu mf=%s\n",
                    1797200000ULL + 16 * 60, v, restoredTs, mf.c_str());
        return 1;
    }
    if (fs::exists(autoDir / L"v235")) { std::printf("FAIL: old v235 not pruned\n"); return 1; }

    // 5. Clean shutdown & unload
    fnShut();
    if (!FreeLibrary(mod)) { std::printf("FAIL: FreeLibrary err=%lu\n", GetLastError()); return 1; }

    std::printf("[PASS] v2.0.0 independent 30-slot manager verified: 35 rapid hooked commits -> zero manual slots touched, exact 30 archives, two-press confirm restored #16 into SARC0015\\v236, clean unload!\n");
    fs::remove_all(tempRoot);
    return 0;
}
