// AlwaysNonLethal.asi v1.1.0 - 杀人永远非致命 + 不增加邪恶值 (GTA VI 1.0.2.1 / Vodka, Larp, Nerr, VIctory + ViceHook + Kerosene 1.1)
//
// 核心机制（基于 game_scarlett_master.exe build 1794606036 静态逆向核验）：
//   1. 原生死亡状态机（g_PedDeathState @ base+0x07C331D8）：
//      0..3 = 存活/受伤/倒地挣扎，4 = 被击晕（非致命，IS_PED_DEAD_OR_DYING 返回 false、WAS_PED_KNOCKED_OUT 返回 true），
//      5/6 = 濒死/死亡（致命）。
//   2. 8 处零指令重定位 5 字节 E8/E9 rel32 调用点钩子（全部走 ±1.8 GB 近页 8 字节对齐跳板，严格校验 PE 与 16 条特征字节）：
//      - [1] 0x026D2909 (call EvaluateInstantKill 0x026D4260)：爆头/处决瞬杀转为原生 SHOULD_KNOCK_OUT (0x80)。
//      - [2] 0x026D376F (call ApplyHealth 0x0191D850)：主伤害管线致死扣血直接转为原生 ApplyKnockOutHit (0x01C2B830)。
//      - [3] 0x026D4866 (call ApplyHealth 0x0191D850)：近战终结/子伤害管线致死扣血转为原生击晕。
//      - [4] 0x04668B8C & [5] 0x04668BAA (0x046688F0 内 SetPedHealth(0) 与 SetPedDeathStateOnPed(5))：阻止倒地流血/任务态转死。
//      - [6] 0x0138DB02 (jmp OnDeathStateChanged 0x04BB8D00，CPedHealthComponent::SetDeathState 唯一出口)：
//            终极总闸——封堵全程序 16 处写入 DeathState=5/6 的所有旁路（含车内死亡/二次补刀/物理碾压/火焰/溺水/脚本），
//            强制改回 DeathState=4（击晕）并维持血量 >= 10，确保人类 NPC 绝不进入死亡态。
//      - [7] 0x02849E3D (call ApplyTemperamentDelta 0x02848910) & [8] 0x0284862B (jmp ApplyTemperamentDelta 0x02848910)：
//            封堵全程序仅有的 2 处犯罪画像（邪恶值 / Temperament）扣分入口，直接拦截所有 delta < 0 的负向惩罚，
//            既不扣分也不弹负向图标，同时放行正向加分与 Kerosene 手动调节。
//   3. 安全边界：始终放行主角（IsPlayerPed / g_LocalPlayerPed）与动物（IsHumanModelType）；
//      已死亡尸体（oldState >= 5）不强行复活；卸载或热重载时无损还原全部原始字节。
#define NOMINMAX
#include "kerosene_addon.h"
#include "main.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace {

constexpr const char* kVersion = "1.1.0";
constexpr const char* kAddonId = "wuruoye.always-non-lethal";
constexpr uint32_t kExpectedBuild = 1794606036u;       // 0x6AF783D4 (GTA VI 1.0.2.1)
constexpr uint32_t kExpectedImageSize = 0x0B06D000u;

// Verified 1.0.2.1 globals & engine helper RVAs
constexpr uint64_t kLocalPlayerPedRva   = 0x0AB56E38ull;  // CPed* g_LocalPlayerPed
constexpr uint64_t kEntityPoolsRva      = 0x0ABBE7C0ull;  // void* g_EntityPools[32]
constexpr uint64_t kGetDeathStateRva    = 0x04E23950ull;  // uint8_t (uint32_t ecsId)
constexpr uint64_t kIsPlayerPedRva      = 0x04E52850ull;  // uint8_t (uint32_t ecsId)
constexpr uint64_t kIsHumanModelRva     = 0x04EAD9E0ull;  // uint8_t (uint32_t modelType)
constexpr uint64_t kGetPedHealthRva     = 0x0062DE50ull;  // float (void* ped)
constexpr uint64_t kApplyKnockOutRva    = 0x01C2B830ull;  // void (calc, resp, victim, dmg, bFlag, p5, p6)
constexpr uint64_t kSetPedKnockedOutRva = 0x01FC7960ull;  // void (void* ped, uint8_t ko)
constexpr uint64_t kGetVehSeatMgrRva    = 0x04EB3780ull;  // void* (uint32_t vehEcsId)
constexpr uint64_t kGetVehDriverRva     = 0x04EB37F0ull;  // void* (void* seatMgrPlus40)
constexpr uint64_t kGetTempObjRva       = 0x01B36C20ull;  // void* (uint32_t charKey)

// Verified 1.0.2.1 E8/E9 rel32 call/jmp sites & original callees
constexpr uint64_t kSiteInstantKillRva       = 0x026D2909ull;
constexpr uint64_t kCalleeInstantKillRva     = 0x026D4260ull;

constexpr uint64_t kSiteLethalHealthRva      = 0x026D376Full;
constexpr uint64_t kSiteSubHealthRva         = 0x026D4866ull;
constexpr uint64_t kCalleeApplyHealthRva     = 0x0191D850ull;

constexpr uint64_t kSiteDyingHealth0Rva      = 0x04668B8Cull;
constexpr uint64_t kCalleeSetPedHealthRva    = 0x0191D9B0ull;

constexpr uint64_t kSiteDyingState5Rva       = 0x04668BAAull;
constexpr uint64_t kCalleeSetDeathStateRva   = 0x01FC7AF0ull;

constexpr uint64_t kSiteOnDeathStateChgRva   = 0x0138DB02ull;  // E9 jmp -> OnDeathStateChanged
constexpr uint64_t kCalleeOnDeathStateChgRva = 0x04BB8D00ull;

constexpr uint64_t kSiteTempDeltaActionRva   = 0x02849E3Dull;  // E8 call -> ApplyTemperamentDelta
constexpr uint64_t kSiteTempDeltaDirectRva   = 0x0284862Bull;  // E9 jmp  -> ApplyTemperamentDelta
constexpr uint64_t kCalleeTempDeltaRva       = 0x02848910ull;

// Protagonist Temperament keys (joaat("jason"), joaat("lucia"))
constexpr uint32_t kCharKeyJason = 0x257E5BACu;
constexpr uint32_t kCharKeyLucia = 0x2FE5AF54u;

// Engine function pointer types (Windows x64 ABI)
using GetDeathStateFn      = uint8_t(__fastcall*)(uint32_t ecsId);
using IsPlayerPedFn        = uint8_t(__fastcall*)(uint32_t ecsId);
using IsHumanModelFn       = uint8_t(__fastcall*)(uint32_t modelType);
using GetPedHealthFn       = float(__fastcall*)(void* ped);
using ApplyKnockOutFn      = void(__fastcall*)(void* calc, void* outResp, void* victim, float dmg, uint8_t bFlag,
                                               void* p5, void* p6);
using SetPedKnockedOutFn   = void(__fastcall*)(void* ped, uint8_t ko);
using GetVehSeatMgrFn      = void*(__fastcall*)(uint32_t vehEcsId);
using GetVehDriverFn       = void*(__fastcall*)(void* seatMgrPlus40);
using GetTempObjFn         = void*(__fastcall*)(uint32_t charKey);

using EvalInstantKillFn    = uint8_t(__fastcall*)(uint32_t weaponHash, void* victim, void* weaponInfo, void* outResp,
                                                  uint64_t* pDamageFlags, void* arg6, float arg7, void* arg8);
using ApplyHealthFn        = void(__fastcall*)(void* calc, void* victim, float newHealth, void* outResp, void* p5,
                                               void* p6, void* p7);
