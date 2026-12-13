// 通缉管理 · Kerosene 扩展。只在宿主 UI 纤程调用游戏接口，不注册额外脚本或控制器。
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <kerosene_addon.h>
#include <natives.h>
#include "wanted_keys.h"

namespace wanted {
constexpr char kId[] = "wuruoye.wanted-manager";
constexpr char kTitle[] = "通缉管理";
constexpr char kVersion[] = "1.0.1";
constexpr uint32_t kStoryBuild = 1794606036u;
constexpr uint64_t kPollMs = 450, kClearWindowMs = 1800, kSceneMs = 100;
constexpr uint64_t kGapMs = 1000;
constexpr int kRetryLimit = 3, kAutoLimit = 5;
constexpr uint64_t kDurations[] = {30000, 120000, 300000};
constexpr const char* kDurationLabels[] = {"30 秒", "2 分钟", "5 分钟"};
constexpr int kExitKeys[] = {VK_END, VK_NEXT, 0};
constexpr int kResetKeys[] = {0, VK_HOME, VK_PRIOR};
constexpr const char* kExitLabels[] = {"End", "PgDn", "关闭"};
constexpr const char* kResetLabels[] = {"关闭", "Home", "PgUp"};

struct Scene {
    Ped ped{};
    int stars = -1;
    int cap = -1;
    const char* blocked = nullptr;
};
struct Session {
    Ped owner{};
    int cap = -1;
    bool automatic = false, ignore = false;
    uint64_t expires = 0, checkAt = 0, pulseAt = 0;
    uint64_t clearUntil = 0;
    int lastStars = -1, repeats = 0;
    int burstCount = 0, autoClears = 0;
    uint64_t burstStart = 0;
    bool active() const { return automatic || ignore || clearUntil != 0; }
};
struct State {
    const KeroseneApiV1* api = nullptr;
    void* ctx = nullptr;
    KeroItem autoRow = 0, ignoreRow = 0;
    int duration = 0, stopKey = 0, clearKey = 0;
    bool ready = false;
    Keys keys;
    Session s;
    uint64_t lastTick = 0;
    Ped releaseOwner{};
    int releaseCap = -1;
    const char* status = "已关闭";
    const char* ignoreNote = "";
} g;

void tell(const char* msg, int level = KEROSENE_LOG_INFO) {
    g.status = msg;
    g.api->log(g.ctx, level, msg);
    g.api->notify(g.ctx, msg);
}

// SDK 无可靠的任务标记。限定已知版本，检查角色和常规游玩镜头，不能据此证明任务未运行。
// 源自 ViceHook 0.3.2 SDK 的接口清单；缺少任何必需接口都不执行游戏更改。
bool bindingsReady() {
    constexpr uint64_t ids[] = {
        0x9616ACA1D6EF9966ull, 0x6F9A64F38E2B40A7ull, 0xAD6886E212DF34E0ull,
        0x0430B50DC8065BD9ull, 0xB7CB1BED799F158Eull, 0x787C014AF7A11514ull,
        0x26A8372BB81C7A4Full, 0x93551A734004CA67ull, 0x6471F11FF69D8A77ull,
        0xD1F0E9882BD42914ull, 0x18AFB44582A4E077ull, 0x1D4867B52FB3052Eull,
        0xF6740262543ACD06ull, 0x6D738559B1B46693ull, 0x3CDC5451252F7504ull
    };
    for (uint64_t id : ids) if (!nativeExists(id)) return false;
    return true;
}
bool inTransition() {
    return DLC::GET_IS_LOADING_SCREEN_ACTIVE() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS() ||
           PLAYER::IS_PLAYER_TELEPORT_ACTIVE() || !CAM::IS_SCREEN_FADED_IN() ||
           !CAM::IS_GAMEPLAY_CAM_RENDERING();
}
Scene readScene() {
    Scene v{};
    if (!g.ready) { v.blocked = "接口未就绪"; return v; }
    if (NETWORK::NETWORK_GET_THIS_SCRIPT_IS_NETWORK_SCRIPT()) { v.blocked = "仅限离线"; return v; }
    if (inTransition()) { v.blocked = "等待自由探索"; return v; }
    const int index = PLAYER::GET_PLAYER_INDEX();
    if (index < 0 || !PLAYER::IS_PLAYER_PLAYING(index)) { v.blocked = "角色未就绪"; return v; }
    v.ped = PLAYER::PLAYER_PED_ID();
    if (!v.ped.valid() || !ENTITY::DOES_ENTITY_EXIST(v.ped) || ENTITY::IS_ENTITY_DEAD(v.ped)) {
        v.blocked = "角色未就绪";
        return v;
    }
    v.cap = PLAYER::GET_MAX_WANTED_LEVEL();
    v.stars = PLAYER::GET_PLAYER_WANTED_LEVEL(v.ped);
    if (v.cap != 5 && v.cap != 6) v.blocked = "上限受控";
    else if (v.stars < 0 || v.stars > v.cap) v.blocked = "星级异常";
    return v;
}
void syncToggles() {
    g.api->item_set_toggle(g.ctx, g.autoRow, int(g.s.automatic));
    g.api->item_set_toggle(g.ctx, g.ignoreRow, int(g.s.ignore));
}
bool missedTicks(uint64_t now) {
    return now - g.lastTick >= kGapMs;
}
bool originalActor(const Ped& p, int cap) {
    const Scene v = readScene();
    return p.valid() && !v.blocked && v.ped == p && v.cap == cap;
}
void uncertainRelease() {
    g.ignoreNote = " · 无视未核实";
    g.api->log(g.ctx, KEROSENE_LOG_WARNING, "未确认原角色状态，未尝试解除无视");
}
void releaseRequest(const Ped& p) {
    PLAYER::SET_POLICE_IGNORE_PLAYER(p, FALSE);
    g.ignoreNote = " · 已请求解除无视"; // 接口没有实际状态读回
}
void releaseIgnore() {
    if (!g.s.ignore) return;
    g.s.ignore = false;
    if (missedTicks(GetTickCount64()) || !originalActor(g.s.owner, g.s.cap)) {
        uncertainRelease();
        return;
    }
    releaseRequest(g.s.owner);
}
// 宿主可能整个读档期间不回调。不能把返回后的同一数字句柄视作连续游玩。
void pauseAfterGap() {
    g.keys = {};
    if (g.releaseOwner.valid()) {
        g.releaseOwner = {};
        uncertainRelease();
    }
    if (!g.s.active()) return;
    if (g.s.ignore) {
        if (originalActor(g.s.owner, g.s.cap)) {
            g.releaseOwner = g.s.owner;
            g.releaseCap = g.s.cap;
            g.ignoreNote = " · 待核角色";
        } else uncertainRelease();
    }
    g.s = {};
    syncToggles();
    tell("回调中断，已暂停", KEROSENE_LOG_WARNING);
}
// 下一帧还须能读到原角色和上限，只允许撤回本次请求；不补发、不重试、不恢复开关。
void settleAfterGap() {
    const auto owner = g.releaseOwner;
    g.releaseOwner = {};
    if (originalActor(owner, g.releaseCap)) releaseRequest(owner);
    else uncertainRelease();
}
bool controlsReady() {
    if (!missedTicks(GetTickCount64()) && !g.releaseOwner.valid()) return true;
    syncToggles();
    return false;
}
void stop(const char* reason, bool quiet = false) {
    const bool wasActive = g.s.active();
    releaseIgnore();
    g.s = {};
    if (quiet) return;
    syncToggles();
    if (wasActive) tell(reason);
    else g.status = reason;
}
void stopButton(void*) { stop("辅助已关闭"); }

bool acceptable(const Scene& v, uint64_t now) {
    const auto& s = g.s;
    if (v.blocked) {
        if (s.active()) stop(v.blocked);
        else { syncToggles(); tell(v.blocked, KEROSENE_LOG_WARNING); }
        return false;
    }
    if (!s.active()) return true;
    if (s.owner != v.ped || s.cap != v.cap) { stop("角色或上限已变"); return false; }
    if (s.expires && now >= s.expires) { stop("辅助已到时"); return false; }
    return true;
}
void bind(const Scene& v) {
    g.s.owner = v.ped;
    g.s.cap = v.cap;
}
// 3 秒内的密集补星由突发保护处理，慢速补星另有共用倒计时内的累计上限。
bool requestClear(const Ped& p) {
    if (g.s.automatic) {
        if (g.s.autoClears >= kAutoLimit) { stop("累计达限，已停止"); return false; }
        ++g.s.autoClears;
    }
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
    return true;
}
void clearOnce(void*) {
    if (!controlsReady()) return;
    const uint64_t now = GetTickCount64();
    const Scene v = readScene();
    if (!acceptable(v, now)) return;
    if (v.stars == 0) { tell("当前没有通缉"); return; }
    if (g.s.clearUntil) return;
    bind(v);
    g.s.clearUntil = now + kClearWindowMs;
    g.s.lastStars = v.stars;
    g.s.repeats = 0;
    g.s.pulseAt = now + kPollMs;
    if (!requestClear(v.ped)) return;
    g.status = "正在清星";
    g.api->log(g.ctx, KEROSENE_LOG_INFO, "清星请求已发出，等待读回");
}

// 不修改全局上限。回读为零即结束一次操作；若剧情/其他插件不断补回星级，尽早让出控制。
void updateStars(const Scene& v, uint64_t now) {
    auto& s = g.s;
    if (!s.automatic && !s.clearUntil) return;
    if (!v.stars) {
        if (s.clearUntil) tell("已确认零星");
        s.clearUntil = 0;
        s.lastStars = -1;
        s.repeats = 0;
        return;
    }
    if (s.clearUntil && now >= s.clearUntil) { stop("未清零，已停止"); return; }
    if (now < s.pulseAt) return;
    if (s.lastStars >= 0 && v.stars >= s.lastStars) ++s.repeats;
    else s.repeats = 0;
    if (s.repeats >= kRetryLimit) { stop("星级受控，已停止"); return; }
    // 某些脚本会在清零后立即补星。即使每次都读到过零，也不能一直与脚本争用。
    if (!s.burstCount || now - s.burstStart >= 3000) { s.burstStart = now; s.burstCount = 0; }
    if (++s.burstCount > kRetryLimit) { stop("反复涨星，已停止"); return; }
    s.lastStars = v.stars;
    requestClear(v.ped);
}

void effect(bool automatic, bool enable) {
    if (!controlsReady()) return;
    auto& s = g.s;
    if (!enable) {
        if (automatic) {
            s.automatic = false;
            s.clearUntil = 0;
            s.lastStars = -1;
            s.repeats = 0;
        } else releaseIgnore();
        if (!s.automatic && !s.ignore) s.expires = 0;
        if (!s.active()) stop("辅助已关闭");
        else syncToggles();
        return;
    }
    const auto now = GetTickCount64();
    const Scene v = readScene();
    if (!acceptable(v, now)) return;
    bind(v);
    if (!s.expires) s.expires = now + kDurations[g.duration];
    if (automatic) {
        s.automatic = true;
        if (!s.clearUntil) s.pulseAt = now;
        tell("自动清星已开启");
    } else {
        s.ignore = true;
        g.ignoreNote = "";
        if (!s.automatic && !s.clearUntil) s.pulseAt = now + kPollMs;
        PLAYER::SET_POLICE_IGNORE_PLAYER(v.ped, TRUE);
        tell("已请求警察无视");
    }
    syncToggles();
}
void onAuto(void*, int32_t on) { effect(true, on != 0); }
void onIgnore(void*, int32_t on) { effect(false, on != 0); }
void onDuration(void*, int32_t n) { g.duration = n >= 0 && n < 3 ? n : 0; }
void onExitKey(void*, int32_t n) { g.stopKey = n >= 0 && n < 3 ? n : 2; g.keys = {}; }
void onClearKey(void*, int32_t n) { g.clearKey = n >= 0 && n < 3 ? n : 0; g.keys = {}; }

// 沿用原来的手动补给，仅放次级页面；不复活、不持续恢复、不写档。
void refill(void*) {
    if (!controlsReady()) return;
    const Scene v = readScene();
    if (!acceptable(v, GetTickCount64())) return;
    constexpr uint64_t refillIds[] = {0x92E8F3C3EA28A89Full, 0x742054EA53D89812ull,
                                       0x9B2B5774602469A3ull, 0xC3357AF4A6E5DEC9ull};
    for (auto id : refillIds) if (!nativeExists(id)) { tell("补给不可用"); return; }
    const int hp = ENTITY::GET_ENTITY_MAX_HEALTH(v.ped, FALSE);
    if (hp <= 0 || hp > 100000) { tell("生命值异常"); return; }
    ENTITY::SET_ENTITY_HEALTH(v.ped, hp, Entity{}, FALSE, FALSE);
    for (int i = 0; i < 6; ++i) {
        const float maxVital = PED::VI_GET_PED_VITAL_MAX(v.ped, i);
        if (std::isfinite(maxVital) && maxVital > 0.f && maxVital <= 100000.f) {
            PED::VI_SET_PED_VITAL(v.ped, maxVital, i);
        }
    }
    tell("已请求恢复体征");
}

bool held(int vk) { return vk && (GetAsyncKeyState(vk) & 0x8000) != 0; }
Command readKeys() {
    if (!g.s.active() && !g.clearKey) { g.keys = {}; return Command::None; }
    const uint32_t flags = g.api->get_state(g.ctx);
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    if (pid != GetCurrentProcessId()) { g.keys = {}; return Command::None; }
    const bool allowClear = !(flags & (KEROSENE_STATE_MENU_OPEN | KEROSENE_STATE_CLEAN_MODE));
    const bool chord = held(VK_CONTROL) && held(VK_SHIFT) && !held(VK_MENU);
    return g.keys.sample(true, chord, held(kExitKeys[g.stopKey]), held(kResetKeys[g.clearKey]), allowClear);
}

void tick(void*, double) {
    const auto stamp = GetTickCount64();
    const bool gap = missedTicks(stamp);
    g.lastTick = stamp;
    if (gap) { pauseAfterGap(); return; }
    if (g.releaseOwner.valid()) { settleAfterGap(); return; }
    switch (readKeys()) {
        case Command::Stop: stopButton(nullptr); return;
        case Command::Clear: clearOnce(nullptr); return;
        default: break;
    }
    auto& s = g.s;
    if (!s.active()) return;
    const auto now = GetTickCount64();
    if (s.expires && now >= s.expires) { stop("辅助已到时"); return; }
    if (now < s.checkAt && now < s.pulseAt) return;
    s.checkAt = now + kSceneMs;
    const Scene v = readScene();
    if (!acceptable(v, now)) return;
    updateStars(v, now);
    if (!s.active() || now < s.pulseAt) return;
    if (s.ignore) PLAYER::SET_POLICE_IGNORE_PLAYER(s.owner, TRUE);
    s.pulseAt = now + kPollMs;
}
void onReset(void*, const KeroEventV1* e) {
    if (!e || e->size < sizeof(KeroEventV1)) return;
    if (e->type == KEROSENE_EVENT_EFFECTS_OFF || e->type == KEROSENE_EVENT_PLAYER_MODEL_CHANGED ||
        e->type == KEROSENE_EVENT_TELEPORTED) {
        if (g.releaseOwner.valid()) { g.releaseOwner = {}; uncertainRelease(); }
        stop("辅助已关闭");
    }
}
void starText(void*, char* out, uint32_t n) {
    if (!out || !n) return;
    const Scene v = readScene();
    if (v.blocked) std::snprintf(out, n, "%s", v.blocked);
    else std::snprintf(out, n, "%d / %d 星", v.stars, v.cap);
}
void statusText(void*, char* out, uint32_t n) {
    if (!out || !n) return;
    const auto now = GetTickCount64();
    if (!g.s.expires) { std::snprintf(out, n, "%s%s", g.status, g.ignoreNote); return; }
    const unsigned secs = unsigned(g.s.expires > now ? (g.s.expires - now + 999) / 1000 : 0);
    std::snprintf(out, n, "剩余 %u:%02u", secs / 60, secs % 60);
}
bool saved(KeroItem item) {
    return item && g.api->item_set_saved(g.ctx, item, 1) == KEROSENE_OK;
}
bool buildMenus() {
    const auto* a = g.api;
    void* c = g.ctx;
    const KeroMenu home = a->menu_create(c, kTitle);
    const KeroMenu opts = a->menu_create(c, "按键与补给");
    if (!home || !opts) return false;
    if (!a->add_action(c, home, "一键清星", "仅限离线自由探索。清除后检查星级，任务中请勿使用。", clearOnce, nullptr) ||
        !a->add_info(c, home, "当前通缉", "当前星级 / 游戏上限。上限受控时请先检查剧情及其他扩展。", starText, nullptr) ||
        !a->add_info(c, home, "执行状态", "倒计时结束立即停用。单次清星以读回结果为准。", statusText, nullptr) ||
        !a->add_header(c, home, "限时辅助")) return false;
    g.autoRow = a->add_toggle(c, home, "自动清星", "本轮最多清星 5 次；若剧情反复补星将提前停止。任务中请勿开启。", 0, onAuto, nullptr);
    g.ignoreRow = a->add_toggle(c, home, "警察无视", "临时作用于当前角色。不要与玩家菜单中的同名开关同时使用。", 0, onIgnore, nullptr);
    if (!g.autoRow || !g.ignoreRow) return false;
    if (!saved(a->add_list(c, home, "持续时间", "两项辅助共用倒计时。修改时长从下次开启生效。", kDurationLabels, 3, 0, onDuration, nullptr))) return false;
    if (!a->add_action(c, home, "停止辅助", "关闭本页两项辅助和清星重试，不恢复已经清掉的星级。", stopButton, nullptr) ||
        !a->add_link(c, home, "按键与补给", "设置快捷键，或手动恢复当前角色的生命和体征。", opts)) return false;
    if (!a->add_header(c, opts, "组合键  Ctrl + Shift") ||
        !saved(a->add_list(c, opts, "停止辅助", "游戏前台按 Ctrl + Shift 和所选按键停止辅助，菜单内也可用。", kExitLabels, 3, 0, onExitKey, nullptr)) ||
        !saved(a->add_list(c, opts, "一键清星", "关闭菜单后，按 Ctrl + Shift 和所选按键清星。默认关闭。", kResetLabels, 3, 0, onClearKey, nullptr)) ||
        !a->add_header(c, opts, "单次补给") ||
        !a->add_action(c, opts, "恢复生命与体征", "仅当前角色，立即执行一次，不提供持续恢复。", refill, nullptr)) return false;
    return true;
}
bool validApi(const KeroseneApiV1* a) {
    return a && KEROSENE_API_HAS(a, item_set_saved) && a->abi_major == 1 && a->abi_minor >= 1 &&
           a->register_tick && a->menu_create && a->add_action && a->add_info && a->add_header &&
           a->add_toggle && a->add_list && a->add_link && a->subscribe && a->item_set_toggle &&
           a->notify && a->log && a->get_state && a->item_set_saved;
}
} // namespace wanted

