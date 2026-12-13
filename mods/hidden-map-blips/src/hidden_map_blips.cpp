// HiddenMapBlips.asi v4.3.2-no-cards | 启用地图线索，无菜单，无新增疑似位置。
// 目录 358 行，默认最多 354 处：保留车辆目录，折叠 3 个同源壁画，避开 1 个原生任务标记。
// 场景线索不代表正在触发。车辆图鉴记录不等于可登记；实验筛选仅在离线测试中编译。
#define NOMINMAX
#include "kerosene_addon.h"
#include "natives.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <objidl.h>
#include <gdiplus.h>

namespace fs = std::filesystem;

namespace {

constexpr int kCatCount = 5;
constexpr int kCreatePerTick = 12;   // 仅控制单帧创建上限，不裁剪全图覆盖。
constexpr int kValidatePerTick = 48;
constexpr int kSliceMs = 3;
using MarkerClock = std::chrono::steady_clock;

constexpr double kSyncEverySec = 0.85;
constexpr double kNearPollEverySec = 0.80;
constexpr float kNearOwnershipRadius = 55.f;  // 仅决定收藏查询优先级，绝不作为已拿证据。
constexpr float kSaveReloadJumpDist = 450.f;
constexpr float kBlipScale = 1.0f;

// Verified GTA VI Xbox Series 1.0.2.1 PE timestamp & direct memory RVAs (relative to getGameBase())
constexpr uint32_t kGameVer1021 = 1794606036u;
constexpr uintptr_t kRvaBlipMgrPtr = 0x0999ABD0ull;          // 0x140C1A840: mov rax, [0x14999ABD0]
constexpr uintptr_t kOffBlipMgrHovered = 0x650ull;           // 0x1423248D6: uiMapCursorBehavior::SetHoveredBlip
constexpr uintptr_t kRvaGetBlipByHandle = 0x015446D0ull;     // void* (__fastcall*)(int32_t handle)
constexpr uintptr_t kRvaBuildBlipTextStr = 0x0375E010ull;    // void* (__fastcall*)(void* out16, const char* utf8, uint8_t keepLit)
constexpr uintptr_t kRvaBlipSetText = 0x00C1B770ull;         // void  (__fastcall*)(void* cblip, const void* blipText16)
constexpr uintptr_t kRvaBlipDestroyText = 0x00C1B950ull;     // void  (__fastcall*)(void* blipText16)

// Verified GTA VI 1.0.2.1 native IDs
constexpr uint64_t kAddForCoords = 0x09692FFDAAB262ACull;
constexpr uint64_t kSetSprite = 0xF812ADA38B08B2CDull;
constexpr uint64_t kRemoveBlip = 0xB8555AB50D3C3625ull;
constexpr uint64_t kBlipExists = 0xBF7F4C4E327D05E8ull;
constexpr uint64_t kBlipSetTextByHash = 0xDDBB343E2839E45Eull;      // MAP::_BLIP_SET_TEXT_BY_HASH(i32 blip, u32 gxtHash)
constexpr uint64_t kSavegameLoadPending = 0x91C7DC428878E14Full;    // SCRIPT::_SAVEGAME_IS_LOAD_PENDING() -> BOOL
constexpr uint64_t kLoadingScreen = 0x6F9A64F38E2B40A7ull;          // DLC::GET_IS_LOADING_SCREEN_ACTIVE() -> BOOL
constexpr uint64_t kCollectableNumFound = 0xB2C37E9607C2C225ull;    // COLLECTABLE::_COLLECTABLE_GET_NUM_FOUND(u32 hash) -> int
constexpr uint64_t kPedInventory = 0x5C09919CEC2DCB5Dull;           // INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(Ped) -> int
constexpr uint64_t kInventoryCountByItem = 0x0368842118780FA2ull;   // INVENTORY::_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(int, u32, BOOL includeDisabled) -> int
// Official CDiscoverableManager::IsDiscovered(playerIdx=0, discType, hash) -> BOOL (1.0.2.1 @ 0x44FF7A0 -> 0x1C47620).
// discType=5: PROG_WEAPONS_UNIQUE (written ONLY on permanent OwnedSlot 0x7A78C04D); discType=3: PROG_VEHICLES_UNIQUE_* (vehiclepreset_*).
constexpr uint64_t kIsDiscovered = 0x84F88E65F88D0782ull;
constexpr int kDiscTypeUniqueVehicle = 3;
constexpr int kDiscTypeUniqueWeapon = 5;
constexpr int kJasonInvId = static_cast<int>(0xC0000003u);
constexpr int kLuciaInvId = static_cast<int>(0xC0000002u);

// Verified vanilla pure-map store style from blip_data.zmt: blip_style_store (0xFF09764C)
// + pure single-component NO-EDGE modifier (0xD93C4636) + slot=0 direct-tint color modifiers.
// Always visible & hoverable on Pause Map, cleanly visible inside Minimap (<150m), zero 3D world markers, zero minimap edge piling.
constexpr uint32_t kCleanBaseStyleHash = 0xFF09764Cu;     // blip_style_store
constexpr uint32_t kModNoMinimapEdgeHash = 0xD93C4636u;   // Single-comp 0x8AF38AC9 = all 0.0 -> never clamps to minimap border
constexpr uint32_t kModWideZoomHash = 0x7B0A0257u;        // Single-comp 0x222638AC = 0xC695EBB8 (minZoom 0.10 vs default 0.40 -> visible at wide map zoom!)
constexpr uint32_t kModGreyColorHash = 0x4BDC0561u;       // Single-comp 0xDEE924E6 slot=0 -> #888888FF (blocked grey)
[[maybe_unused]] constexpr uint32_t kModWhiteColorHash = 0x5C3CD939u;

constexpr uint32_t POI_APPROX = 1u << 10;
constexpr uint32_t POI_MATCHED = 1u << 12;

// Official GTA VI main_colortable.zmt UI palette (0xRRGGBBAA)
constexpr uint32_t kColBgDark = 0x20202CEBu;       // COLOR_BACKGROUND_DARK
constexpr uint32_t kColBgHeader = 0x292938F5u;     // Elevated header
constexpr uint32_t kColBgLocked = 0x432B4FF2u;     // COLOR_PROGRESS_TILE_LOCKED
constexpr uint32_t kColBgCondBox = 0x33223EE0u;    // Subtle locked-purple condition block
constexpr uint32_t kColFooter = 0x151520F5u;       // Footer bar
constexpr uint32_t kColBorder = 0xFFFFFF24u;       // Hairline border
constexpr uint32_t kColTextXHigh = 0xF9F9F9FFu;    // COLOR_TEXT_LIGHT_EMPHASIS_XHIGH
constexpr uint32_t kColTextHigh = 0xE6E6E6FFu;     // COLOR_TEXT_LIGHT_EMPHASIS_HIGH
constexpr uint32_t kColTextMuted = 0xA8B0C4FFu;    // Secondary subtitle text
constexpr uint32_t kColGold = 0xFFD464FFu;         // COLOR_SHOP_ICON_NEW
constexpr uint32_t kColMint = 0x26F7DBFFu;         // COLOR_COMPANION
constexpr uint32_t kColSky = 0x5ECDFFFFu;          // COLOR_FRIENDLY
constexpr uint32_t kColGrey = 0xABABABFFu;         // Disabled/greyed accent

struct CatMeta {
    const char* key;
    const char* zhName;
    const char* tag;
    uint32_t colorModHash;
    const char* blipIcon;
    uint32_t accentColor;
    bool defaultOn;
    bool injectLocation;
};

constexpr CatMeta kCats[kCatCount] = {
    {"unique_weapon", "永久唯一武器", "永久武器", 0x291894ADu, "blip_weapon_pistol", 0xD8303AFF, true, true},
    {"rare_vehicle", "隐藏稀有车位", "稀有车位", 0x7570A9FBu, "blip_ambient_car_sports", 0x7ADD95FF, true, true},
    {"hidden_mission", "1010 隐藏壁画", "1010 壁画", 0xCE87D36Du, "blip_secret", 0xFF74A6FF, true, true},
    {"story_scene", "隐藏奇遇与解谜", "奇遇解谜", 0x2262B668u, "blip_secret", 0x5ECDFFFF, true, true},
    {"gang_treasure", "沉船宝箱", "沉船宝箱", 0x8C5DDDC9u, "blip_ambient_treasure_chest", 0xFFD464FF, true, true},
};

enum class GuideKind { None, Case, Reward, WeaponHouse, WorldUnique, Slot, Puzzle, Scene, PathEnd, Event };

struct CatalogEntry {
    int group;
    uint32_t key;
    const char *name, *english, *tokens;
};

constexpr CatalogEntry kCatalog[] = {
#include "catalog_index.inc"
};
constexpr size_t kCatalogCount = sizeof(kCatalog) / sizeof(*kCatalog);
static_assert(kCatalogCount == 358, "native catalog coverage");

constexpr int kSectionsN = kCatCount;
bool nativeLabelMatches(int id, int cat, uint32_t key) {
    if (id < 0 || size_t(id) >= kCatalogCount || !key || cat < 0 || cat >= kCatCount) return false;
    constexpr int groups[kCatCount] = {0, 1, 3, 2, 4};
    const auto& row = kCatalog[id];
    return row.group == groups[cat] && row.key == key && row.name[0] && row.tokens[0];
}

struct Poi {
    int id = 0;
    int cat = 0;
    float x = 0.f, y = 0.f, z = 30.f;
    uint32_t itemHash = 0;
    GuideKind guide = GuideKind::None;
    uint32_t sourceKey = 0;
    bool discoveredLive = false;  // CDiscoverableManager::IsDiscovered (discType=5 weapon / discType=3 vehicle)
    bool sameKitInBag = false;    // Live INVENTORY count > 0 with includeDisabled=FALSE (weapon fallback)
    float radius = 0.f, endX = 0.f, endY = 0.f;
    bool isGuide() const { return guide != GuideKind::None; }
    uint32_t gxtHash = 0;
    uint32_t condFlags = 0;
    std::string zhName;
    std::string enName;
    std::string traitZh;
    std::string condZh;
    std::string desc;
    int collectFoundCount = -1;
    bool confirmedReady = false;
    std::string blocker;
    bool ownedLive() const {
        if (!isGuide()) return collectFoundCount > 0;
        if (cat == 0 || cat == 1) return discoveredLive || sameKitInBag;
        return false;
    }
    bool isOwned() const { return ownedLive(); }
};

#include "vehicle_policy.hpp"

enum class PointState { Hidden, Ready, Blocked, Uncollected, Unknown };

struct ActiveBlip {
    int poiIndex = -1;
    int handle = 0;
    PointState state = PointState::Hidden;
};

const KeroseneApiV1* g_api = nullptr;

bool g_enabled = true;
std::vector<Poi> g_pois;
int g_catCounts[kCatCount] = {};
std::vector<std::vector<int>> g_neighbors;
std::vector<int> g_queue;
std::vector<PointState> g_desired;
std::unordered_set<int> g_handles;
size_t g_nextDraw = 0, g_nextAudit = 0, g_requested = 0, g_stableChecks = 0;
double g_nextAuditAt = 0.0, g_retryAfter = 0.0, g_writeAfter = 0.0, g_warnAfter = 0.0;
MarkerClock::time_point g_planBegan{};
double g_costTotal = 0.0, g_costPeak = 0.0, g_costReportAfter = 0.0;
int g_costTicks = 0;
bool g_perfPending = false;
unsigned g_rejected = 0, g_lost = 0, g_tintFailures = 0;
bool g_pendingWrite = false, g_confirmed = false, g_probeRetry = false;
std::vector<ActiveBlip> g_active;

struct ProgressGroup {
    uint32_t key;
    std::vector<int> indices;
};
std::vector<ProgressGroup> g_groups;
size_t g_scanCursor = 0;
bool g_progressReady = false;
bool g_hasOwnershipSnapshot = false;
bool g_loggedOwnershipInit = false;

int g_collectiblesFoundLocs = 0;
int g_weaponsHiddenLocs = 0;
int g_vehiclesHiddenLocs = 0;

double g_now = 0.0;
double g_nextSync = 0.0;
double g_nextNearPoll = 0.0;
bool g_needFullScan = true;
bool g_wasSaveLoading = false;
bool g_hasLastPos = false;
Vector3 g_lastPlayerPos = {};
bool g_forceRefresh = false;

bool g_blipsOk = false;
bool g_blipTextOk = false;
bool g_saveLoadOk = false;
bool g_loadingScreenOk = false;
bool g_collectableOk = false;
bool g_bagSupported = false;
bool g_discoverOk = false;
uint32_t g_progressionGen = 0;
bool g_mem1021Ok = false;
uintptr_t g_gameBase = 0;

std::wstring g_dataDir;

// ---------------------------------------------------------------------------
// SEH-guarded POD memory readers (strictly 1.0.2.1 gated, no C++ unwind objects)
// ---------------------------------------------------------------------------
static __declspec(noinline) bool safeReadPtr(uintptr_t addr, uintptr_t* out) {
    if (addr < 0x10000ull || addr > 0x00007FFFFFFFFFFFull) return false;
    __try {
        *out = *reinterpret_cast<const volatile uintptr_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static __declspec(noinline) bool safeReadI32(uintptr_t addr, int32_t* out) {
    if (addr < 0x10000ull || addr > 0x00007FFFFFFFFFFFull) return false;
    __try {
        *out = *reinterpret_cast<const volatile int32_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool isCanonicalPtr(uintptr_t p) { return p >= 0x10000ull && p < 0x00007FFFFFFFFFFFull; }

int32_t readHoveredBlipHandle() {
    if (!g_mem1021Ok) return 0;
    uintptr_t mgr = 0;
    if (!safeReadPtr(g_gameBase + kRvaBlipMgrPtr, &mgr) || !isCanonicalPtr(mgr)) return 0;
    int32_t h = 0;
    return safeReadI32(mgr + kOffBlipMgrHovered, &h) ? h : 0;
}

static __declspec(noinline) bool setBlipLiteralName1021(uintptr_t gameBase, int32_t blipHandle, const char* utf8Text) {
    if (!blipHandle || !utf8Text || !*utf8Text) return false;
    using GetBlipFn = void*(__fastcall*)(int32_t);
    using BuildTextFn = void*(__fastcall*)(void*, const char*, uint8_t);
    using SetTextFn = void(__fastcall*)(void*, const void*);
    using DestroyTextFn = void(__fastcall*)(void*);
    auto getBlip = reinterpret_cast<GetBlipFn>(gameBase + kRvaGetBlipByHandle);
    auto buildText = reinterpret_cast<BuildTextFn>(gameBase + kRvaBuildBlipTextStr);
    auto setText = reinterpret_cast<SetTextFn>(gameBase + kRvaBlipSetText);
    auto destroyText = reinterpret_cast<DestroyTextFn>(gameBase + kRvaBlipDestroyText);
    __try {
        void* cblip = getBlip(blipHandle);
        if (!cblip) return false;
        alignas(16) uint8_t tmp[32] = {};
        buildText(tmp, utf8Text, 1);
        setText(cblip, tmp);
        destroyText(tmp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static __declspec(noinline) bool probeCBlip1021(uintptr_t gameBase, int32_t blipHandle, uint8_t* outA9,
                                                uint32_t* outC8, int32_t* out8C) {
    if (!blipHandle) return false;
    using GetBlipFn = void*(__fastcall*)(int32_t);
    auto getBlip = reinterpret_cast<GetBlipFn>(gameBase + kRvaGetBlipByHandle);
    __try {
        const auto* base = reinterpret_cast<const uint8_t*>(getBlip(blipHandle));
        if (!base) return false;
        *outA9 = base[0xA9];
        *outC8 = *reinterpret_cast<const uint32_t*>(base + 0xC8);
        *out8C = *reinterpret_cast<const int32_t*>(base + 0x8C);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ---------------------------------------------------------------------------
// Pause-Map Pure-Hover Win32 Layered Card state (30Hz GDI+ thread)
// ---------------------------------------------------------------------------
struct HoverCardSnap {
    bool enabled = true;
    uint32_t progressionGen = 0;
    Vector3 playerPos = {};
};

struct PauseOverlayState {
    std::mutex mu;
    HoverCardSnap snap;
    std::unordered_map<int32_t, Poi> visiblePois;
    HANDLE stopEv = nullptr;
    HANDLE thread = nullptr;
    std::wstring iconDir;
};

PauseOverlayState g_pauseOverlay;
void publishHoverSnapshot(Vector3 playerPos);

// Helpers
uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; s && *s; ++s) {
        uint8_t c = static_cast<uint8_t>(*s);
        if (c >= 'A' && c <= 'Z') c += 32;
        h += c;
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    std::wstring w(n > 0 ? n : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n);
    return w;
}

std::string fmtStr(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return buf;
}

void logMsg(int level, const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (g_api && g_api->log) g_api->log(g_api->context, level, buf);
    else logLine((std::string("[HiddenMapBlips] ") + buf).c_str());
}

Vector3 mkVec(float x, float y, float z) { return Vector3{x, y, z, 0.f}; }

float dist2D(Vector3 a, float bx, float by) {
    float dx = a.x - bx, dy = a.y - by;
    return std::sqrt(dx * dx + dy * dy);
}

// State & ownership
PointState pointState(const Poi& p) {
    // The old path endpoint overlaps t7.74, BLIP_MISSION_UNKNOWN (0x84BA40CC).
    // Do not infer completion or turn the t0.113 photo location into a new pin.
    if (p.cat == 3 && p.guide == GuideKind::PathEnd && p.sourceKey == 0xFA4E6F8Eu)
        return PointState::Hidden;
    if (!VehiclePolicy::allows(p)) return PointState::Hidden;
    if (p.isOwned()) return PointState::Hidden;
    if (p.condFlags & (POI_APPROX | POI_MATCHED)) return PointState::Hidden;
    if (p.isGuide()) {
        if (p.itemHash || !p.sourceKey) return PointState::Hidden;
        return p.blocker.empty() ? PointState::Unknown : PointState::Blocked;
    }
    if (!p.itemHash) return PointState::Hidden;
    if (!p.blocker.empty()) return PointState::Blocked;
    if (p.collectFoundCount == 0) return p.confirmedReady ? PointState::Ready : PointState::Uncollected;
    return PointState::Unknown;
}

bool shouldListPoi(const Poi& p) {
    if (!g_enabled || !g_progressReady || p.cat < 0 || p.cat >= kCatCount) return false;
    return pointState(p) != PointState::Hidden;
}

bool shouldGreyPoi(const Poi& p) {
    return pointState(p) == PointState::Blocked;
}

const char* poiStatus(const Poi& p) {
    if (p.isOwned()) return "已获得";
    switch (pointState(p)) {
    case PointState::Ready: return "可触发";
    case PointState::Blocked: return "条件未满足";
    case PointState::Uncollected: return "未拿";
    case PointState::Unknown:
        switch (p.guide) {
        case GuideKind::WeaponHouse: return (p.sourceKey == 0x9BA43839u) ? "动态武器屋" : "隐藏搬家屋";
        case GuideKind::WorldUnique: return "唯一武器";
        case GuideKind::Slot: return VehiclePolicy::mode == 2 ? "登记试验" : "稀有车位";
        case GuideKind::Case: return "隐藏容器";
        case GuideKind::Reward: return "事件奖励";
        case GuideKind::Puzzle: return "解谜线索";
        case GuideKind::Event: return "奇遇线索";
        case GuideKind::PathEnd: return "调查线索";
        case GuideKind::Scene: return "场景线索";
        default: return "待核实";
        }
    default: return "不显示";
    }
}

const char* stateReason(const Poi& p) {
    switch (pointState(p)) {
    case PointState::Blocked: return p.blocker.c_str();
    case PointState::Ready: return "游戏已确认当前可交互";
    case PointState::Uncollected: return "未拿 · 拾取记入收藏后自动隐藏";
    case PointState::Unknown:
        if (p.isGuide()) return p.condZh.c_str();
        return "待核实 · 暂时读不到收藏记录";
    default: return poiStatus(p);
    }
}

void recomputeSummaryCounters() {
    g_collectiblesFoundLocs = 0;
    g_weaponsHiddenLocs = 0;
    g_vehiclesHiddenLocs = 0;
    for (const auto& p : g_pois) {
        if (!p.isOwned()) continue;
        if (!p.isGuide()) ++g_collectiblesFoundLocs;
        else if (p.cat == 0) ++g_weaponsHiddenLocs;
        else if (p.cat == 1) ++g_vehiclesHiddenLocs;
    }
}

void scheduleProgressRefresh() {
    ++g_progressionGen;
    recomputeSummaryCounters();
    g_nextSync = 0.0;
}

void clearProgressSession() {
    for (auto& p : g_pois) {
        p.discoveredLive = false;
        p.sameKitInBag = false;
        p.confirmedReady = false;
        p.collectFoundCount = -1;
        p.blocker.clear();
    }
    g_progressReady = false;
    g_hasOwnershipSnapshot = false;
    g_loggedOwnershipInit = false;
    g_scanCursor = 0;
    g_hasLastPos = false;
    g_needFullScan = true;
    g_forceRefresh = true;
    scheduleProgressRefresh();
}

// 近处每轮优先查，远处分批查；同一个收藏编号只读一次，关联点位同步更新。
template <class ReadCount>
void refreshProgress(Vector3 pos, bool full, ReadCount readCount) {
    if (g_groups.empty()) return;
    const size_t count = g_groups.size();
    const size_t batch = full ? count : std::min<size_t>(32, count);
    bool changed = full;
    bool lostPriorProgress = false;
    for (size_t i = 0; i < count; ++i) {
        const auto& group = g_groups[(g_scanCursor + i) % count];
        bool query = i < batch;
        if (!query) {
            for (int idx : group.indices) {
                const auto& p = g_pois[idx];
                if (dist2D(pos, p.x, p.y) <= kNearOwnershipRadius) {
                    query = true;
                    break;
                }
            }
        }
        if (!query) continue;
        const int result = readCount(group.key);
        const int found = result < 0 ? -1 : result;
        const Poi& first = g_pois[group.indices.front()];
        if (g_progressReady && found > 0 && first.collectFoundCount == 0) {
            logMsg(KEROSENE_LOG_INFO, "HMB collected: point=%s count=0->%d locations=%zu",
                   first.zhName.c_str(), found, group.indices.size());
        }
        for (int idx : group.indices) {
            auto& p = g_pois[idx];
            if (p.collectFoundCount == found) continue;
            if (!p.isGuide() && p.collectFoundCount > 0 && found == 0) lostPriorProgress = true;
            p.collectFoundCount = found;
            p.confirmedReady = false;
            p.blocker.clear();
            changed = true;
        }
    }
    g_scanCursor = (g_scanCursor + batch) % count;
    if (lostPriorProgress) {
        logMsg(KEROSENE_LOG_INFO, "HMB progress reset: collectible count decreased; refreshing session");
        clearProgressSession();
        return;
    }
    g_progressReady = true;
    if (changed) scheduleProgressRefresh();
}

bool isWeaponGuide(const Poi& p) {
    if (p.cat != 0 || !p.isGuide() || p.itemHash || !p.sourceKey || p.condFlags) return false;
    return p.guide == GuideKind::Case || p.guide == GuideKind::Reward ||
           p.guide == GuideKind::WeaponHouse || p.guide == GuideKind::WorldUnique;
}

bool isVehicleGuide(const Poi& p) {
    return p.cat == 1 && p.guide == GuideKind::Slot && !p.itemHash && p.sourceKey && !p.condFlags;
}

void syncDiscoveryAndBag(Ped me) {
    const bool cleanMode = g_api && ((g_api->get_state(g_api->context) & KEROSENE_STATE_CLEAN_MODE) != 0);
    if (!g_progressReady || !g_enabled || cleanMode || !me.valid()) return;

    // Collect deduplicated valid inventory handles: active ped + Jason (0xC0000003) + Lucia (0xC0000002).
    int invIds[3] = {};
    int invCount = 0;
    int activeInv = 0;
    auto pushInv = [&](int id) {
        if (id == 0 || id == -1) return;
        for (int i = 0; i < invCount; ++i) {
            if (invIds[i] == id) return;
        }
        if (invCount < 3) invIds[invCount++] = id;
    };
    if (g_bagSupported) {
        activeInv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(me);
        pushInv(activeInv);
        pushInv(kJasonInvId);
        pushInv(kLuciaInvId);
    }

    struct WepState { bool disc = false; bool bag = false; };
    std::unordered_map<uint32_t, WepState> wepCache;
    std::unordered_map<uint32_t, bool> carCache;
    std::unordered_set<uint32_t> newlyLogged;

    bool changed = false;
    bool lostPriorDiscovery = false;
    int wepHiddenPins = 0, wepTotalPins = 0, wepBagPins = 0;
    int carHiddenPins = 0, carTotalPins = 0;

    for (auto& p : g_pois) {
        if (isWeaponGuide(p)) {
            ++wepTotalPins;
            auto it = wepCache.find(p.sourceKey);
            if (it == wepCache.end()) {
                WepState st{};
                if (g_discoverOk) {
                    st.disc = vh::invoke<BOOL>(kIsDiscovered, 0, kDiscTypeUniqueWeapon, p.sourceKey) != FALSE;
                }
                if (g_bagSupported) {
                    for (int i = 0; i < invCount; ++i) {
                        // includeDisabled MUST be FALSE (TRUE only counts disabled/expired items at 0x3EA7814).
                        if (INVENTORY::_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(invIds[i], p.sourceKey, FALSE) > 0) {
                            st.bag = true;
                            break;
                        }
                    }
                }
                it = wepCache.emplace(p.sourceKey, st).first;
            }
            const bool disc = it->second.disc;
            const bool bag = it->second.bag;
            if (bag) ++wepBagPins;
            if (disc || bag) ++wepHiddenPins;
            if (p.discoveredLive && !disc) lostPriorDiscovery = true;
            if (g_hasOwnershipSnapshot && !p.isOwned() && (disc || bag) && newlyLogged.insert(p.sourceKey).second) {
                logMsg(KEROSENE_LOG_INFO, "HMB discovered: cat=0(weapon) key=0x%08X name=%s disc5=%d bag=%d",
                       p.sourceKey, p.zhName.c_str(), disc ? 1 : 0, bag ? 1 : 0);
            }
            if (p.discoveredLive != disc || p.sameKitInBag != bag) {
                p.discoveredLive = disc;
                p.sameKitInBag = bag;
                changed = true;
            }
        } else if (isVehicleGuide(p) && VehiclePolicy::allows(p)) {
            ++carTotalPins;
            auto it = carCache.find(p.sourceKey);
            if (it == carCache.end()) {
                const bool disc = g_discoverOk &&
                    (vh::invoke<BOOL>(kIsDiscovered, 0, kDiscTypeUniqueVehicle, p.sourceKey) != FALSE);
                it = carCache.emplace(p.sourceKey, disc).first;
            }
            const bool disc = it->second;
            if (disc) ++carHiddenPins;
            if (p.discoveredLive && !disc) lostPriorDiscovery = true;
            if (g_hasOwnershipSnapshot && !p.discoveredLive && disc && newlyLogged.insert(p.sourceKey).second) {
                logMsg(KEROSENE_LOG_INFO, "HMB discovered: cat=1(vehicle) key=0x%08X name=%s disc3=1",
                       p.sourceKey, p.zhName.c_str());
            }
            if (p.discoveredLive != disc) {
                p.discoveredLive = disc;
                changed = true;
            }
        }
    }

    if (lostPriorDiscovery) {
        logMsg(KEROSENE_LOG_INFO, "HMB progress reset: discovered flipped true->false; refreshing session");
        clearProgressSession();
        return;
    }

    g_hasOwnershipSnapshot = true;
    if (changed || !g_loggedOwnershipInit) {
        g_loggedOwnershipInit = true;
        int wepDiscKeys = 0, carDiscKeys = 0;
        for (const auto& kv : wepCache) {
            if (kv.second.disc) ++wepDiscKeys;
        }
        for (const auto& kv : carCache) {
            if (kv.second) ++carDiscKeys;
        }
        logMsg(KEROSENE_LOG_INFO,
               "HMB ownershipSync: inv=0x%08X discOk=%d bagOk=%d wepDisc=%d/%zu wepBagPins=%d wepHidden=%d/%d carDisc=%d/%zu carHidden=%d/%d",
               uint32_t(activeInv), g_discoverOk ? 1 : 0, g_bagSupported ? 1 : 0,
               wepDiscKeys, wepCache.size(), wepBagPins, wepHiddenPins, wepTotalPins,
               carDiscKeys, carCache.size(), carHiddenPins, carTotalPins);
        if (changed) scheduleProgressRefresh();
    }
}

void scanProgress(Vector3 pos, bool full) {
    const auto previousGen = g_progressionGen;
    refreshProgress(pos, full, [](uint32_t key) {
        if (!g_collectableOk || !key) return -1;
        return COLLECTABLE::_COLLECTABLE_GET_NUM_FOUND(key);
    });
    if (!g_progressReady || (!full && previousGen == g_progressionGen)) return;
    int found = 0, zero = 0, unknown = 0;
    for (const auto& group : g_groups) {
        const int n = g_pois[group.indices.front()].collectFoundCount;
        if (n > 0) ++found;
        else if (n == 0) ++zero;
        else ++unknown;
    }
    logMsg(KEROSENE_LOG_INFO,
           "HMB progress: full=%d colOk=%d keys=%zu found=%d zero=%d unknown=%d hiddenCollectibles=%d",
           full ? 1 : 0, g_collectableOk ? 1 : 0, g_groups.size(), found, zero, unknown, g_collectiblesFoundLocs);
}

// Blip lifecycle
void removeBlipHandle(int& h) {
    if (!h) return;
    alignas(16) uint64_t cell[2] = {uint64_t(uint32_t(h)), 0};
    HUD::REMOVE_BLIP(Any(reinterpret_cast<uintptr_t>(cell)));
    h = 0;
}

void saveActiveHandlesFile() {
    if (g_dataDir.empty()) return;
    std::ofstream out(fs::path(g_dataDir) / L"active_blips.txt", std::ios::binary | std::ios::trunc);
    if (!out) return;
    out << static_cast<unsigned long>(GetCurrentProcessId()) << "\n";
    for (const auto& b : g_active) {
        if (b.handle) out << b.handle << "\n";
    }
}

void cleanupLeftoverBlips() {
    if (g_dataDir.empty()) return;
    fs::path p = fs::path(g_dataDir) / L"active_blips.txt";
    std::ifstream in(p, std::ios::binary);
    if (!in) return;
    std::string line;
    if (!std::getline(in, line)) return;
    unsigned long savedPid = strtoul(line.c_str(), nullptr, 10);
    if (savedPid != static_cast<unsigned long>(GetCurrentProcessId())) return;
    int removed = 0;
    while (std::getline(in, line)) {
        int h = atoi(line.c_str());
        if (h && HUD::DOES_BLIP_EXIST(h) != FALSE) {
            removeBlipHandle(h);
            ++removed;
        }
    }
    if (removed > 0) logMsg(KEROSENE_LOG_INFO, "cleaned up %d leftover blips from previous reload", removed);
    saveActiveHandlesFile();
}

void clearAllBlips() {
    {
        std::lock_guard<std::mutex> lk(g_pauseOverlay.mu);
        g_pauseOverlay.visiblePois.clear();
    }
    for (auto& b : g_active) {
        if (HUD::DOES_BLIP_EXIST(b.handle)) removeBlipHandle(b.handle);
    }
    g_active.clear();
    g_handles.clear();
    g_queue.clear();
    g_desired.clear();
    g_nextDraw = g_nextAudit = g_requested = g_stableChecks = 0;
    g_rejected = g_lost = g_tintFailures = 0;
    g_retryAfter = g_warnAfter = g_writeAfter = 0.0;
    g_pendingWrite = g_confirmed = g_probeRetry = false;
    saveActiveHandlesFile();
}

int createPoiBlip(const Poi& p, bool greyed, Vector3 playerPos) {
    (void)playerPos;
    const CatMeta& cm = kCats[p.cat];
    const float bz = p.z;
    int h = MAP::BLIP_ADD_FOR_COORDS(kCleanBaseStyleHash, mkVec(p.x, p.y, bz));
    if (h <= 0 || g_handles.count(h) || !HUD::DOES_BLIP_EXIST(h)) return 0;
    HUD::SET_BLIP_SPRITE(h, joaat(cm.blipIcon), FALSE);

    BOOL edgeOk = MAP::BLIP_ADD_MODIFIER(h, kModNoMinimapEdgeHash);
    BOOL zoomOk = MAP::BLIP_ADD_MODIFIER(h, kModWideZoomHash);
    const auto state = pointState(p);
    const uint32_t tint = greyed ? kModGreyColorHash : cm.colorModHash;
    BOOL colOk = MAP::BLIP_ADD_MODIFIER(h, tint);
    if (!colOk) ++g_tintFailures;

    if (g_blipTextOk && p.gxtHash != 0) {
        vh::invoke<void>(kBlipSetTextByHash, h, p.gxtHash);
    }
    bool litOk = false;
    if (g_mem1021Ok && !p.zhName.empty()) {
        std::string nativeLabel = std::string("[") + poiStatus(p) + "] " + p.zhName;
        litOk = setBlipLiteralName1021(g_gameBase, h, nativeLabel.c_str());
    }

    HUD::SET_BLIP_SCALE(h, greyed ? kBlipScale * 0.92f : kBlipScale);
    if (state == PointState::Blocked) {
        MAP::BLIP_ADD_MODIFIER(h, joaat("blip_modifier_locked"));
    }

    static bool s_loggedCat[kCatCount] = {};
    if (p.cat >= 0 && p.cat < kCatCount && !s_loggedCat[p.cat]) {
        s_loggedCat[p.cat] = true;
        uint8_t fA9 = 0;
        uint32_t fC8 = 0;
        int32_t f8C = 0;
        bool probed = g_mem1021Ok && probeCBlip1021(g_gameBase, h, &fA9, &fC8, &f8C);
        logMsg(KEROSENE_LOG_INFO,
               "cat%d first blip: h=%d style=0x%08X sprite=0x%08X tint=0x%08X edgeOk=%d zoomOk=%d colOk=%d litOk=%d probe=%d(a9=0x%02X c8=0x%08X 8c=%d) z=%.1f name=%s",
               p.cat, h, kCleanBaseStyleHash, joaat(cm.blipIcon), tint, edgeOk ? 1 : 0, zoomOk ? 1 : 0, colOk ? 1 : 0, litOk ? 1 : 0,
               probed ? 1 : 0, unsigned(fA9), fC8, f8C, bz, p.zhName.c_str());
    }
    return h;
}

// Built-in verified point tables (358 pure-native points)
void populateGuideMeta(Poi& p) {
    switch (p.guide) {
    case GuideKind::Slot:
        p.traitZh = VehiclePolicy::mode == 2 ? "登记试验 · 原版提前提示待验证" : "出众载具 · 本体车位";
        p.condZh = VehiclePolicy::mode == 2 ? "摩西服务解锁后查登记；图鉴发现即隐藏" : "刷新可能受进度影响，写入图鉴后隐藏";
        p.desc = "本体车位与改装预设已匹配。图鉴发现不代表登记成功，原版标记不受影响。";
        if constexpr (VehiclePolicy::mode == 2) {
            p.desc += " 同车实测前不能保证原版靠近时无标或本次可登记。";
        }
        return;
    case GuideKind::WeaponHouse:
        if (p.sourceKey == 0xA634A68Bu) {
            p.traitZh = "隐藏搬家屋 · 兰托礁岛室内精确点";
            p.condZh = "未获图鉴 · 上二楼卧室后卫生间门后拾取";
            p.desc = "兰托礁岛搬家屋二楼室内精确位置，对应永久武器「已拆封爆射管 12」；拾取写入永久武器库后自动隐藏。";
        } else {
            p.traitZh = "动态奇遇武器屋 · 全图 4 处共享一把";
            p.condZh = "未获图鉴 · 屋主在家且未通缉时二楼枪箱刷出";
            p.desc = "动态事件（ie_gunnt）：全图 4 座武器屋共享同一把 SMS-01。需走室外楼梯上二楼破门，屋主在家且未通缉时在门口或厨房桌枪箱刷出；拿到后 4 处同步隐藏。";
        }
        return;
    case GuideKind::Case:
        if (p.sourceKey == 0x9D09B5D0u) {
            p.traitZh = "解谜隐藏容器 · 原版地图不标";
            p.condZh = "未获图鉴 · 完成现场解谜搜查容器后永久持有";
            p.desc = "来自本体解谜容器链（原版地图不标），包含永久唯一武器「黑色雄鹰进口卡林加 .50」；获取写入永久武器库后自动隐藏。";
        } else if (p.z >= 39.f) {
            p.traitZh = fmtStr("高处隐藏容器 · 高约 %.0f 米", p.z);
            p.condZh = "未获图鉴 · 需登高搜查隐藏容器，获取后自动隐藏";
            p.desc = "位于高处的隐藏武器容器（原版地图不标），获取写入永久武器库后自动隐藏。";
        } else {
            p.traitZh = "水岸隐藏容器 · 原版地图不标";
            p.condZh = "未获图鉴 · 搜查隐藏容器获取后自动隐藏";
            p.desc = "标记的是含该永久唯一武器的隐藏场景容器（原版地图不标），获取写入永久武器库后自动隐藏。";
        }
        return;
    case GuideKind::Reward:
        p.traitZh = "动态奇遇奖励 · 30 米事件圆心";
        p.condZh = "未获图鉴 · 触发 30 米内奇遇事件获取，拿到后自动隐藏";
        p.desc = "本体事件表包含这款永久唯一武器，标点为 30 米事件区域圆心（原版地图不标）；获取写入永久武器库后自动隐藏。";
        return;
    case GuideKind::WorldUnique:
        if (p.sourceKey == 0x879291FCu) {
            p.traitZh = "唯一武器 · 全图 4 处派对点共享一把";
            p.condZh = "未获图鉴 · 任意一处拾取后 4 处同步隐藏";
            p.desc = "来自本体唯一武器拾取点，全图 4 处点位共享同一把「兽迷 DW-9」；任选一处拾取写入永久武器库后，其余点位自动隐藏。";
        } else if (p.sourceKey == 0x6E8770BAu) {
            p.traitZh = p.z >= 39.f ? fmtStr("唯一武器 · 高约 %.0f 米 · 2 处共享一把", p.z)
                                    : "唯一武器 · 全图 2 处共享一把";
            p.condZh = p.z >= 39.f ? "未获图鉴 · 位于高处，任意一处拾取后 2 处同步隐藏"
                                   : "未获图鉴 · 任意一处拾取后 2 处同步隐藏";
            p.desc = "来自本体唯一武器拾取点，全图 2 处共享同一把「士兵的战斗小刀」；获取写入永久武器库后自动隐藏。";
        } else if (p.sourceKey == 0xE0FB4976u) {
            p.traitZh = "唯一武器 · 高约 108 米 · 动态走私事件";
            p.condZh = "未获图鉴 · 位于高处，需登高或飞行到达拾取点";
            p.desc = "来自本体 scen_1815 精确拾取点（高度约 108 米），关联动态走私事件；拾取写入永久武器库后自动隐藏。";
        } else if (p.sourceKey == 0xEC552A26u) {
            p.traitZh = "唯一武器 · 高约 127 米 · 主线关联区域";
            p.condZh = "未获图鉴 · 位于高处且可能受主线章节进度影响";
            p.desc = "来自本体唯一武器拾取点（高度约 127 米），位于主线关联区域；拾取写入永久武器库后自动隐藏。";
        } else if (p.sourceKey == 0xC40F3EC4u) {
            p.traitZh = "唯一武器 · 水下深潜约 14 米 · 隐藏解谜";
            p.condZh = "未获图鉴 · 需潜水至水下解谜位置拾取";
            p.desc = "来自本体唯一武器拾取点，位于水下约 14 米深处并关联隐藏解谜；拾取写入永久武器库后自动隐藏。";
        } else if (p.z < -10.f) {
            p.traitZh = fmtStr("唯一武器 · 水下深潜约 %.0f 米", -p.z);
            p.condZh = "未获图鉴 · 需潜水至水下拾取，获取后自动隐藏";
            p.desc = "来自本体唯一武器水下精确拾取点（原版地图不标），拾取写入永久武器库后自动隐藏。";
        } else if (p.z >= 39.f) {
            p.traitZh = fmtStr("唯一武器 · 高楼/山顶约 %.0f 米", p.z);
            p.condZh = "未获图鉴 · 位于高处，需登高或飞行到达拾取";
            p.desc = "来自本体唯一武器高处精确拾取点（原版地图不标），拾取写入永久武器库后自动隐藏。";
        } else {
            p.traitZh = "唯一武器 · 地图固定拾取点（原版不标）";
            p.condZh = "未获图鉴 · 拾取写入永久武器库后自动隐藏";
            p.desc = "来自本体世界武器拾取点与唯一武器预设链（原版地图不标），拾取后永久持有，写入图鉴后自动隐藏。";
        }
        return;
    case GuideKind::Puzzle:
        p.traitZh = "解谜区域 · 留意现场机关";
        p.condZh = "这里只标位置，不代表机关已开启";
        switch (p.sourceKey) {
        case 0xB073A99Du:
            p.traitZh = "地下暗门 · 两处相邻线索";
            p.condZh = "从圆心向东北约 5 米，再看东侧";
            p.desc = "先找圆心东北约 5 米处，另一处在圆心以东约 6 米、略偏北。两处相距约 3 米，只标一个搜索区。";
            break;
        case 0x795D6530u:
            p.desc = "以变电站为中心，留意站内的互动提示。圈内位置用于搜索，进入区域不等于启动解谜。";
            break;
        case 0x9D09B521u: case 0x2D90DC1Cu:
            p.traitZh = "高塔 · 留意垂直位置";
            p.condZh = "到了塔下，再向高处找";
            p.desc = "地图标的是高处的搜索区。在地面进入圆圈，不代表已到达目标所在的高度。";
            break;
        case 0x130671E5u:
            p.desc = "围绕信号塔搜索，留意现场的互动提示。这里标的是区域，不代表塔顶有固定奖励。";
            break;
        case 0xE669C514u:
            p.desc = "劫案相关的机关区域。若现场没有互动提示，不能据此判断已经完成。";
            break;
        default:
            p.desc = "这里是解谜区域。请留意高低差和现场提示。";
        }
        return;
    case GuideKind::Event:
        p.traitZh = "奇遇线索 · 留意现场动静";
        p.condZh = "这里只标地点，不代表事件正在发生";
        switch (p.sourceKey) {
        case 0x98D05011u:
            p.zhName = p.enName = "拥抱收益 · 旅馆后续";
            p.traitZh = "艾迪的屋顶派对";
            p.condZh = "收到邀请后，留意电梯旁的艾迪";
            p.desc = "这是在酒吧结识艾迪·阿科斯塔之后的旅馆场景。看任务提示找电梯，再去屋顶；不用直接爬上楼顶。";
            break;
        case 0x28FEEAD6u: case 0x8B46C670u: case 0x59B80E2Fu:
        case 0xEBC24109u: case 0xD90D9884u: case 0x04B79D71u:
            p.traitZh = "幽灵高速 · 共六段路";
            p.condZh = "六处是位置线索，不是六个任务";
            p.desc = "沿这一带的公路留意异常。每段路有不同版本的场景，地图只标一次，经过某段路不会清除其他位置。";
            break;
        case 0x86F75C3Bu: case 0x7538B8BEu: case 0x868923F6u: case 0x74EC80BDu:
            p.traitZh = "救生员塔 · 共四处线索";
            p.condZh = "留意海边的曼尼和现场互动提示";
            p.desc = "如果现场出现寻找或等待曼尼的提示，跟随游戏指引。四座塔是候选地点，不代表必须逐一完成。";
            break;
        case 0x37633E19u:
            p.zhName = p.enName = "夜间卸货 · 场景区 (1/3)";
            p.traitZh = "卸货场景 · 非固定开场点";
            p.condZh = "此处只有场景范围";
            p.desc = "这里记录了卸货场景，不能确定事件从这里开始。没有现场互动提示时，无需原地等候。";
            break;
        case 0x9336EDBDu: case 0xD5E75726u: case 0x46BC38CEu:
            p.traitZh = "飞机走私 · 三处线索";
            p.desc = "这里标的是场景区域。不同地点可能对应不同情节，不会因为你去过其他地点就隐藏这里。";
            break;
        case 0x8529A1D3u: case 0xDCA15670u: case 0x176EFA5Au: {
            const int n = p.sourceKey == 0x8529A1D3u ? 1 : p.sourceKey == 0xDCA15670u ? 2 : 3;
            p.zhName = p.enName = fmtStr("UFO 追寻者搜索区 (%d/3)", n);
            p.traitZh = "UFO 追寻者 · 大范围搜索";
            p.condZh = "圆心不是人物出现的位置";
            p.desc = "这是范围线索，不是固定碰面点。沿途留意现场动静，不用守在圆心。";
            break;
        }
        default:
            p.desc = "这里是奇遇相关场景。经过此地不算触发，现场没有动静也不代表已完成。";
        }
        return;
    default:
        p.traitZh = "支线场景 · 留意现场线索";
        p.condZh = "地点不代表任务当前可接";
        if (p.sourceKey == 0x793C494Bu) {
            p.traitZh = "红树林先生 · 柯克的调查";
            p.condZh = "按柯克的消息确认当前步骤";
            p.desc = "找树雕时，在鹈鹕谷留意树上的雕像，把位置发给柯克。若已收到见面消息，按提示前往水蝮蛇湖附近。";
        } else if (p.sourceKey == 0x55ED2367u) {
            p.traitZh = "湿人湾 · 调查区域";
            p.condZh = "本点以南约 91 米也有调查线索";
            p.desc = "本点附近有场景布置；游戏的同名调查地点在南偏西约 91 米。两处一起看，不用按地图高度盲目下潜。";
        } else {
            p.desc = "这里是支线场景。留意现场物品和任务提示，经过这里不等于已触发或完成。";
        }
        return;
    }
}

// Match only links recovered through the puzzle node and collectible metadata.
// A missing owner, a different key, or a changed 3D location keeps the raw clue.
void foldMuralPuzzle(Poi& p, std::vector<Poi>& owners) {
    if (p.cat != 3 || p.guide != GuideKind::Puzzle) return;
    uint32_t muralKey;
    switch (p.sourceKey) {
    case 0x124BDAA0u: muralKey = 0x9C16F4D0u; break; // node C0C0DE8C
    case 0xEFC160D4u: muralKey = 0x8AC4522Bu; break; // node ECCF36A8
    case 0x0FC75381u: muralKey = 0x59818DA8u; break; // node C2FAE300
    default: return;
    }
    for (auto& q : owners) {
        if (q.isGuide() || q.cat != 2 || q.itemHash != muralKey) continue;
        const float dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
        if (dx * dx + dy * dy + dz * dz <= 1.f) {
            p.condFlags |= POI_MATCHED;
            q.desc = "这幅壁画在高处，附近的解谜区也指向它。留意高低差。游戏记入收藏后，这里不再显示标记。";
        }
        return;
    }
}

bool loadPois() {
    struct NativePoint { int cat; float x, y, z; uint32_t progress; };
    static constexpr NativePoint fixed[] = {
#include "native_points.inc"
    };
    static_assert(sizeof(fixed) / sizeof(*fixed) == 50, "incomplete verified point table");

    struct Guide { int cat; GuideKind kind; uint32_t key; float x, y, z, radius, endX, endY; const char* title; };
    static constexpr Guide verified[] = {
#include "native_guides.inc"
    };
    static_assert(sizeof(verified) / sizeof(*verified) == 308, "incomplete pure-native guide table");

    std::vector<Poi> next;
    next.reserve(kCatalogCount);
    std::unordered_set<uint32_t> progressKeys;
    std::vector<ProgressGroup> groups;
    groups.reserve(sizeof(fixed) / sizeof(*fixed));
    int counts[kCatCount] = {};

    for (const auto& e : fixed) {
        if ((e.cat != 2 && e.cat != 4) || !e.progress) return false;
        if (!progressKeys.insert(e.progress).second) return false;
        groups.push_back({e.progress, {static_cast<int>(next.size())}});

        Poi p;
        p.id = static_cast<int>(next.size());
        p.cat = e.cat;
        p.x = e.x;
        p.y = e.y;
        p.z = e.z;
        p.itemHash = e.progress;
        ++counts[e.cat];
        if (!nativeLabelMatches(p.id, e.cat, e.progress)) return false;
        p.zhName = kCatalog[p.id].name;
        p.enName = kCatalog[p.id].english;
        p.traitZh = "游戏收藏条目 · 位置和进度编号已核对";
        p.desc = "游戏记入收藏后自动隐藏。靠近、路过或现场空着都不算已拿。";
        next.push_back(std::move(p));
    }
    if (counts[2] != 5 || counts[4] != 45 || groups.size() != 50) return false;

    for (const auto& r : verified) {
        const bool isVehicle = (r.kind == GuideKind::Slot);
        const bool isItem = (r.kind == GuideKind::Case || r.kind == GuideKind::Reward ||
                             r.kind == GuideKind::WeaponHouse || r.kind == GuideKind::WorldUnique);
        if (r.cat != (isVehicle ? 1 : isItem ? 0 : 3) || !r.key || !r.title || !r.title[0] ||
            r.kind == GuideKind::None || !std::isfinite(r.x) || !std::isfinite(r.y) ||
            !std::isfinite(r.z) || !std::isfinite(r.radius) || r.radius < 0.f) {
            return false;
        }
        Poi p;
        p.id = static_cast<int>(next.size());
        p.cat = r.cat;
        p.guide = r.kind;
        p.sourceKey = r.key;
        p.x = r.x;
        p.y = r.y;
        p.z = r.z;
        p.radius = r.radius;
        p.endX = r.endX;
        p.endY = r.endY;
        if (!nativeLabelMatches(p.id, r.cat, r.key)) return false;
        p.zhName = kCatalog[p.id].name;
        p.enName = kCatalog[p.id].english;
        populateGuideMeta(p);
        foldMuralPuzzle(p, next);
        ++counts[r.cat];
        next.push_back(std::move(p));
    }
    if (counts[0] != 45 || counts[1] != 214 || counts[3] != 49) return false;
    if (next.size() != kCatalogCount) return false;

    // 不偏移目标，悬停时并列同点及 3 米以内的其他线索。
    g_neighbors.assign(next.size(), {});
    for (const auto& p : next) {
        for (int j = 0; j < p.id; ++j) {
            const float dx = p.x - next[j].x, dy = p.y - next[j].y;
            if (dx * dx + dy * dy > 9.f) continue;
            g_neighbors[p.id].push_back(j);
            g_neighbors[j].push_back(p.id);
        }
    }
    g_pois.swap(next);
    g_groups.swap(groups);
    clearProgressSession();
    std::copy_n(counts, kCatCount, g_catCounts);
    logMsg(KEROSENE_LOG_INFO,
           "HMB load ok: total=%zu collectibles=50(keys=%zu) weapons=%d cars=%d scenes=%d",
           g_pois.size(), g_groups.size(), g_catCounts[0], g_catCounts[1], g_catCounts[3]);
    return true;
}

// Sync blips
void reportCoverage(const char* phase) {
    int have[kCatCount] = {}, want[kCatCount] = {};
    for (const auto& b : g_active) ++have[g_pois[b.poiIndex].cat];
    for (size_t i = 0; i < g_desired.size(); ++i) {
        if (g_desired[i] != PointState::Hidden) ++want[g_pois[i].cat];
    }
    logMsg(KEROSENE_LOG_INFO,
           "HMB map %s: active=%zu target=%zu pending=%zu weapons=%d/%d cars=%d/%d scenes=%d/%d collectibles=%d/%d rejected=%u lost=%u tintFail=%u",
           phase, g_active.size(), g_requested, g_requested - g_active.size(),
           have[0], want[0], have[1], want[1], have[3], want[3],
           have[2] + have[4], want[2] + want[4],
           g_rejected, g_lost, g_tintFailures);
}

void appendHoverPoints(size_t begin);

void advanceBlips(Vector3 pos) {
    const bool cleanMode = g_api && ((g_api->get_state(g_api->context) & KEROSENE_STATE_CLEAN_MODE) != 0);
    if (!g_blipsOk || !g_progressReady || !g_enabled || cleanMode) return;
    const auto until = MarkerClock::now() + std::chrono::milliseconds(kSliceMs);

    const bool auditDue = !g_confirmed || g_now >= g_nextAuditAt;
    const auto count = auditDue ? std::min<size_t>(g_active.size(), g_confirmed ? 24 : kValidatePerTick) : 0;
    if (auditDue) g_nextAuditAt = g_now + 0.1;
    for (size_t i = 0; i < count && !g_active.empty(); ++i) {
        if (g_nextAudit >= g_active.size()) g_nextAudit = 0;
        auto& b = g_active[g_nextAudit];
        if (HUD::DOES_BLIP_EXIST(b.handle)) {
            ++g_nextAudit;
            if (!g_confirmed) ++g_stableChecks;
        } else {
            {
                std::lock_guard<std::mutex> lk(g_pauseOverlay.mu);
                g_pauseOverlay.visiblePois.erase(b.handle);
            }
            g_handles.erase(b.handle);
            b = g_active.back();
            g_active.pop_back();
            ++g_lost;
            g_stableChecks = 0;
            g_confirmed = false;
            g_pendingWrite = true;
            g_nextSync = 0.0;
        }
        if (MarkerClock::now() >= until) break;
    }

    const size_t begin = g_active.size();
    if (g_now >= g_retryAfter && g_nextDraw < g_queue.size()) {
        int attempts = 0;
        while (g_nextDraw < g_queue.size() && attempts < kCreatePerTick) {
            const int idx = g_queue[g_nextDraw++];
            const auto& p = g_pois[idx];
            if (!shouldListPoi(p) || g_desired[idx] != pointState(p)) {
                g_nextSync = 0.0;
                continue;
            }
            ++attempts;
            const int h = createPoiBlip(p, shouldGreyPoi(p), pos);
            if (h) {
                g_probeRetry = false;
                g_handles.insert(h);
                g_active.push_back({idx, h, g_desired[idx]});
                g_pendingWrite = true;
            } else {
                ++g_rejected;
                if (g_now >= g_warnAfter) {
                    logMsg(KEROSENE_LOG_INFO, "HMB map refused: id=%d section=%d; kept for retry",
                           idx + 1, kCatalog[idx].group);
                    reportCoverage("retry");
                    g_warnAfter = g_now + 5.0;
                }
            }
            if (g_probeRetry || MarkerClock::now() >= until) break;
        }
        if (attempts && begin == g_active.size()) {
            g_retryAfter = g_now + 1.0;
            g_probeRetry = true;
        }
        if (g_nextDraw == g_queue.size()) g_nextSync = 0.0;
    }
    if (begin != g_active.size()) {
        appendHoverPoints(begin);
        g_stableChecks = 0;
        g_confirmed = false;
        if (g_active.size() == g_requested) reportCoverage("created");
    }
    if (!g_confirmed && g_active.size() == g_requested && g_stableChecks >= g_active.size()) {
        reportCoverage("verified");
        g_confirmed = true;
    }
    if (g_pendingWrite && (g_now >= g_writeAfter || g_active.size() == g_requested)) {
        saveActiveHandlesFile();
        g_writeAfter = g_now + 0.25;
        g_pendingWrite = false;
    }
}

void syncBlips(Vector3 playerPos) {
    if (!g_blipsOk || g_pois.empty()) return;

    const bool cleanMode = g_api && ((g_api->get_state(g_api->context) & KEROSENE_STATE_CLEAN_MODE) != 0);
    if (!g_enabled || cleanMode || !g_progressReady) {
        if (!g_active.empty() || !g_desired.empty()) clearAllBlips();
        return;
    }

    if (g_forceRefresh) {
        ++g_progressionGen;
        clearAllBlips();
        g_forceRefresh = false;
    }

    std::vector<PointState> desired(g_pois.size(), PointState::Hidden);
    size_t wantCount = 0;
    for (const auto& p : g_pois) {
        if (shouldListPoi(p)) {
            desired[p.id] = pointState(p);
            ++wantCount;
        }
    }

    const bool planChanged = (desired != g_desired);
    if (planChanged) {
        g_desired.swap(desired);
        g_requested = wantCount;
        g_planBegan = MarkerClock::now();
        g_perfPending = true;
        g_costTotal = g_costPeak = 0.0;
        g_costTicks = 0;
        g_costReportAfter = g_now + 30.0;
        g_queue.clear();
        g_nextDraw = 0;
        g_retryAfter = 0.0;
        g_probeRetry = false;
        g_confirmed = false;
        g_stableChecks = 0;
        ++g_progressionGen;

        for (size_t i = 0; i < g_active.size();) {
            auto& b = g_active[i];
            if (b.poiIndex >= 0 && b.poiIndex < int(g_pois.size()) && g_desired[b.poiIndex] == b.state) {
                ++i;
                continue;
            }
            g_handles.erase(b.handle);
            if (HUD::DOES_BLIP_EXIST(b.handle)) removeBlipHandle(b.handle);
            b = g_active.back();
            g_active.pop_back();
            g_pendingWrite = true;
        }
        reportCoverage("target");
    }

    if (g_nextDraw >= g_queue.size() && g_active.size() < g_requested && g_now >= g_retryAfter) {
        std::vector<bool> live(g_pois.size(), false);
        for (const auto& b : g_active) live[b.poiIndex] = true;
        std::vector<int> section[kSectionsN];
        for (const auto& p : g_pois) {
            if (!live[p.id] && g_desired[p.id] != PointState::Hidden) section[kCatalog[p.id].group].push_back(p.id);
        }
        g_queue.clear();
        g_nextDraw = 0;
        for (size_t n = 0; g_queue.size() < g_requested - g_active.size(); ++n) {
            for (const auto& part : section) {
                if (n < part.size()) g_queue.push_back(part[n]);
            }
        }
    }
    publishHoverSnapshot(playerPos);
}

// Hover condition & tick loop
struct CondLine {
    std::string text;
    uint32_t color;
};

std::vector<CondLine> buildConditionLines(const Poi& p, const Vector3& player) {
    std::vector<CondLine> lines;
    const auto state = pointState(p);
    lines.push_back({stateReason(p),
                     state == PointState::Ready ? kColMint : state == PointState::Blocked ? kColGold : kColTextHigh});
    if (state == PointState::Blocked) {
        lines.push_back({p.collectFoundCount < 0 ? "进度待核实" : "未拿", kColTextMuted});
    }
    if (p.isGuide() && p.radius > 0.f) {
        const float vx = p.endX - p.x, vy = p.endY - p.y, span = vx * vx + vy * vy;
        const float u = span > 0.f ? std::clamp(((player.x - p.x) * vx + (player.y - p.y) * vy) / span, 0.f, 1.f) : 0.f;
        const float delta = dist2D(player, p.x + u * vx, p.y + u * vy) - p.radius;
        lines.push_back({fmtStr(p.guide == GuideKind::PathEnd ? "沿剧情区段两侧约 %.0f 米" : "地图半径约 %.0f 米", p.radius),
                         kColTextMuted});
        lines.push_back({delta <= 0.f ? (p.cat == 3 ? "已在搜索范围内 · 留意现场提示" : "已在地图范围内 · 触发待核") : fmtStr("到范围边缘约 %.0f 米", delta), kColTextMuted});
        return lines;
    }
    if (p.cat == 3 && p.isGuide()) {
        lines.push_back({fmtStr("到线索位置的水平距离约 %.0f 米", dist2D(player, p.x, p.y)), kColTextMuted});
        return lines;
    }
    const bool skipZeroRewardZ = (p.guide == GuideKind::Reward && p.z == 0.f);
    const float height = p.z - player.z;
    if (!skipZeroRewardZ && std::isfinite(height) && std::abs(height) >= 2.f) {
        if (p.z < -10.f) {
            lines.push_back({fmtStr("位于水下约 %.0f 米（比你%s约 %.0f 米）", -p.z,
                                    height > 0.f ? "高" : "低", std::abs(height)),
                             kColTextMuted});
        } else {
            lines.push_back({fmtStr("目标比你%s约 %.0f 米", height > 0.f ? "高" : "低", std::abs(height)),
                             kColTextMuted});
        }
    }
    return lines;
}

void suspendForLoad() {
    if (g_wasSaveLoading) return;
    g_wasSaveLoading = true;
    logMsg(KEROSENE_LOG_INFO, "HMB session: loading or player unavailable, dropping cached progress");
    clearProgressSession();
    if (!g_active.empty() || !g_desired.empty()) clearAllBlips();
}

void onTick(void*, double dt) {
    g_now += dt;
    const bool loading = (g_saveLoadOk && vh::invoke<BOOL>(kSavegameLoadPending) != FALSE) ||
                         (g_loadingScreenOk && DLC::GET_IS_LOADING_SCREEN_ACTIVE() != FALSE);
    if (loading) {
        suspendForLoad();
        return;
    }
    Ped me = PLAYER::PLAYER_PED_ID();
    if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me)) {
        suspendForLoad();
        return;
    }
    g_wasSaveLoading = false;
    const Vector3 pos = ENTITY::GET_ENTITY_COORDS(me, FALSE);
    if (g_hasLastPos && dist2D(pos, g_lastPlayerPos.x, g_lastPlayerPos.y) > kSaveReloadJumpDist) {
        clearProgressSession();
    }
    g_lastPlayerPos = pos;
    g_hasLastPos = true;

    if (g_needFullScan || g_now >= g_nextNearPoll) {
        const bool full = g_needFullScan;
        g_needFullScan = false;
        g_nextNearPoll = g_now + kNearPollEverySec;
        scanProgress(pos, full);
        syncDiscoveryAndBag(me);
    }

    const auto mapStart = MarkerClock::now();
    const bool cleanMode = g_api && ((g_api->get_state(g_api->context) & KEROSENE_STATE_CLEAN_MODE) != 0);
    if (g_now >= g_nextSync || (!g_desired.empty() && cleanMode)) {
        g_nextSync = g_now + kSyncEverySec;
        syncBlips(pos);
    }

    advanceBlips(pos);
    if (!g_desired.empty()) {
        const auto now = MarkerClock::now();
        const double ms = std::chrono::duration<double, std::milli>(now - mapStart).count();
        g_costTotal += ms;
        g_costPeak = std::max(g_costPeak, ms);
        ++g_costTicks;
        if ((g_confirmed && g_perfPending) || g_now >= g_costReportAfter) {
            const auto elapsed = std::chrono::duration<double>(now - g_planBegan).count();
            logMsg(KEROSENE_LOG_INFO,
                   "HMB marker CPU: active=%zu requested=%zu verified=%d elapsed=%.2fs ticks=%d meanMs=%.3f peakMs=%.3f",
                   g_active.size(), g_requested, g_confirmed ? 1 : 0, elapsed, g_costTicks,
                   g_costTotal / g_costTicks, g_costPeak);
            g_costTotal = g_costPeak = 0.0;
            g_costTicks = 0;
            g_costReportAfter = g_now + 30.0;
            if (g_confirmed) g_perfPending = false;
        }
    }
}

void onEffectsOff(void*, const KeroEventV1*) {
    g_enabled = false;
    clearAllBlips();
}

// Pause-Map Pure Hover Layered Window (GDI+ per-pixel alpha, runs at 30Hz independently)
std::vector<std::string> wrapUtf8(const std::string& text, int maxCols, int maxLines) {
    std::vector<std::string> lines;
    std::string cur;
    int col = 0;
    for (size_t i = 0; i < text.size();) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '\n') {
            lines.push_back(cur);
            cur.clear();
            col = 0;
            ++i;
            if (int(lines.size()) >= maxLines) break;
            continue;
        }
        size_t len = (c < 0x80) ? 1 : ((c & 0xE0) == 0xC0) ? 2 : ((c & 0xF0) == 0xE0) ? 3 : 4;
        if (i + len > text.size()) break;
        int w = (len >= 3) ? 2 : 1;
        if (col + w > maxCols && !cur.empty()) {
            if (len == 1 && c != ' ') {
                size_t sp = cur.rfind(' ');
                if (sp != std::string::npos && sp > cur.size() / 2) {
                    std::string next = cur.substr(sp + 1);
                    cur.resize(sp);
                    lines.push_back(cur);
                    cur = next;
                    col = int(cur.size());
                    if (int(lines.size()) >= maxLines) break;
                } else {
                    lines.push_back(cur);
                    cur.clear();
                    col = 0;
                    if (int(lines.size()) >= maxLines) break;
                }
            } else {
                lines.push_back(cur);
                cur.clear();
                col = 0;
                if (int(lines.size()) >= maxLines) break;
            }
        }
        if (col == 0 && len == 1 && c == ' ') {
            ++i;
            continue;
        }
        cur.append(text, i, len);
        col += w;
        i += len;
    }
    if (!cur.empty() && int(lines.size()) < maxLines) {
        lines.push_back(cur);
    } else if (!cur.empty() && !lines.empty()) {
        if (lines.back().size() > 4) lines.back() += "...";
    }
    return lines;
}

void appendHoverPoints(size_t begin) {
    std::lock_guard<std::mutex> lk(g_pauseOverlay.mu);
    auto& visible = g_pauseOverlay.visiblePois;
    for (size_t i = begin; i < g_active.size(); ++i) {
        const auto& b = g_active[i];
        const auto& p = g_pois[b.poiIndex];
        if (!shouldListPoi(p)) continue;
        auto& copy = visible.insert_or_assign(b.handle, p).first->second;
        std::string nearby;
        for (int other : g_neighbors[p.id]) {
            if (other < 0 || other >= int(g_pois.size()) || !shouldListPoi(g_pois[other])) continue;
            const auto& q = g_pois[other];
            const bool same = (q.x == p.x && q.y == p.y);
            nearby += fmtStr("%s：%s。", same ? "同点还有" : "3 米内", q.zhName.c_str());
        }
        if (!nearby.empty()) copy.desc = nearby + "\n" + p.desc;
    }
}

void publishHoverSnapshot(Vector3 playerPos) {
    bool changed = false;
    {
        std::lock_guard<std::mutex> lk(g_pauseOverlay.mu);
        auto& s = g_pauseOverlay.snap;
        changed = (s.progressionGen != g_progressionGen);
        s.enabled = g_enabled;
        s.progressionGen = g_progressionGen;
        s.playerPos = playerPos;
        if (changed) g_pauseOverlay.visiblePois.clear();
    }
    if (changed) appendHoverPoints(0);
}

Gdiplus::Color gpColor(uint32_t rgba) {
    return Gdiplus::Color(BYTE(rgba & 0xFFu), BYTE((rgba >> 24) & 0xFFu), BYTE((rgba >> 16) & 0xFFu),
                          BYTE((rgba >> 8) & 0xFFu));
}

bool snapShouldGrey(const Poi& p, const HoverCardSnap&) { return shouldGreyPoi(p); }
std::vector<CondLine> buildSnapCondLines(const Poi& p, const HoverCardSnap& snap) {
    return buildConditionLines(p, snap.playerPos);
}

HWND findGameWindow() {
    HWND fg = GetForegroundWindow();
    if (fg) {
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        if (pid == GetCurrentProcessId()) return fg;
    }
    HWND w = FindWindowW(L"sgaWindowClass", nullptr);
    if (w && IsWindowVisible(w)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        if (pid == GetCurrentProcessId() && GetForegroundWindow() == w) return w;
    }
    return nullptr;
}

void renderLayeredHoverCard(HWND hwnd, const RECT& gameRect, const Poi& p, const HoverCardSnap& snap,
                            Gdiplus::Image* iconImg) {
    const int gw = std::max<int>(gameRect.right - gameRect.left, 640);
    const int gh = std::max<int>(gameRect.bottom - gameRect.top, 360);
    const float sc = float(gh) / 1080.0f;

    const int cardW = std::clamp(int(std::lround(gw * 0.255f)), 340, 1080);
    const float pad = 16.f * sc;
    const float headerH = 48.f * sc;
    const float footerH = 38.f * sc;

    const CatMeta& cm = kCats[p.cat];
    const bool greyed = snapShouldGrey(p, snap);
    const bool owned = p.isOwned();
    const uint32_t accent = owned ? kColSky : (greyed ? kColGrey : cm.accentColor);
    const uint32_t stripe = owned ? kColSky : accent;

    const auto condLines = buildSnapCondLines(p, snap);
    const auto descLines = wrapUtf8(p.desc, 42, 8);

    const bool hasSubEn = (!p.enName.empty() && p.zhName != p.enName);
    const float titleBlockH = (hasSubEn ? 80.f : 58.f) * sc;
    const float condRowH = 22.f * sc;
    const float condBlockH = condLines.empty()
                                 ? 0.f
                                 : (30.f * sc + float(std::min<size_t>(condLines.size(), 4)) * condRowH + 12.f * sc);
    const float descRowH = 22.f * sc;
    const float descBlockH = 30.f * sc + float(descLines.size()) * descRowH + 14.f * sc;
    const int cardH =
        std::max<int>(int(std::ceil(headerH + titleBlockH + condBlockH + descBlockH + footerH)), int(180.f * sc));

    const int posX = gameRect.right - cardW - int(std::lround(gw * 0.022f));
    const int posY = gameRect.top + int(std::lround(gh * 0.19f));

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = cardW;
    bmi.bmiHeader.biHeight = -cardH;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screenDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ oldBmp = SelectObject(memDC, bmp);

    {
        Gdiplus::Graphics g(memDC);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));

        Gdiplus::SolidBrush bDark(gpColor(kColBgDark));
        Gdiplus::SolidBrush bHdr(gpColor(greyed ? kColBgLocked : kColBgHeader));
        Gdiplus::SolidBrush bAccent(gpColor(accent));
        Gdiplus::SolidBrush bStripe(gpColor(stripe));
        Gdiplus::SolidBrush bBorder(gpColor(kColBorder));
        Gdiplus::SolidBrush bFooter(gpColor(kColFooter));
        Gdiplus::SolidBrush bCondBg(gpColor(kColBgCondBox));
        Gdiplus::SolidBrush bGold(gpColor(kColGold));

        g.FillRectangle(&bDark, 0.f, 0.f, float(cardW), float(cardH));
        g.FillRectangle(&bHdr, 0.f, 0.f, float(cardW), headerH);
        g.FillRectangle(&bAccent, 0.f, 0.f, float(cardW), std::max(2.f, 3.f * sc));
        g.FillRectangle(&bStripe, 0.f, 0.f, std::max(3.f, 4.f * sc), float(cardH));
        g.FillRectangle(&bBorder, float(cardW) - 1.f, 0.f, 1.f, float(cardH));
        g.FillRectangle(&bBorder, 0.f, float(cardH) - 1.f, float(cardW), 1.f);

        Gdiplus::FontFamily ff(L"Microsoft YaHei UI");
        Gdiplus::Font fHdr(&ff, 14.5f * sc, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fTitle(&ff, 21.f * sc, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSub(&ff, 13.f * sc, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fTrait(&ff, 14.5f * sc, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fLabel(&ff, 13.f * sc, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fBody(&ff, 14.f * sc, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fFoot(&ff, 13.f * sc, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        Gdiplus::StringFormat sfLeft;
        sfLeft.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        sfLeft.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        Gdiplus::StringFormat sfRight;
        sfRight.SetAlignment(Gdiplus::StringAlignmentFar);
        sfRight.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        auto drawTxt = [&](const std::string& utf8, const Gdiplus::Font& fnt, uint32_t rgba, float x, float y,
                           float w, float h, bool rightAlign = false) {
            std::wstring ws = utf8ToWide(utf8);
            Gdiplus::SolidBrush br(gpColor(rgba));
            Gdiplus::RectF rc(x, y, w, h);
            g.DrawString(ws.c_str(), int(ws.size()), &fnt, rc, rightAlign ? &sfRight : &sfLeft, &br);
        };

        float hx = pad;
        if (iconImg) {
            float isz = 26.f * sc;
            g.DrawImage(iconImg, hx, (headerH - isz) * 0.5f + 1.f * sc, isz, isz);
            hx += isz + 10.f * sc;
        }
        drawTxt(fmtStr("%s · 大地图悬停", cm.tag), fHdr, kColTextXHigh, hx, 14.f * sc, float(cardW) * 0.55f, 26.f * sc);
        const char* statusTxt = poiStatus(p);
        uint32_t statusCol = owned ? kColSky
                                   : (pointState(p) == PointState::Blocked ? kColGold
                                      : pointState(p) == PointState::Ready ? kColMint
                                                                           : accent);
        drawTxt(statusTxt, fLabel, statusCol, pad, 15.f * sc, float(cardW) - pad * 2.f, 24.f * sc, true);

        float y = headerH + 12.f * sc;
        const float innerW = float(cardW) - pad * 2.f;
        drawTxt(p.zhName, fTitle, kColTextXHigh, pad, y, innerW, 28.f * sc);
        y += 28.f * sc;
        if (hasSubEn) {
            drawTxt(p.enName, fSub, kColTextMuted, pad, y, innerW, 20.f * sc);
            y += 20.f * sc;
        }
        drawTxt(p.traitZh, fTrait, accent, pad, y, innerW, 22.f * sc);
        y = headerH + titleBlockH;

        if (!condLines.empty()) {
            float bx = pad - 4.f * sc;
            float bw = float(cardW) - bx * 2.f;
            float bh = condBlockH - 6.f * sc;
            g.FillRectangle(&bCondBg, bx, y + 2.f * sc, bw, bh);
            g.FillRectangle(&bGold, bx, y + 2.f * sc, std::max(2.f, 3.f * sc), bh);
            drawTxt("进度与现场提示", fLabel, kColGold, pad + 4.f * sc, y + 7.f * sc, innerW, 20.f * sc);
            float cy = y + 28.f * sc;
            for (size_t i = 0; i < std::min<size_t>(condLines.size(), 4); ++i) {
                drawTxt(condLines[i].text, fBody, condLines[i].color, pad + 4.f * sc, cy, innerW - 4.f * sc, condRowH);
                cy += condRowH;
            }
            y += condBlockH;
        } else {
            g.FillRectangle(&bBorder, pad, y, innerW, 1.f);
        }

        drawTxt("位置与来源", fLabel, kColTextMuted, pad, y + 8.f * sc, innerW, 20.f * sc);
        float dy = y + 28.f * sc;
        for (const auto& ln : descLines) {
            drawTxt(ln, fBody, kColTextHigh, pad, dy, innerW, descRowH);
            dy += descRowH;
        }

        float fy = float(cardH) - footerH;
        g.FillRectangle(&bFooter, std::max(3.f, 4.f * sc), fy, float(cardW) - std::max(3.f, 4.f * sc) - 1.f,
                        footerH - 1.f);
        g.FillRectangle(&bBorder, std::max(3.f, 4.f * sc), fy, float(cardW) - std::max(3.f, 4.f * sc) - 1.f, 1.f);
        float dist = dist2D(snap.playerPos, p.x, p.y);
        std::string distTxt = dist < 1000.f ? fmtStr("距离 %.0f 米", dist) : fmtStr("距离 %.2f 公里", dist / 1000.f);
        drawTxt(distTxt, fFoot, kColTextXHigh, pad, fy + 10.f * sc, innerW * 0.45f, 22.f * sc);
        const char* footHint = (p.cat == 3) ? "移开指针关闭 · 位置线索" : "移开指针关闭 · 获取后自动隐藏";
        drawTxt(footHint, fFoot, kColTextMuted, pad, fy + 10.f * sc, innerW, 22.f * sc, true);
    }

    POINT ptSrc{0, 0};
    POINT ptDst{posX, posY};
    SIZE szWnd{cardW, cardH};
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(hwnd, screenDC, &ptDst, &szWnd, memDC, &ptSrc, 0, &bf, ULW_ALPHA);

    SelectObject(memDC, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDC);
    ReleaseDC(nullptr, screenDC);
}

DWORD WINAPI pauseHoverThreadProc(LPVOID) {
    HMODULE selfMod = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                       reinterpret_cast<LPCWSTR>(&pauseHoverThreadProc), &selfMod);

    ULONG_PTR gdipToken = 0;
    Gdiplus::GdiplusStartupInput gdipIn;
    if (Gdiplus::GdiplusStartup(&gdipToken, &gdipIn, nullptr) != Gdiplus::Ok) {
        if (selfMod) FreeLibraryAndExitThread(selfMod, 0);
        return 0;
    }

    Gdiplus::Image* catImgs[kCatCount] = {};
    Gdiplus::Image* lockImg = nullptr;
    if (!g_pauseOverlay.iconDir.empty()) {
        for (int i = 0; i < kCatCount; ++i) {
            std::wstring p =
                (fs::path(g_pauseOverlay.iconDir) / utf8ToWide(fmtStr("cat%d.png", i == 3 ? 2 : i))).wstring();
            auto* img = Gdiplus::Image::FromFile(p.c_str());
            if (img && img->GetLastStatus() == Gdiplus::Ok) catImgs[i] = img;
            else delete img;
        }
        std::wstring lp = (fs::path(g_pauseOverlay.iconDir) / L"locked.png").wstring();
        auto* limg = Gdiplus::Image::FromFile(lp.c_str());
        if (limg && limg->GetLastStatus() == Gdiplus::Ok) lockImg = limg;
        else delete limg;
    }

    const wchar_t* kClsName = L"HiddenMapBlipsHoverCardV40";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClsName;
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kClsName, L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);

    bool visible = false;
    int lastPoi = -1;
    uint32_t lastProgGen = 0;
    RECT lastRect{};

    while (WaitForSingleObject(g_pauseOverlay.stopEv, 33) == WAIT_TIMEOUT) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!hwnd || !g_mem1021Ok) continue;

        HWND gameWnd = findGameWindow();
        if (!gameWnd) {
            if (visible) {
                ShowWindow(hwnd, SW_HIDE);
                visible = false;
                lastPoi = -1;
            }
            continue;
        }

        const int32_t hovered = readHoveredBlipHandle();
        int poiIdx = -1;
        HoverCardSnap snapCopy;
        Poi hoveredPoi;
        if (hovered != 0) {
            std::lock_guard<std::mutex> lk(g_pauseOverlay.mu);
            if (g_pauseOverlay.snap.enabled) {
                auto it = g_pauseOverlay.visiblePois.find(hovered);
                if (it != g_pauseOverlay.visiblePois.end()) {
                    hoveredPoi = it->second;
                    poiIdx = hoveredPoi.id;
                    snapCopy = g_pauseOverlay.snap;
                }
            }
        }

        if (poiIdx < 0) {
            if (visible) {
                ShowWindow(hwnd, SW_HIDE);
                visible = false;
                lastPoi = -1;
            }
            continue;
        }

        RECT rc{};
        GetClientRect(gameWnd, &rc);
        POINT tl{rc.left, rc.top}, br{rc.right, rc.bottom};
        ClientToScreen(gameWnd, &tl);
        ClientToScreen(gameWnd, &br);
        RECT screenRc{tl.x, tl.y, br.x, br.y};

        const bool rectChanged = (screenRc.left != lastRect.left || screenRc.top != lastRect.top ||
                                  screenRc.right != lastRect.right || screenRc.bottom != lastRect.bottom);
        if (!visible || poiIdx != lastPoi || rectChanged || snapCopy.progressionGen != lastProgGen) {
            const Poi& p = hoveredPoi;
            Gdiplus::Image* icon = (pointState(p) == PointState::Blocked && lockImg) ? lockImg : catImgs[p.cat];
            renderLayeredHoverCard(hwnd, screenRc, p, snapCopy, icon);
            if (!visible) {
                ShowWindow(hwnd, SW_SHOWNA);
                visible = true;
            }
            lastPoi = poiIdx;
            lastProgGen = snapCopy.progressionGen;
            lastRect = screenRc;
        }
    }

    if (hwnd) DestroyWindow(hwnd);
    UnregisterClassW(kClsName, wc.hInstance);
    for (auto* img : catImgs) delete img;
    delete lockImg;
    Gdiplus::GdiplusShutdown(gdipToken);
    if (selfMod) FreeLibraryAndExitThread(selfMod, 0);
    return 0;
}

void startPauseHoverOverlay() {
    if (g_pauseOverlay.thread) return;
    g_pauseOverlay.iconDir = g_dataDir.empty() ? L"" : (fs::path(g_dataDir) / L"icons").wstring();
    g_pauseOverlay.stopEv = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_pauseOverlay.thread = CreateThread(nullptr, 0, pauseHoverThreadProc, nullptr, 0, nullptr);
}

void stopPauseHoverOverlay() {
    if (g_pauseOverlay.stopEv) SetEvent(g_pauseOverlay.stopEv);
    if (g_pauseOverlay.thread) {
        WaitForSingleObject(g_pauseOverlay.thread, 800);
        CloseHandle(g_pauseOverlay.thread);
        g_pauseOverlay.thread = nullptr;
    }
    if (g_pauseOverlay.stopEv) {
        CloseHandle(g_pauseOverlay.stopEv);
        g_pauseOverlay.stopEv = nullptr;
    }
}

}  // namespace

extern "C" {

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    if (!out || out->size < sizeof(KeroseneAddonInfoV1)) return KEROSENE_BAD_ARG;
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 1;
    out->flags = 0;
    snprintf(out->id, sizeof(out->id), "wuruoye.hidden-map-blips");
    snprintf(out->name, sizeof(out->name), "本体地图线索（无卡版）");
    snprintf(out->version, sizeof(out->version), "4.3.2-no-cards");
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (!api || api->size < sizeof(KeroseneApiV1)) return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    g_enabled = true;
    void* c = api->context;

    g_blipsOk = nativeExists(kAddForCoords) && nativeExists(kSetSprite) && nativeExists(kRemoveBlip) &&
                nativeExists(kBlipExists);
    g_blipTextOk = nativeExists(kBlipSetTextByHash);
    g_saveLoadOk = nativeExists(kSavegameLoadPending);
    g_loadingScreenOk = nativeExists(kLoadingScreen);
    g_collectableOk = nativeExists(kCollectableNumFound);
    g_bagSupported = nativeExists(kPedInventory) && nativeExists(kInventoryCountByItem);
    g_discoverOk = nativeExists(kIsDiscovered);
    g_gameBase = reinterpret_cast<uintptr_t>(getGameBase());
    g_mem1021Ok = (getGameVersion() == kGameVer1021) && isCanonicalPtr(g_gameBase);
    g_needFullScan = true;

    char dirBuf[512] = {};
    if (KEROSENE_API_HAS(api, get_data_dir) && api->get_data_dir(c, dirBuf, sizeof(dirBuf)) == KEROSENE_OK) {
        g_dataDir = utf8ToWide(dirBuf);
    }
    if (g_blipsOk) cleanupLeftoverBlips();
    if (!loadPois()) return KEROSENE_BAD_ARG;

    if (KEROSENE_API_HAS(api, subscribe)) {
        api->subscribe(c, KEROSENE_EVENT_EFFECTS_OFF, onEffectsOff, nullptr);
    }

    startPauseHoverOverlay();
    api->register_tick(c, onTick, nullptr);
    logMsg(KEROSENE_LOG_INFO,
           "v4.3.2-no-cards init ok: vehicleMode=%d muralAliases=3 stockExclusions=1 blips=%d load=%d screen=%d col=%d disc=%d bag=%d mem1021=%d points=%zu keys=%zu zeroMenu=1 wideZoom=1",
           VehiclePolicy::mode, g_blipsOk ? 1 : 0, g_saveLoadOk ? 1 : 0, g_loadingScreenOk ? 1 : 0, g_collectableOk ? 1 : 0,
           g_discoverOk ? 1 : 0, g_bagSupported ? 1 : 0, g_mem1021Ok ? 1 : 0, g_pois.size(), g_groups.size());
    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    stopPauseHoverOverlay();
    clearAllBlips();
    g_api = nullptr;
}

}  // extern "C"

BOOL APIENTRY DllMain(HMODULE, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_DETACH) {
        if (g_pauseOverlay.stopEv) SetEvent(g_pauseOverlay.stopEv);
        g_api = nullptr;
    }
    return TRUE;
}