using SetPedHealthFn       = void(__fastcall*)(void* ped, float newHealth, uint8_t bFlag);
using SetDeathStateFn      = void(__fastcall*)(void* ped, int32_t state);
using OnDeathStateChgFn    = void(__fastcall*)(void* healthComp, int32_t oldState, int32_t newState);
using ApplyTempDeltaFn     = void(__fastcall*)(void* tempObj, uint32_t actionHash, float delta);

struct ByteSig {
    const char* name;
    uint64_t rva;
    uint8_t len;
    uint8_t bytes[20];
};

// Exact byte signatures verified against game_scarlett_master.exe 1.0.2.1
constexpr ByteSig kRequiredSigs[] = {
    {"call_InstantKill", 0x026D2904ull, 14,
     {0x48, 0x89, 0x44, 0x24, 0x28, 0xE8, 0x52, 0x19, 0x00, 0x00, 0x41, 0x8A, 0x4D, 0x08}},
    {"call_LethalApplyHealth", 0x026D376Aull, 15,
     {0x48, 0x89, 0x44, 0x24, 0x28, 0xE8, 0xDC, 0xA0, 0x24, 0xFF, 0xE9, 0xE9, 0x01, 0x00, 0x00}},
    {"call_SubApplyHealth", 0x026D4861ull, 14,
     {0x48, 0x89, 0x44, 0x24, 0x20, 0xE8, 0xE5, 0x8F, 0x24, 0xFF, 0xF6, 0x47, 0x08, 0x04}},
    {"call_DyingSetHealth0", 0x04668B82ull, 15,
     {0xC5, 0xF0, 0x57, 0xC9, 0x48, 0x89, 0xF1, 0x41, 0xB0, 0x01, 0xE8, 0x1F, 0x4E, 0x2B, 0xFD}},
    {"call_DyingSetState5", 0x04668BA2ull, 13,
     {0x48, 0x89, 0xF1, 0xBA, 0x05, 0x00, 0x00, 0x00, 0xE8, 0x41, 0xEF, 0x95, 0xFD}},
    {"jmp_OnDeathStateChanged", 0x0138DAF6ull, 17,
     {0x8B, 0x05, 0x44, 0x14, 0x83, 0x09, 0x89, 0x81, 0xAC, 0x00, 0x00, 0x00, 0xE9, 0xF9, 0xB1, 0x82, 0x03}},
    {"call_TempDeltaFromAction", 0x02849E35ull, 13,
     {0xC5, 0xF9, 0x6F, 0xF0, 0xC5, 0xF9, 0x6F, 0xD6, 0xE8, 0xCE, 0xEA, 0xFF, 0xFF}},
    {"jmp_TempDeltaDirect", 0x02848620ull, 16,
     {0x89, 0xF2, 0x48, 0x83, 0xC4, 0x38, 0x5B, 0x5F, 0x5E, 0x41, 0x5E, 0xE9, 0xE0, 0x02, 0x00, 0x00}},
    {"GetDeathState", kGetDeathStateRva, 12,
     {0x81, 0xE1, 0xFF, 0xFF, 0x01, 0x00, 0x81, 0xF9, 0xFF, 0xFF, 0x01, 0x00}},
    {"IsPlayerPed", kIsPlayerPedRva, 12,
     {0xE9, 0x0B, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}},
    {"IsHumanModelType", kIsHumanModelRva, 12,
     {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x07, 0x00, 0x00, 0x00, 0x34, 0x01, 0x48}},
    {"GetPedHealth", kGetPedHealthRva, 12,
     {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53}},
    {"ApplyKnockOutHit", kApplyKnockOutRva, 12,
     {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x88}},
    {"SetPedKnockedOut", kSetPedKnockedOutRva, 12,
     {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x48, 0x8B, 0x99, 0x9C}},
    {"GetVehSeatMgr", kGetVehSeatMgrRva, 12,
     {0xB8, 0x11, 0x05, 0x00, 0x00, 0x48, 0x8D, 0x15, 0x24, 0xBC, 0xD0, 0x05}},
    {"GetVehDriver", kGetVehDriverRva, 12,
     {0x0F, 0xB6, 0x01, 0x48, 0x83, 0xF8, 0x0F, 0x77, 0x5D, 0x8B, 0x54, 0x81}},
};

enum ScopeMode : int32_t {
    SCOPE_ALL_HUMAN_NPCS = 0,  // 全部人类NPC（含爆炸/撞击/倒地流血/车内，最防误杀）
    SCOPE_PLAYER_ONLY    = 1,  // 仅玩家造成的伤害（含座驾撞击与 30 秒内流血）
};

struct RuntimeConfig {
    std::atomic<bool> enabled{true};
    std::atomic<int32_t> scope{SCOPE_ALL_HUMAN_NPCS};
    std::atomic<bool> protectKnockedOut{true};
    std::atomic<bool> preventBleedout{true};
    std::atomic<bool> blockEvilScore{true};
};

struct HookStats {
    std::atomic<uint64_t> lethalToKo{0};
    std::atomic<uint64_t> instantKillBlocked{0};
    std::atomic<uint64_t> koProtected{0};
    std::atomic<uint64_t> bleedoutBlocked{0};
    std::atomic<uint64_t> deathStateBlocked{0};
    std::atomic<uint64_t> evilBlocked{0};
    std::atomic<uint64_t> sehFaults{0};
};

struct CallHookSlot {
    const char* name;
    uint64_t callSiteRva;
    uint64_t origCalleeRva;
    void* detourFn;
    int32_t origRel;
    uint8_t* stubAddr;
    bool patched;
};

constexpr size_t kRecentRingSize = 64;
struct RecentPlayerTargetRing {
    std::atomic<uint32_t> ecsIds[kRecentRingSize];
    std::atomic<uint64_t> tickMs[kRecentRingSize];
    std::atomic<uint32_t> cursor{0};

    void record(uint32_t ecsId) {
        if (!ecsId) return;
        const uint64_t now = GetTickCount64();
        for (size_t i = 0; i < kRecentRingSize; ++i) {
            if (ecsIds[i].load(std::memory_order_relaxed) == ecsId) {
                tickMs[i].store(now, std::memory_order_relaxed);
                return;
            }
        }
        const uint32_t idx = cursor.fetch_add(1, std::memory_order_relaxed) % kRecentRingSize;
        ecsIds[idx].store(ecsId, std::memory_order_relaxed);
        tickMs[idx].store(now, std::memory_order_relaxed);
    }

    bool containsRecent(uint32_t ecsId, uint64_t maxAgeMs) const {
        if (!ecsId) return false;
        const uint64_t now = GetTickCount64();
        for (size_t i = 0; i < kRecentRingSize; ++i) {
            if (ecsIds[i].load(std::memory_order_relaxed) == ecsId) {
                const uint64_t ts = tickMs[i].load(std::memory_order_relaxed);
                if (ts != 0 && now >= ts && (now - ts) <= maxAgeMs) return true;
            }
        }
        return false;
    }

    void clear() {
        for (size_t i = 0; i < kRecentRingSize; ++i) {
            ecsIds[i].store(0, std::memory_order_relaxed);
            tickMs[i].store(0, std::memory_order_relaxed);
        }
    }
};

// ---------------------------------------------------------------------------
// Global state
// ---------------------------------------------------------------------------
RuntimeConfig g_cfg;
HookStats g_stats;
RecentPlayerTargetRing g_recentPlayerTargets;

uint64_t g_base = 0;
uint8_t* g_stubPage = nullptr;  // 4 KB near-page trampoline; never freed on unload
int g_bindState = 0;            // 0=unchecked, 1=verified, -1=failed
std::string g_bindError;
std::atomic<bool> g_shuttingDown{false};
std::atomic<int32_t> g_inHookCount{0};
thread_local bool tls_inHealthBump = false;