extern "C" KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    if (!out || out->size < sizeof(*out)) return KEROSENE_BAD_ARG;
    *out = {};
    out->size = sizeof(*out);
    out->abi_major = 1;
    out->abi_minor = 1;
    std::snprintf(out->id, sizeof out->id, "%s", wanted::kId);
    std::snprintf(out->name, sizeof out->name, "%s", wanted::kTitle);
    std::snprintf(out->version, sizeof out->version, "%s", wanted::kVersion);
    return KEROSENE_OK;
}
extern "C" KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    using namespace wanted;
    if (!validApi(api)) return KEROSENE_UNSUPPORTED_ABI;
    if (g.api) return KEROSENE_DUPLICATE_ID;
    if (api->game_build != kStoryBuild || !bindingsReady()) {
        api->log(api->context, KEROSENE_LOG_ERROR, "版本或接口不匹配，通缉管理未启动");
        return KEROSENE_ERROR;
    }
    g = {};
    g.api = api;
    g.ctx = api->context;
    const bool registered = buildMenus() &&
        api->subscribe(g.ctx, KEROSENE_EVENT_EFFECTS_OFF, onReset, nullptr) > 0 &&
        api->subscribe(g.ctx, KEROSENE_EVENT_PLAYER_MODEL_CHANGED, onReset, nullptr) > 0 &&
        api->subscribe(g.ctx, KEROSENE_EVENT_TELEPORTED, onReset, nullptr) > 0 &&
        api->register_tick(g.ctx, tick, nullptr) == KEROSENE_OK;
    if (!registered) {
        api->log(g.ctx, KEROSENE_LOG_ERROR, "菜单或回调注册失败，通缉管理未启动");
        g = {};
        return KEROSENE_ERROR;
    }
    g.lastTick = GetTickCount64();
    g.ready = true;
    api->log(g.ctx, KEROSENE_LOG_INFO, "通缉管理 1.0.1 就绪 · 辅助默认关闭");
    return KEROSENE_OK;
}
extern "C" KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown() {
    using namespace wanted;
    if (g.ready) stop("扩展关闭", true);
    g = {};
}