GetDeathStateFn g_fnGetDeathState = nullptr;
IsPlayerPedFn g_fnIsPlayerPed = nullptr;
IsHumanModelFn g_fnIsHumanModel = nullptr;
GetPedHealthFn g_fnGetPedHealth = nullptr;
ApplyKnockOutFn g_fnApplyKnockOut = nullptr;
SetPedKnockedOutFn g_fnSetPedKnockedOut = nullptr;
GetVehSeatMgrFn g_fnGetVehSeatMgr = nullptr;
GetVehDriverFn g_fnGetVehDriver = nullptr;
GetTempObjFn g_fnGetTempObj = nullptr;

EvalInstantKillFn g_origInstantKill = nullptr;
ApplyHealthFn g_origApplyHealth = nullptr;
SetPedHealthFn g_origSetPedHealth = nullptr;
SetDeathStateFn g_origSetDeathState = nullptr;
OnDeathStateChgFn g_origOnDeathStateChg = nullptr;
ApplyTempDeltaFn g_origApplyTempDelta = nullptr;

// Menu & lifecycle handles
const KeroseneApiV1* g_api = nullptr;
KeroMenu g_mainMenu = 0;
KeroItem g_itemEnabled = 0;
KeroItem g_itemScope = 0;
KeroItem g_itemProtectKo = 0;
KeroItem g_itemPreventBleedout = 0;
KeroItem g_itemBlockEvil = 0;
bool g_announcedOnce = false;
double g_elapsedSec = 0.0;
HMODULE g_selfModule = nullptr;
std::wstring g_iniPath;

// Forward declarations for detours
uint8_t __fastcall detourInstantKill(uint32_t weaponHash, void* victim, void* weaponInfo, void* outResp,
                                     uint64_t* pDamageFlags, void* arg6, float arg7, void* arg8);
void __fastcall detourLethalApplyHealth(void* calc, void* victim, float newHealth, void* outResp, void* p5, void* p6,
                                        void* p7);
void __fastcall detourSubApplyHealth(void* calc, void* victim, float newHealth, void* outResp, void* p5, void* p6,
                                     void* p7);
void __fastcall detourDyingSetHealth0(void* ped, float newHealth, uint8_t bFlag);
void __fastcall detourDyingSetState5(void* ped, int32_t state);
void __fastcall detourOnDeathStateChanged(void* healthComp, int32_t oldState, int32_t newState);
void __fastcall detourApplyTempDelta(void* tempObj, uint32_t actionHash, float delta);

constexpr int kTotalHooks = 8;
CallHookSlot g_hooks[kTotalHooks] = {
    {"InstantKill", kSiteInstantKillRva, kCalleeInstantKillRva, reinterpret_cast<void*>(&detourInstantKill), 0, nullptr,
     false},
    {"LethalApplyHealth", kSiteLethalHealthRva, kCalleeApplyHealthRva,
     reinterpret_cast<void*>(&detourLethalApplyHealth), 0, nullptr, false},
    {"SubApplyHealth", kSiteSubHealthRva, kCalleeApplyHealthRva, reinterpret_cast<void*>(&detourSubApplyHealth), 0,
     nullptr, false},
    {"DyingSetHealth0", kSiteDyingHealth0Rva, kCalleeSetPedHealthRva, reinterpret_cast<void*>(&detourDyingSetHealth0),
     0, nullptr, false},
    {"DyingSetState5", kSiteDyingState5Rva, kCalleeSetDeathStateRva, reinterpret_cast<void*>(&detourDyingSetState5), 0,
     nullptr, false},
    {"OnDeathStateChanged", kSiteOnDeathStateChgRva, kCalleeOnDeathStateChgRva,
     reinterpret_cast<void*>(&detourOnDeathStateChanged), 0, nullptr, false},
    {"TempDeltaFromAction", kSiteTempDeltaActionRva, kCalleeTempDeltaRva,
     reinterpret_cast<void*>(&detourApplyTempDelta), 0, nullptr, false},
    {"TempDeltaDirect", kSiteTempDeltaDirectRva, kCalleeTempDeltaRva, reinterpret_cast<void*>(&detourApplyTempDelta),
     0, nullptr, false},
};

// ---------------------------------------------------------------------------
// Logging & string helpers
// ---------------------------------------------------------------------------
void logMsg(int level, const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (g_api && g_api->log) {
        g_api->log(g_api->context, level, buf);
    } else {
        char tagged[1120];
        snprintf(tagged, sizeof(tagged), "[AlwaysNonLethal] %s", buf);
        logLine(tagged);
    }
}

void notifyMsg(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (g_api && g_api->notify) {
        g_api->notify(g_api->context, buf);
    } else {
        showNotification(buf);
    }
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    std::wstring w(n > 0 ? n : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n);
    return w;
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n : 0, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// ---------------------------------------------------------------------------
// Pure-POD SEH helpers (zero C++ destructors inside __try/__except functions)
// ---------------------------------------------------------------------------
bool sehPeek(uint64_t addr, void* out, size_t n) {
    if (addr < 0x10000ull || !out || n == 0) return false;
    __try {
        std::memcpy(out, reinterpret_cast<const void*>(addr), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool sehWriteRel32(uint64_t siteDispAddr, int32_t rel) {
    void* at = reinterpret_cast<void*>(siteDispAddr);
    DWORD oldProt = 0;
    if (!VirtualProtect(at, 4, PAGE_EXECUTE_READWRITE, &oldProt)) return false;
    bool ok = true;
    __try {
        *static_cast<volatile int32_t*>(at) = rel;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    DWORD tmp = 0;
    VirtualProtect(at, 4, oldProt, &tmp);
    FlushInstructionCache(GetCurrentProcess(), at, 4);
    return ok;
}

void sehWriteStubTarget(uint8_t* stubAddr, uint64_t target) {
    if (!stubAddr) return;
    __try {
        *reinterpret_cast<volatile uint64_t*>(stubAddr + 8) = target;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    FlushInstructionCache(GetCurrentProcess(), stubAddr, 16);
}

struct PedProbe {
    bool valid;
    bool isPlayer;
    bool isHuman;
    uint32_t ecsId;
    uint8_t deathState;
};

PedProbe sehProbePed(void* ped) {
    PedProbe out{};
    if (!ped || reinterpret_cast<uintptr_t>(ped) < 0x10000ull) return out;
    __try {
        const auto* base = static_cast<const uint8_t*>(ped);
        const uint32_t ecsId = *reinterpret_cast<const uint32_t*>(base + 0x9C);
        if (ecsId == 0 || (ecsId & 0x1FFFFu) == 0x1FFFFu) return out;
        out.ecsId = ecsId;

        void* localPlayer = *reinterpret_cast<void* const*>(g_base + kLocalPlayerPedRva);
        if (ped == localPlayer || (g_fnIsPlayerPed && g_fnIsPlayerPed(ecsId) != 0)) {
            out.valid = true;
            out.isPlayer = true;
            return out;
        }

        const void* modelInfo = *reinterpret_cast<void* const*>(base + 0x20);
        if (modelInfo && reinterpret_cast<uintptr_t>(modelInfo) >= 0x10000ull && g_fnIsHumanModel) {
            const uint32_t modelType =
                *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(modelInfo) + 0x264);
            out.isHuman = (g_fnIsHumanModel(modelType) != 0);
        }
        out.deathState = g_fnGetDeathState ? g_fnGetDeathState(ecsId) : 0;
        out.valid = true;
        return out;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_stats.sehFaults.fetch_add(1, std::memory_order_relaxed);
        return PedProbe{};
    }
}

void* sehReadHealthCompPed(void* healthComp) {
    if (!healthComp || reinterpret_cast<uintptr_t>(healthComp) < 0x10000ull) return nullptr;
    __try {
        return *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(healthComp) + 0xD20);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_stats.sehFaults.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
}

bool sehSetHealthCompState4(void* healthComp) {
    if (!healthComp || reinterpret_cast<uintptr_t>(healthComp) < 0x10000ull) return false;
    __try {
        *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(healthComp) + 0xA8) = 4;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_stats.sehFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}

bool sehReadTempScore(uint32_t charKey, float* outScore, int32_t* outCond) {
    if (!g_fnGetTempObj) return false;
    __try {
        void* obj = g_fnGetTempObj(charKey);
        if (!obj || reinterpret_cast<uintptr_t>(obj) < 0x10000ull) return false;
        const auto* p = static_cast<const uint8_t*>(obj);
        if (outScore) *outScore = *reinterpret_cast<const float*>(p + 0x144);
        if (outCond) *outCond = *reinterpret_cast<const int32_t*>(p + 0x148);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* sehResolveEntityHandle(uint32_t handle) {
    const uint32_t index = handle & 0x1FFFFu;
    if (index == 0x1FFFFu) return nullptr;
    __try {
        const uint32_t poolId = (handle >> 17) & 0x1Fu;
        void* const* pools = reinterpret_cast<void* const*>(g_base + kEntityPoolsRva);
        const uint8_t* pool = static_cast<const uint8_t*>(pools[poolId]);
        if (!pool) return nullptr;
        const uint32_t* meta = *reinterpret_cast<const uint32_t* const*>(pool + 0x28);
        const uint32_t mask = *reinterpret_cast<const uint32_t*>(pool + 0x30);
        if (!meta) return nullptr;
        const uint32_t entry = meta[index];
        const uint32_t gen = (entry >> 17) & 0x3FFu;
        if (gen != (handle >> 22)) return nullptr;
        if ((entry & mask) != mask) return nullptr;
        const uint32_t stride = *reinterpret_cast<const uint32_t*>(pool + 0x08);
        uint8_t* items = *reinterpret_cast<uint8_t* const*>(pool + 0x00);
        if (!items) return nullptr;
        return items + static_cast<uint64_t>(stride) * index;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_stats.sehFaults.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
}

bool sehIsCalcAttackerPlayer(void* calc) {
    if (!calc || reinterpret_cast<uintptr_t>(calc) < 0x10000ull) return false;
    __try {
        const uint32_t attackerHandle = *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(calc) + 0x60);
        void* attacker = sehResolveEntityHandle(attackerHandle);
        if (!attacker) return false;

        void* localPlayer = *reinterpret_cast<void* const*>(g_base + kLocalPlayerPedRva);
        if (attacker == localPlayer) return true;

        const auto* ent = static_cast<const uint8_t*>(attacker);
        const uint8_t entType = ent[0x30];
        if (entType == 3) {
            const uint32_t ecsId = *reinterpret_cast<const uint32_t*>(ent + 0x9C);
            return g_fnIsPlayerPed && g_fnIsPlayerPed(ecsId) != 0;
        }
        if (entType == 2 && g_fnGetVehSeatMgr && g_fnGetVehDriver) {
            const uint32_t vehEcsId = *reinterpret_cast<const uint32_t*>(ent + 0x9C);
            void* seatMgr = g_fnGetVehSeatMgr(vehEcsId);
            if (!seatMgr) return false;
            void* driver = g_fnGetVehDriver(static_cast<uint8_t*>(seatMgr) + 0x40);
            if (!driver) return false;
            if (driver == localPlayer) return true;
            const uint32_t drvEcsId = *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(driver) + 0x9C);
            return g_fnIsPlayerPed && g_fnIsPlayerPed(drvEcsId) != 0;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_stats.sehFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}

void* sehRecoverCalcFromFlags(uint64_t* pDamageFlags, void* expectedVictim, uint32_t expectedWeaponHash) {
    if (!pDamageFlags || reinterpret_cast<uintptr_t>(pDamageFlags) < 0x10010ull) return nullptr;
    __try {
        uint8_t* candidate = reinterpret_cast<uint8_t*>(pDamageFlags) - 0x10;
        void* victimField = *reinterpret_cast<void**>(candidate + 0x20);
        uint32_t weaponField = *reinterpret_cast<uint32_t*>(candidate + 0x7C);
        if (victimField == expectedVictim && weaponField == expectedWeaponHash) {
            return candidate;
        }
        return nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool sehMarkShouldKnockOut(void* outResp, uint64_t* pDamageFlags) {
    if (!outResp) return false;
    __try {
        auto* r = static_cast<uint8_t*>(outResp);
        r[0x08] = static_cast<uint8_t>((r[0x08] & 0xBBu) | 0x80u);
        r[0x09] = static_cast<uint8_t>(r[0x09] | 0x02u);
        if (pDamageFlags) {
            *pDamageFlags &= ~2ull;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_stats.sehFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}

bool sehExecuteKnockOut(void* calc, void* outResp, void* victim) {
    if (!calc || !outResp || !victim || !g_fnApplyKnockOut || !g_fnGetPedHealth) return false;
    __try {
        auto* r = static_cast<uint8_t*>(outResp);
        r[0x08] = static_cast<uint8_t>(r[0x08] & 0xBBu);
        r[0x09] = static_cast<uint8_t>(r[0x09] | 0x02u);
        float curHp = g_fnGetPedHealth(victim);
        if (!(curHp > 0.0f) || curHp < 1.0f) curHp = 1.0f;
        g_fnApplyKnockOut(calc, outResp, victim, curHp, 0, nullptr, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_stats.sehFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}

bool sehBlockDamagedKnockedOut(void* outResp) {
    if (!outResp) return false;
    __try {
        auto* r = static_cast<uint8_t*>(outResp);
        r[0x08] = static_cast<uint8_t>((r[0x08] & 0xCBu) | 0x20u);
        *reinterpret_cast<float*>(r + 0x10) = 0.0f;
        *reinterpret_cast<float*>(r + 0x14) = 0.0f;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_stats.sehFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}

bool sehIsResponseLethal(void* outResp) {
    if (!outResp) return false;
    __try {
        return (static_cast<const uint8_t*>(outResp)[0x08] & 0x44u) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool sehKeepPedAliveHealth(void* ped, float minHp, uint8_t bFlag) {
    if (!ped || !g_fnGetPedHealth || !g_origSetPedHealth) return false;
    __try {
        const float hp = g_fnGetPedHealth(ped);
        if (hp < minHp) {
            g_origSetPedHealth(ped, minHp, bFlag);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_stats.sehFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}

bool sehForcePedKnockedOutState(void* ped) {
    if (!ped || !g_fnSetPedKnockedOut) return false;
    __try {
        g_fnSetPedKnockedOut(ped, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_stats.sehFaults.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
}

// ---------------------------------------------------------------------------
// Scope & eligibility check
// ---------------------------------------------------------------------------
bool matchesScope(void* calc, uint32_t victimEcsId) {
    const bool byPlayer = calc ? sehIsCalcAttackerPlayer(calc) : false;
    if (byPlayer) {
        g_recentPlayerTargets.record(victimEcsId);
    }
    if (g_cfg.scope.load(std::memory_order_relaxed) == SCOPE_ALL_HUMAN_NPCS) {
        return true;
    }
    return byPlayer || g_recentPlayerTargets.containsRecent(victimEcsId, 30000ull);
}

// ---------------------------------------------------------------------------
// Hook Detours (all 8 call/jmp sites)
// ---------------------------------------------------------------------------
struct InHookGuard {
    InHookGuard() { g_inHookCount.fetch_add(1, std::memory_order_acquire); }
    ~InHookGuard() { g_inHookCount.fetch_sub(1, std::memory_order_release); }
};

uint8_t __fastcall detourInstantKill(uint32_t weaponHash, void* victim, void* weaponInfo, void* outResp,
                                     uint64_t* pDamageFlags, void* arg6, float arg7, void* arg8) {
    InHookGuard guard;
    const uint8_t orig = g_origInstantKill(weaponHash, victim, weaponInfo, outResp, pDamageFlags, arg6, arg7, arg8);
    if (!g_cfg.enabled.load(std::memory_order_relaxed) || g_shuttingDown.load(std::memory_order_relaxed)) {
        return orig;
    }

    const PedProbe p = sehProbePed(victim);
    if (!p.valid || p.isPlayer || !p.isHuman) return orig;

    void* calc = sehRecoverCalcFromFlags(pDamageFlags, victim, weaponHash);
    if (!matchesScope(calc, p.ecsId)) return orig;

    if (orig == 0) return 0;

    if (p.deathState <= 3) {
        if (sehMarkShouldKnockOut(outResp, pDamageFlags)) {
            g_stats.instantKillBlocked.fetch_add(1, std::memory_order_relaxed);
            return 0;
        }
    } else if (p.deathState == 4 && g_cfg.protectKnockedOut.load(std::memory_order_relaxed)) {
        g_stats.koProtected.fetch_add(1, std::memory_order_relaxed);
        return 0;
    }
    return orig;
}

void handleApplyHealthHook(void* calc, void* victim, float newHealth, void* outResp, void* p5, void* p6, void* p7,
                           bool isAlwaysLethalSite) {
    InHookGuard guard;
    if (!g_cfg.enabled.load(std::memory_order_relaxed) || g_shuttingDown.load(std::memory_order_relaxed)) {
        g_origApplyHealth(calc, victim, newHealth, outResp, p5, p6, p7);
        return;
    }

    const PedProbe p = sehProbePed(victim);
    if (!p.valid || p.isPlayer || !p.isHuman) {
        g_origApplyHealth(calc, victim, newHealth, outResp, p5, p6, p7);
        return;
    }

    if (!matchesScope(calc, p.ecsId)) {
        g_origApplyHealth(calc, victim, newHealth, outResp, p5, p6, p7);
        return;
    }

    const bool lethal = isAlwaysLethalSite || !(newHealth > 0.0001f) || sehIsResponseLethal(outResp);

    if (p.deathState == 4) {
        if (g_cfg.protectKnockedOut.load(std::memory_order_relaxed) && sehBlockDamagedKnockedOut(outResp)) {
            g_stats.koProtected.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        g_origApplyHealth(calc, victim, newHealth, outResp, p5, p6, p7);
        return;
    }

    if (lethal && p.deathState <= 3) {
        if (sehExecuteKnockOut(calc, outResp, victim)) {
            g_stats.lethalToKo.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }

    g_origApplyHealth(calc, victim, newHealth, outResp, p5, p6, p7);
}

void __fastcall detourLethalApplyHealth(void* calc, void* victim, float newHealth, void* outResp, void* p5, void* p6,
                                        void* p7) {
    handleApplyHealthHook(calc, victim, newHealth, outResp, p5, p6, p7, true);
}

void __fastcall detourSubApplyHealth(void* calc, void* victim, float newHealth, void* outResp, void* p5, void* p6,
                                     void* p7) {
    handleApplyHealthHook(calc, victim, newHealth, outResp, p5, p6, p7, false);
}

void __fastcall detourDyingSetHealth0(void* ped, float newHealth, uint8_t bFlag) {
    InHookGuard guard;
    if (!g_cfg.enabled.load(std::memory_order_relaxed) || !g_cfg.preventBleedout.load(std::memory_order_relaxed) ||
        g_shuttingDown.load(std::memory_order_relaxed)) {
        g_origSetPedHealth(ped, newHealth, bFlag);
        return;
    }

    const PedProbe p = sehProbePed(ped);
    if (p.valid && !p.isPlayer && p.isHuman && p.deathState <= 4 && matchesScope(nullptr, p.ecsId)) {
        if (sehKeepPedAliveHealth(ped, 10.0f, bFlag)) {
            return;
        }
    }
    g_origSetPedHealth(ped, newHealth, bFlag);
}

void __fastcall detourDyingSetState5(void* ped, int32_t state) {
    InHookGuard guard;
    if (!g_cfg.enabled.load(std::memory_order_relaxed) || !g_cfg.preventBleedout.load(std::memory_order_relaxed) ||
        g_shuttingDown.load(std::memory_order_relaxed) || state < 5) {
        g_origSetDeathState(ped, state);
        return;
    }

    const PedProbe p = sehProbePed(ped);
    if (p.valid && !p.isPlayer && p.isHuman && p.deathState <= 4 && matchesScope(nullptr, p.ecsId)) {
        if (sehForcePedKnockedOutState(ped)) {
            g_stats.bleedoutBlocked.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    g_origSetDeathState(ped, state);
}

// Master chokepoint: catches EVERY attempt across the entire game to transition an eligible human NPC to DYING(5)/DEAD(6)
void __fastcall detourOnDeathStateChanged(void* healthComp, int32_t oldState, int32_t newState) {
    InHookGuard guard;
    if (!g_cfg.enabled.load(std::memory_order_relaxed) || g_shuttingDown.load(std::memory_order_relaxed) ||
        newState < 5 || oldState >= 5) {
        g_origOnDeathStateChg(healthComp, oldState, newState);
        return;
    }

    void* ped = sehReadHealthCompPed(healthComp);
    const PedProbe p = sehProbePed(ped);
    if (!p.valid || p.isPlayer || !p.isHuman) {
        g_origOnDeathStateChg(healthComp, oldState, newState);
        return;
    }
    if (oldState == 4 && !g_cfg.protectKnockedOut.load(std::memory_order_relaxed)) {
        g_origOnDeathStateChg(healthComp, oldState, newState);
        return;
    }
    if (!matchesScope(nullptr, p.ecsId)) {
        g_origOnDeathStateChg(healthComp, oldState, newState);
        return;
    }

    // Clamp state back to 4 (KNOCKED OUT) before g_PedDeathState[ecsId] or death events see 5/6
    if (sehSetHealthCompState4(healthComp)) {
        const uint64_t cnt = g_stats.deathStateBlocked.fetch_add(1, std::memory_order_relaxed) + 1;
        if (cnt <= 5 || (cnt % 25) == 0) {
            logMsg(KEROSENE_LOG_INFO, "master guard: blocked DeathState %d->%d on ecs=0x%X (total=%llu)", oldState,
                   newState, p.ecsId, static_cast<unsigned long long>(cnt));
        }
        if (oldState != 4) {
            g_origOnDeathStateChg(healthComp, oldState, 4);
        }
        if (!tls_inHealthBump) {
            tls_inHealthBump = true;
            sehKeepPedAliveHealth(ped, 10.0f, 0);
            tls_inHealthBump = false;
        }
        return;
    }

    g_origOnDeathStateChg(healthComp, oldState, newState);
}

// Blocks ALL negative Temperament (邪恶值) deltas while keeping positive gains intact
void __fastcall detourApplyTempDelta(void* tempObj, uint32_t actionHash, float delta) {
    InHookGuard guard;
    if (g_cfg.enabled.load(std::memory_order_relaxed) && g_cfg.blockEvilScore.load(std::memory_order_relaxed) &&
        !g_shuttingDown.load(std::memory_order_relaxed) && delta < 0.0f) {
        const uint64_t cnt = g_stats.evilBlocked.fetch_add(1, std::memory_order_relaxed) + 1;
        if (cnt <= 5 || (cnt % 20) == 0) {
            logMsg(KEROSENE_LOG_INFO, "blocked evil temperament delta=%.2f action=0x%08X (total=%llu)", delta,
                   actionHash, static_cast<unsigned long long>(cnt));
        }
        return;
    }
    g_origApplyTempDelta(tempObj, actionHash, delta);
}

// ---------------------------------------------------------------------------
// Near-page trampoline allocation (anchors outside the image for <1ms init)
// ---------------------------------------------------------------------------
uint8_t* allocNearPage(uint64_t imageBase, uint64_t imageSize) {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const uint64_t gran = si.dwAllocationGranularity ? si.dwAllocationGranularity : 0x10000ull;
    const uint64_t belowStart = (imageBase > gran) ? ((imageBase - gran) & ~(gran - 1)) : gran;
    const uint64_t aboveStart = (imageBase + imageSize + gran - 1) & ~(gran - 1);
    constexpr uint64_t kMaxProbe = 0x58000000ull;  // ~1.37 GB, guarantees all sites in rel32 range

    for (uint64_t d = 0; d < kMaxProbe; d += gran) {
        const uint64_t cands[2] = {
            (belowStart > d) ? (belowStart - d) : 0ull,
            aboveStart + d,
        };
        for (uint64_t cand : cands) {
            if (cand < 0x10000ull) continue;
            MEMORY_BASIC_INFORMATION mi{};
            if (!VirtualQuery(reinterpret_cast<void*>(cand), &mi, sizeof(mi)) || mi.State != MEM_FREE) continue;
            void* p = VirtualAlloc(reinterpret_cast<void*>(cand), 0x1000, MEM_RESERVE | MEM_COMMIT,
                                   PAGE_EXECUTE_READWRITE);
            if (p) return static_cast<uint8_t*>(p);
        }
    }
    return nullptr;
}

bool verifyAndBindEngine() {
    if (g_bindState != 0) return g_bindState > 0;
    g_bindState = -1;

    g_base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t peOff = 0, stamp = 0, imgSize = 0;
    if (!g_base || !sehPeek(g_base + 0x3C, &peOff, 4) || peOff < 0x40 || peOff > 0x1000 ||
        !sehPeek(g_base + peOff + 8, &stamp, 4) || !sehPeek(g_base + peOff + 0x18 + 0x38, &imgSize, 4)) {
        g_bindError = "无法读取游戏主镜像头";
        logMsg(KEROSENE_LOG_ERROR, "bind failed: unreadable game PE header (base=0x%llX)",
               static_cast<unsigned long long>(g_base));
        return false;
    }
    if (stamp != kExpectedBuild || imgSize != kExpectedImageSize) {
        char buf[128];
        snprintf(buf, sizeof(buf), "仅支持 1.0.2.1（当前版本戳 %08X）", stamp);
        g_bindError = buf;
        logMsg(KEROSENE_LOG_ERROR, "bind failed: build mismatch stamp=0x%08X size=0x%08X", stamp, imgSize);
        return false;
    }

    for (const ByteSig& s : kRequiredSigs) {
        uint8_t actual[20] = {};
        if (!sehPeek(g_base + s.rva, actual, s.len) || std::memcmp(actual, s.bytes, s.len) != 0) {
            char buf[128];
            snprintf(buf, sizeof(buf), "特征不匹配: %s (RVA 0x%08X)", s.name, static_cast<uint32_t>(s.rva));
            g_bindError = buf;
            logMsg(KEROSENE_LOG_ERROR, "bind failed: sig mismatch %s @ RVA 0x%08X", s.name,
                   static_cast<uint32_t>(s.rva));
            return false;
        }
    }

    g_fnGetDeathState    = reinterpret_cast<GetDeathStateFn>(g_base + kGetDeathStateRva);
    g_fnIsPlayerPed      = reinterpret_cast<IsPlayerPedFn>(g_base + kIsPlayerPedRva);
    g_fnIsHumanModel     = reinterpret_cast<IsHumanModelFn>(g_base + kIsHumanModelRva);
    g_fnGetPedHealth     = reinterpret_cast<GetPedHealthFn>(g_base + kGetPedHealthRva);
    g_fnApplyKnockOut    = reinterpret_cast<ApplyKnockOutFn>(g_base + kApplyKnockOutRva);
    g_fnSetPedKnockedOut = reinterpret_cast<SetPedKnockedOutFn>(g_base + kSetPedKnockedOutRva);
    g_fnGetVehSeatMgr    = reinterpret_cast<GetVehSeatMgrFn>(g_base + kGetVehSeatMgrRva);
    g_fnGetVehDriver     = reinterpret_cast<GetVehDriverFn>(g_base + kGetVehDriverRva);
    g_fnGetTempObj       = reinterpret_cast<GetTempObjFn>(g_base + kGetTempObjRva);

    g_origInstantKill     = reinterpret_cast<EvalInstantKillFn>(g_base + kCalleeInstantKillRva);
    g_origApplyHealth     = reinterpret_cast<ApplyHealthFn>(g_base + kCalleeApplyHealthRva);
    g_origSetPedHealth    = reinterpret_cast<SetPedHealthFn>(g_base + kCalleeSetPedHealthRva);
    g_origSetDeathState   = reinterpret_cast<SetDeathStateFn>(g_base + kCalleeSetDeathStateRva);
    g_origOnDeathStateChg = reinterpret_cast<OnDeathStateChgFn>(g_base + kCalleeOnDeathStateChgRva);
    g_origApplyTempDelta  = reinterpret_cast<ApplyTempDeltaFn>(g_base + kCalleeTempDeltaRva);

    g_stubPage = allocNearPage(g_base, kExpectedImageSize);
    if (!g_stubPage) {
        g_bindError = "未能在游戏镜像 ±1.4 GB 内分配跳板页";
        logMsg(KEROSENE_LOG_ERROR, "bind failed: allocNearPage returned null");
        return false;
    }

    // 32-byte aligned stubs: 90 90 FF 25 00 00 00 00 <8-byte aligned uint64_t target>
    uint8_t* cursor = g_stubPage;
    for (CallHookSlot& h : g_hooks) {
        if (!sehPeek(g_base + h.callSiteRva + 1, &h.origRel, 4)) {
            g_bindError = "读取原始调用偏移失败";
            return false;
        }
        const int64_t rel = static_cast<int64_t>(reinterpret_cast<uint64_t>(cursor)) -
                            static_cast<int64_t>(g_base + h.callSiteRva + 5);
        if (rel < INT32_MIN || rel > INT32_MAX) {
            g_bindError = "跳板页超出 rel32 跳转范围";
            logMsg(KEROSENE_LOG_ERROR, "bind failed: stub out of rel32 range for %s", h.name);
            return false;
        }
        static const uint8_t kNopJmpRip0[8] = {0x90, 0x90, 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
        std::memcpy(cursor, kNopJmpRip0, sizeof(kNopJmpRip0));
        const uint64_t target = reinterpret_cast<uint64_t>(h.detourFn);
        std::memcpy(cursor + 8, &target, 8);
        h.stubAddr = cursor;
        cursor += 32;
    }
    FlushInstructionCache(GetCurrentProcess(), g_stubPage, 512);

    g_bindState = 1;
    logMsg(KEROSENE_LOG_INFO, "bound 1.0.2.1 ok: base=0x%llX stubPage=%p (%d sites verified)",
           static_cast<unsigned long long>(g_base), g_stubPage, kTotalHooks);
    return true;
}

bool armAllHooks() {
    if (!verifyAndBindEngine()) return false;
    for (CallHookSlot& h : g_hooks) {
        sehWriteStubTarget(h.stubAddr, reinterpret_cast<uint64_t>(h.detourFn));
        if (h.patched) continue;
        const int64_t rel = static_cast<int64_t>(reinterpret_cast<uint64_t>(h.stubAddr)) -
                            static_cast<int64_t>(g_base + h.callSiteRva + 5);
        if (!sehWriteRel32(g_base + h.callSiteRva + 1, static_cast<int32_t>(rel))) {
            g_bindError = std::string("写入钩子失败: ") + h.name;
            logMsg(KEROSENE_LOG_ERROR, "arm failed at %s", h.name);
            return false;
        }
        h.patched = true;
    }
    logMsg(KEROSENE_LOG_INFO, "armed all %d non-lethal + anti-evil hooks", kTotalHooks);
    return true;
}

void disarmAllHooks(bool forShutdown) {
    if (g_bindState <= 0) return;
    int restored = 0;
    for (CallHookSlot& h : g_hooks) {
        if (h.patched) {
            if (sehWriteRel32(g_base + h.callSiteRva + 1, h.origRel)) {
                h.patched = false;
                ++restored;
            }
        }
        if (forShutdown && h.stubAddr) {
            sehWriteStubTarget(h.stubAddr, g_base + h.origCalleeRva);
        }
    }
    if (forShutdown) {
        const ULONGLONG deadline = GetTickCount64() + 250;
        while (g_inHookCount.load(std::memory_order_acquire) > 0 && GetTickCount64() < deadline) {
            Sleep(1);
        }
    }
    if (restored > 0) {
        logMsg(KEROSENE_LOG_INFO, "disarmed %d hooks%s", restored, forShutdown ? " (shutdown)" : "");
    }
}

int countArmedHooks() {
    int n = 0;
    for (const CallHookSlot& h : g_hooks) {
        if (h.patched) ++n;
    }
    return n;
}

// ---------------------------------------------------------------------------
// Settings persistence (AlwaysNonLethal.ini)
// ---------------------------------------------------------------------------
void initConfigPath(const KeroseneApiV1* api) {
    char dirBuf[512] = {};
    if (api && KEROSENE_API_HAS(api, get_data_dir) &&
        api->get_data_dir(api->context, dirBuf, sizeof(dirBuf)) == KEROSENE_OK) {
        g_iniPath = (fs::path(utf8ToWide(dirBuf)) / L"AlwaysNonLethal.ini").wstring();
        return;
    }
    wchar_t modPath[MAX_PATH] = {};
    if (g_selfModule && GetModuleFileNameW(g_selfModule, modPath, MAX_PATH) > 0) {
        g_iniPath = (fs::path(modPath).parent_path() / L"AlwaysNonLethal.ini").wstring();
    }
}

void loadConfigFromDisk() {
    if (g_iniPath.empty()) return;
    std::ifstream in(g_iniPath);
    if (!in.is_open()) return;
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq);
        const int v = std::atoi(line.substr(eq + 1).c_str());
        if (k == "enabled") g_cfg.enabled.store(v != 0, std::memory_order_relaxed);
        else if (k == "scope")
            g_cfg.scope.store(v == SCOPE_PLAYER_ONLY ? SCOPE_PLAYER_ONLY : SCOPE_ALL_HUMAN_NPCS,
                              std::memory_order_relaxed);
        else if (k == "protect_ko") g_cfg.protectKnockedOut.store(v != 0, std::memory_order_relaxed);
        else if (k == "prevent_bleedout") g_cfg.preventBleedout.store(v != 0, std::memory_order_relaxed);
        else if (k == "block_evil") g_cfg.blockEvilScore.store(v != 0, std::memory_order_relaxed);
    }
}

void saveConfigToDisk() {
    if (g_iniPath.empty()) return;
    std::error_code ec;
    fs::create_directories(fs::path(g_iniPath).parent_path(), ec);
    std::ofstream out(g_iniPath, std::ios::trunc);
    if (!out.is_open()) return;
    out << "enabled=" << (g_cfg.enabled.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
    out << "scope=" << g_cfg.scope.load(std::memory_order_relaxed) << "\n";
    out << "protect_ko=" << (g_cfg.protectKnockedOut.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
    out << "prevent_bleedout=" << (g_cfg.preventBleedout.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
    out << "block_evil=" << (g_cfg.blockEvilScore.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
}

// ---------------------------------------------------------------------------
// State setters & Temperament display helper
// ---------------------------------------------------------------------------
const char* tierLabel(float score, int32_t cond) {
    if (cond == 3) return "无可救药";
    if (score > -11.0f) return "专业";
    if (score > -41.0f) return "冷酷";
    if (score > -71.0f) return "暴力";
    return "疯子";
}

void formatTempSummary(char* out, size_t cap) {
    float js = 0.0f, ls = 0.0f;
    int32_t jc = 0, lc = 0;
    const bool okJ = sehReadTempScore(kCharKeyJason, &js, &jc) && std::isfinite(js);
    const bool okL = sehReadTempScore(kCharKeyLucia, &ls, &lc) && std::isfinite(ls);
    if (okJ && okL) {
        snprintf(out, cap, "杰森 %s(%.0f) | 露西亚 %s(%.0f)", tierLabel(js, jc), js, tierLabel(ls, lc), ls);
    } else if (okJ) {
        snprintf(out, cap, "杰森 %s(%.0f)", tierLabel(js, jc), js);
    } else {
        snprintf(out, cap, "进图后读取");
    }
}

void syncToKerosene() {
    if (!g_api) return;
    void* c = g_api->context;
    if (g_itemEnabled && g_api->item_set_toggle) g_api->item_set_toggle(c, g_itemEnabled, g_cfg.enabled.load() ? 1 : 0);
    if (g_itemScope && g_api->item_set_list) g_api->item_set_list(c, g_itemScope, g_cfg.scope.load());
    if (g_itemProtectKo && g_api->item_set_toggle)
        g_api->item_set_toggle(c, g_itemProtectKo, g_cfg.protectKnockedOut.load() ? 1 : 0);
    if (g_itemPreventBleedout && g_api->item_set_toggle)
        g_api->item_set_toggle(c, g_itemPreventBleedout, g_cfg.preventBleedout.load() ? 1 : 0);
    if (g_itemBlockEvil && g_api->item_set_toggle)
        g_api->item_set_toggle(c, g_itemBlockEvil, g_cfg.blockEvilScore.load() ? 1 : 0);
}

void applyEnabledState(bool wantOn, bool announce) {
    if (wantOn) {
        if (!armAllHooks()) {
            g_cfg.enabled.store(false, std::memory_order_release);
            syncToKerosene();
            if (announce) notifyMsg("非致命模式启动失败：%s", g_bindError.c_str());
            return;
        }
        g_cfg.enabled.store(true, std::memory_order_release);
    } else {
        g_cfg.enabled.store(false, std::memory_order_release);
        disarmAllHooks(false);
    }
    saveConfigToDisk();
    syncToKerosene();
    if (announce) {
        notifyMsg(wantOn ? "非致命击倒+防邪恶值已开启" : "非致命击倒已关闭：已恢复原版致死与邪恶值机制");
    }
}

void applyScope(int32_t mode) {
    mode = (mode == SCOPE_PLAYER_ONLY) ? SCOPE_PLAYER_ONLY : SCOPE_ALL_HUMAN_NPCS;
    g_cfg.scope.store(mode, std::memory_order_relaxed);
    saveConfigToDisk();
    syncToKerosene();
}

void applyProtectKo(bool on) {
    g_cfg.protectKnockedOut.store(on, std::memory_order_relaxed);
    saveConfigToDisk();
    syncToKerosene();
}

void applyPreventBleedout(bool on) {
    g_cfg.preventBleedout.store(on, std::memory_order_relaxed);
    saveConfigToDisk();
    syncToKerosene();
}

void applyBlockEvil(bool on) {
    g_cfg.blockEvilScore.store(on, std::memory_order_relaxed);
    saveConfigToDisk();
    syncToKerosene();
}

void resetStats() {
    g_stats.lethalToKo.store(0, std::memory_order_relaxed);
    g_stats.instantKillBlocked.store(0, std::memory_order_relaxed);
    g_stats.koProtected.store(0, std::memory_order_relaxed);
    g_stats.bleedoutBlocked.store(0, std::memory_order_relaxed);
    g_stats.deathStateBlocked.store(0, std::memory_order_relaxed);
    g_stats.evilBlocked.store(0, std::memory_order_relaxed);
    g_stats.sehFaults.store(0, std::memory_order_relaxed);
    g_recentPlayerTargets.clear();
    notifyMsg("非致命模式统计计数已清零");
}

// ---------------------------------------------------------------------------
// Kerosene 1.1 Addon Callbacks
// ---------------------------------------------------------------------------
void KEROSENE_CALL onKeroStatusInfo(void*, char* out, uint32_t cap) {
    if (g_bindState < 0) snprintf(out, cap, "失败: %s", g_bindError.c_str());
    else if (g_cfg.enabled.load() && countArmedHooks() == kTotalHooks)
        snprintf(out, cap, "生效中 (%d/%d 钩子)", kTotalHooks, kTotalHooks);
    else snprintf(out, cap, "已暂停");
}

void KEROSENE_CALL onKeroTempInfo(void*, char* out, uint32_t cap) { formatTempSummary(out, cap); }

void KEROSENE_CALL onKeroStatsInfo(void*, char* out, uint32_t cap) {
    snprintf(out, cap, "击晕%llu / 爆头%llu / 总闸%llu / 邪恶%llu / 护晕%llu",
             static_cast<unsigned long long>(g_stats.lethalToKo.load(std::memory_order_relaxed)),
             static_cast<unsigned long long>(g_stats.instantKillBlocked.load(std::memory_order_relaxed)),
             static_cast<unsigned long long>(g_stats.deathStateBlocked.load(std::memory_order_relaxed)),
             static_cast<unsigned long long>(g_stats.evilBlocked.load(std::memory_order_relaxed)),
             static_cast<unsigned long long>(g_stats.koProtected.load(std::memory_order_relaxed)));
}

void KEROSENE_CALL onKeroToggleEnabled(void*, int32_t v) { applyEnabledState(v != 0, true); }
void KEROSENE_CALL onKeroToggleBlockEvil(void*, int32_t v) { applyBlockEvil(v != 0); }
void KEROSENE_CALL onKeroSelectScope(void*, int32_t v) { applyScope(v); }
void KEROSENE_CALL onKeroToggleProtectKo(void*, int32_t v) { applyProtectKo(v != 0); }
void KEROSENE_CALL onKeroTogglePreventBleedout(void*, int32_t v) { applyPreventBleedout(v != 0); }
void KEROSENE_CALL onKeroResetStats(void*) { resetStats(); }

void KEROSENE_CALL onKeroTick(void*, double dt) {
    g_elapsedSec += dt;

    if (!g_announcedOnce && g_elapsedSec > 4.0) {
        g_announcedOnce = true;
        if (g_cfg.enabled.load(std::memory_order_relaxed) && countArmedHooks() == kTotalHooks) {
            notifyMsg("非致命击倒+防邪恶值 v%s 已生效（Kerosene 扩展菜单可随时开关）", kVersion);
        }
    }
}

}  // namespace

extern "C" {

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    if (!out || out->size < sizeof(KeroseneAddonInfoV1)) return KEROSENE_BAD_ARG;
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 1;
    out->flags = 0;
    snprintf(out->id, sizeof(out->id), "%s", kAddonId);
    snprintf(out->name, sizeof(out->name), "杀人永远非致命");
    snprintf(out->version, sizeof(out->version), "%s", kVersion);
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (!api || api->size < sizeof(KeroseneApiV1)) return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    g_shuttingDown.store(false, std::memory_order_release);
    g_announcedOnce = false;
    g_elapsedSec = 0.0;

    initConfigPath(api);
    loadConfigFromDisk();

    if (g_cfg.enabled.load(std::memory_order_relaxed)) {
        if (!armAllHooks()) {
            g_cfg.enabled.store(false, std::memory_order_release);
        }
    } else {
        verifyAndBindEngine();
    }

    void* c = api->context;
    g_mainMenu = api->menu_create(c, "杀人永远非致命");
    if (KEROSENE_API_HAS(api, add_header)) {
        api->add_header(c, g_mainMenu, "核心控制（Kerosene 扩展菜单可随时开关）");
    }
    api->add_info(c, g_mainMenu, "钩子状态", "显示 1.0.2.1 底层伤害、死亡状态总闸与邪恶值 8 个拦截点绑定状态。",
                  onKeroStatusInfo, nullptr);
    api->add_info(c, g_mainMenu, "当前犯罪画像", "实时显示杰森与露西亚的犯罪画像等级与分数（-100 疯子 ~ +10 专业）。",
                  onKeroTempInfo, nullptr);

    g_itemEnabled = api->add_toggle(
        c, g_mainMenu, "开启杀人永远非致命",
        "所有致死命中与死亡状态转换均强制转为原生击晕态 (DeathState=4) 并保留存活血量，始终放行主角与动物。",
        g_cfg.enabled.load(std::memory_order_relaxed) ? 1 : 0, onKeroToggleEnabled, nullptr);
    g_itemBlockEvil = api->add_toggle(
        c, g_mainMenu, "阻止积累邪恶值（不降犯罪画像）",
        "默认开启：拦截全部负向犯罪画像扣分（开枪/击倒/冲突不再降级也不弹负向图标），正向加分照常生效。",
        g_cfg.blockEvilScore.load(std::memory_order_relaxed) ? 1 : 0, onKeroToggleBlockEvil, nullptr);

    static const char* kScopeLabels[2] = {"全部人类NPC（推荐）", "仅玩家造成的伤害"};
    g_itemScope = api->add_list(c, g_mainMenu, "生效范围",
                                "全部人类NPC可连带防爆炸/油桶/车内误杀；仅玩家模式仅拦截玩家直接攻击与载具撞击。",
                                kScopeLabels, 2, g_cfg.scope.load(std::memory_order_relaxed), onKeroSelectScope,
                                nullptr);
    g_itemProtectKo = api->add_toggle(c, g_mainMenu, "保护已击晕目标（防补枪）",
                                      "昏迷倒地的 NPC 不再会被后续流弹、火烧、车撞或旁路补刀致死。",
                                      g_cfg.protectKnockedOut.load(std::memory_order_relaxed) ? 1 : 0,
                                      onKeroToggleProtectKo, nullptr);
    g_itemPreventBleedout = api->add_toggle(c, g_mainMenu, "阻止倒地流血致死",
                                            "倒地挣扎的 NPC 失血耗尽时转为击晕昏迷，不会死亡。",
                                            g_cfg.preventBleedout.load(std::memory_order_relaxed) ? 1 : 0,
                                            onKeroTogglePreventBleedout, nullptr);

    if (KEROSENE_API_HAS(api, add_header)) {
        api->add_header(c, g_mainMenu, "统计与诊断");
    }
    api->add_info(c, g_mainMenu, "本次拦截计数", "依次为：击晕 / 爆头 / 死亡状态总闸 / 邪恶值 / 防补枪。",
                  onKeroStatsInfo, nullptr);
    api->add_action(c, g_mainMenu, "重置统计计数", "清零本次会话的非致命与防邪恶值统计。", onKeroResetStats, nullptr);

    api->register_tick(c, onKeroTick, nullptr);
    logMsg(KEROSENE_LOG_INFO, "v%s init ok: enabled=%d blockEvil=%d scope=%d armed=%d/%d ini=%s", kVersion,
           g_cfg.enabled.load() ? 1 : 0, g_cfg.blockEvilScore.load() ? 1 : 0, g_cfg.scope.load(), countArmedHooks(),
           kTotalHooks, wideToUtf8(g_iniPath).c_str());
    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    g_shuttingDown.store(true, std::memory_order_release);
    g_cfg.enabled.store(false, std::memory_order_release);
    disarmAllHooks(true);
    g_api = nullptr;
}

}  // extern "C"

BOOL APIENTRY DllMain(HMODULE hMod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_selfModule = hMod;
        DisableThreadLibraryCalls(hMod);
    } else if (reason == DLL_PROCESS_DETACH) {
        g_shuttingDown.store(true, std::memory_order_release);
        disarmAllHooks(true);
        g_api = nullptr;
    }
    return TRUE;
}
