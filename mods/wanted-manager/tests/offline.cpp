// 构建时在隔离目录里装入真实 ASI。模拟宿主仅收集回调和原生调用，不连接游戏。
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#ifdef TEST_RUNNER
extern "C" __declspec(dllimport) int run_checks();
int main() { return run_checks(); }
#else
#include <kerosene_addon.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <map>
#include <vector>
#include <cmath>
#include <stdexcept>
#include "wanted_keys.h"

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#expr); std::exit(2); } } while (0)
#define EXPORT extern "C" __declspec(dllexport)
namespace {
using U = uint64_t;
struct FakeScene {
    int stars = 3, cap = 5, health = 48, maxHp = 130;
    bool playing = true, loading = false, cam = true, dead = false, exists = true;
    bool switching = false, online = false, faded = false, teleport = false, locked = false;
    U player = 42, missing = 0;
    int queries = 0, clears = 0, on = 0, off = 0, heal = 0, vitals = 0;
    U lastOn = 0, lastOff = 0;
} f;
U id, args[16], data[16];
int argcells;
struct Row {
    KeroMenu menu = 0;
    std::string label;
    KeroActionFn action = nullptr;
    KeroToggleFn toggle = nullptr;
    KeroIntFn list = nullptr;
    KeroTextFn text = nullptr;
    KeroMenu target = 0;
    int value = 0;
    bool saved = false;
};
struct Host {
    std::map<KeroMenu,std::string> menus;
    std::vector<Row> rows;
    std::map<uint32_t,KeroEventFn> events;
    KeroTickFn tick = nullptr;
    std::string note;
    unsigned rejectEvent = 0;
    bool noMenus = false, noTick = false;
} h;
KeroseneAddonInfoFn info;
KeroseneAddonInitFn init;
KeroseneAddonShutdownFn shutdownPlugin;
KeroseneApiV1 api{};
int checks = 0;
void passed(const char* what) { ++checks; std::printf("PASS %02d  %s\n", checks, what); }
Row& row(const char* label, KeroMenu menu = 1) {
    for (auto& r : h.rows) if (r.menu == menu && r.label == label) return r;
    throw std::runtime_error(std::string("Missing row: ") + label);
}
KeroItem add(KeroMenu m,const char* label, const char* desc) {
    CHECK(h.menus.count(m) && std::strlen(label) < KEROSENE_MAX_LABEL && std::strlen(desc) < KEROSENE_MAX_DESCRIPTION);
    Row r; r.menu = m; r.label = label;
    h.rows.push_back(r);
    return static_cast<KeroItem>(h.rows.size());
}
void act(const char* label, KeroMenu menu = 1) {
    const auto cb = row(label, menu).action; CHECK(cb); cb(nullptr);
}
void toggle(const char* label, int n) {
    auto& r = row(label); CHECK(r.toggle); r.value = n; r.toggle(nullptr, n);
}
std::string read(const char* label) {
    char out[128]{};
    const auto cb = row(label).text; CHECK(cb); cb(nullptr, out, sizeof(out));
    return out;
}
void emit(unsigned event) {
    KeroEventV1 e{}; e.size = sizeof(e); e.type = event;
    CHECK(h.events.count(event)); h.events.at(event)(nullptr,&e);
}
void frame() { CHECK(h.tick); h.tick(nullptr, 1.0 / 60.0); }
void fresh() {
    shutdownPlugin(); f = {}; h = {};
    CHECK(init(&api) == KEROSENE_OK);
}
void host() {
    api.size = sizeof api;
    api.abi_major = 1; api.abi_minor = 1; api.game_build = 1794606036;
    api.context = &h;
    api.notify = [](void*,const char* s) { h.note = s; };
    api.log = [](void*,int,const char*) {};
    api.menu_create = [](void*,const char* title) -> KeroMenu {
        if (h.noMenus) return 0;
        const auto n = static_cast<KeroMenu>(h.menus.size()+1); h.menus[n] = title; return n;
    };
    api.add_action = [](void*,KeroMenu m,const char* l,const char* d,KeroActionFn fn,void*) {
        auto i = add(m,l,d); h.rows.back().action=fn; return i;
    };
    api.add_toggle = [](void*,KeroMenu m,const char* l,const char* d,int v,KeroToggleFn fn,void*) {
        auto i = add(m,l,d); h.rows.back().toggle=fn; h.rows.back().value=v; return i;
    };
    api.add_info = [](void*,KeroMenu m,const char* l,const char* d,KeroTextFn fn,void*) {
        auto i = add(m,l,d); h.rows.back().text=fn; return i;
    };
    api.add_header = [](void*,KeroMenu m,const char* l) { return add(m,l,""); };
    api.add_list = [](void*,KeroMenu m,const char* l,const char* d,const char* const* options,
                       uint32_t n,int v,KeroIntFn fn,void*) {
        CHECK(n==3 && options && options[0] && options[1] && options[2]);
        auto i = add(m,l,d); h.rows.back().list=fn; h.rows.back().value=v; return i;
    };
    api.add_link = [](void*,KeroMenu m,const char* l,const char* d,KeroMenu to) {
        CHECK(h.menus.count(to)); auto i = add(m,l,d); h.rows.back().target=to; return i;
    };
    api.item_set_saved = [](void*,KeroItem i,int n) -> int {
        CHECK(i && n == 1); h.rows.at(i-1).saved = true; return 0;
    };
    api.item_set_toggle = [](void*,KeroItem i,int n) -> int {
        auto& r = h.rows.at(i-1); CHECK(r.toggle && !r.saved); r.value = n; return 0;
    };
    api.subscribe = [](void*,uint32_t type,KeroEventFn fn,void*) -> int {
        if (h.rejectEvent == type) return 0;
        h.events[type]=fn; return static_cast<int>(h.events.size());
    };
    api.register_tick = [](void*,KeroTickFn fn,void*) -> int {
        if (h.noTick) return KEROSENE_LIMIT;
        h.tick=fn; return KEROSENE_OK;
    };
    api.get_state = [](void*) -> uint32_t { return KEROSENE_STATE_MENU_OPEN; };
}
} // namespace

EXPORT BOOL nativeExists(U handle) { return handle != f.missing; }
EXPORT void nativeInit(U hash) { id = hash; argcells = 0; std::memset(data,0,sizeof data); }
EXPORT void nativePush64(U cell) { CHECK(argcells < 16); args[argcells++] = cell; }
EXPORT U* nativeCall() {
    ++f.queries;
    switch (id) {
        case 0x9616ACA1D6EF9966ull: data[0] = f.online; break;
        case 0x6F9A64F38E2B40A7ull: data[0] = f.loading; break;
        case 0xAD6886E212DF34E0ull: data[0] = f.switching; break;
        case 0x0430B50DC8065BD9ull: data[0] = !f.faded; break;
        case 0xB7CB1BED799F158Eull: data[0] = f.cam; break;
        case 0x787C014AF7A11514ull: data[0] = f.teleport; break;
        case 0x26A8372BB81C7A4Full: data[0] = 0; break;
        case 0x93551A734004CA67ull: data[0] = f.playing; break;
        case 0x6471F11FF69D8A77ull: data[0] = f.player; data[1] = 7; break;
        case 0xD1F0E9882BD42914ull: data[0] = f.exists; break;
        case 0x18AFB44582A4E077ull: data[0] = f.dead; break;
        case 0x1D4867B52FB3052Eull: data[0] = f.cap; break;
        case 0xF6740262543ACD06ull: data[0] = f.stars; break;
        case 0x6D738559B1B46693ull:
            CHECK(argcells == 2 && args[0] == f.player && args[1] == 7 && !f.online);
            ++f.clears; if (!f.locked) f.stars = 0; break;
        case 0x3CDC5451252F7504ull:
            CHECK(argcells == 3 && args[1] == 7 && !f.online);
            if (args[2]) { ++f.on; f.lastOn = args[0]; }
            else { ++f.off; f.lastOff = args[0]; }
            break;
        case 0x92E8F3C3EA28A89Full: data[0] = f.maxHp; break;
        case 0x742054EA53D89812ull:
            CHECK(argcells == 7 && args[0] == f.player && !f.online);
            f.health = int(args[2]); ++f.heal; break;
        case 0x9B2B5774602469A3ull: {
            const float mx = args[2] == 4 ? NAN : 89.0f;
            std::memcpy(data,&mx,sizeof mx); break;
        }
        case 0xC3357AF4A6E5DEC9ull: CHECK(args[3] != 4); ++f.vitals; break;
        default: std::fprintf(stderr,"Unexpected native id %llx\n",id); std::abort();
    }
    return data;
}

namespace {
void contract() {
    KeroseneAddonInfoV1 meta{};
    CHECK(info(nullptr) == KEROSENE_BAD_ARG && info(&meta) == KEROSENE_BAD_ARG);
    meta.size = sizeof meta; CHECK(info(&meta) == KEROSENE_OK);
    CHECK(std::string(meta.id) == "wuruoye.wanted-manager" && std::string(meta.name) == "通缉管理" &&
          std::string(meta.version) == "1.0.1" && meta.abi_minor == 1 && meta.abi_major == 1);
    passed("Metadata, bounded info and unique id");
    KeroseneApiV1 bad = api;
    bad.size = 8; CHECK(init(&bad) == KEROSENE_UNSUPPORTED_ABI);
    bad=api; bad.abi_minor=0; CHECK(init(&bad) == KEROSENE_UNSUPPORTED_ABI);
    bad=api; bad.item_set_toggle=nullptr; CHECK(init(&bad) == KEROSENE_UNSUPPORTED_ABI);
    bad=api; bad.game_build=0; CHECK(init(&bad) == KEROSENE_ERROR);
    f.missing=0x6D738559B1B46693ull; CHECK(init(&api)==KEROSENE_ERROR); f.missing=0;
    CHECK(!h.tick && !f.queries);
    passed("Unknown build, unavailable native, ABI 1.0 and truncated API fail closed");
    h.noMenus=true; CHECK(init(&api)==KEROSENE_ERROR); h={};
    h.rejectEvent=KEROSENE_EVENT_EFFECTS_OFF; CHECK(init(&api)==KEROSENE_ERROR); h={};
    h.noTick=true; CHECK(init(&api)==KEROSENE_ERROR); h={};
    passed("Host menu, subscription and tick registration limits reject initialization");
    fresh();
    CHECK(init(&api) == KEROSENE_DUPLICATE_ID);
    CHECK(h.menus.size()==2 && h.menus[1]=="通缉管理" && h.rows.front().label=="一键清星");
    CHECK(row("按键与补给").target == 2 && h.menus[2]=="按键与补给");
    CHECK(h.rows.size()==14);
    int saved = 0;
    for (const auto& r : h.rows) {
        if (r.saved) { CHECK(r.list); ++saved; }
        if (r.toggle) CHECK(!r.saved && !r.value);
    }
    CHECK(saved==3 && row("一键清星",2).value==0);
    passed("Kerosene menus, first action, settings link; only three preference lists persist");
    for (int i=0;i<100000;++i) frame();
    CHECK(f.queries==0 && f.clears==0 && !f.on && !f.off && !f.heal);
    CHECK(read("当前通缉")=="3 / 5 星");
    passed("100000 idle ticks, zero native reads and writes; status read on demand");
}
void scenario() {
    fresh(); f.cap=6; f.stars=6;
    act("一键清星"); CHECK(f.clears==1 && read("执行状态")=="正在清星");
    frame(); CHECK(f.cap==6 && read("执行状态")=="已确认零星");
    act("一键清星"); CHECK(f.clears==1 && h.note=="当前没有通缉");
    passed("One-click clear verifies next read, preserves six-star cap, skips zero");
    fresh(); f.locked=true;
    act("一键清星"); act("一键清星");
    CHECK(f.clears==1);
    for (int i=0;i<4;++i) { Sleep(460); frame(); }
    CHECK(f.clears<=3 && h.note.find("已停止")!=std::string::npos);
    const int old=f.clears;
    frame(); CHECK(f.clears==old);
    passed("Reentry and non-decreasing stars stop retries instead of overriding the game indefinitely");
    fresh(); toggle("自动清星",1); frame();
    for (int j=0;j<3;++j) {
        Sleep(130); frame(); f.stars=3; Sleep(360); frame();
    }
    CHECK(!row("自动清星").value && f.clears==3 && h.note=="反复涨星，已停止");
    passed("Repeated star refill after zero ends automation within the burst limit");
    fresh(); toggle("警察无视",1); frame();
    CHECK(f.on==1); f.online=true; Sleep(120); frame(); CHECK(f.on==1 && !f.off && !row("警察无视").value);
    passed("No duplicate first tick, no cross-session ignore write");
    for (int j=0;j<11;++j) {
        fresh();
        switch (j) {
            case 0: f.online=true; break;
            case 1: f.loading=true; break;
            case 2: f.switching=true; break;
            case 3: f.faded=true; break;
            case 4: f.cam=false; break;
            case 5: f.teleport=true; break;
            case 6: f.playing=false; break;
            case 7: f.dead=true; break;
            case 8: f.exists=false; break;
            case 9: f.cap=0; break;
            case 10: f.stars=7; break;
        }
        act("一键清星"); toggle("警察无视",1); toggle("自动清星",1); act("恢复生命与体征",2); frame();
        CHECK(!f.on && !f.clears && !f.heal && !row("警察无视").value && !row("自动清星").value);
    }
    passed("11 guard cases including network script, loads, fades, switches, invalid actor and cap");
    fresh();
    toggle("警察无视",1); f.player=99; frame();
    CHECK(f.lastOn==42 && f.off==0 && !row("警察无视").value && read("执行状态").find("无视未核实")!=std::string::npos);
    fresh();
    toggle("警察无视",1); f.exists=false; frame(); CHECK(f.off==0 && !row("警察无视").value);
    passed("Changed or invalid owner never transfers effect to a new actor");
    fresh();
    toggle("自动清星",1); f.cap=6; frame(); CHECK(!f.clears && !row("自动清星").value);
    fresh();
    toggle("自动清星",1); f.loading=true; frame(); f.loading=false; frame(); CHECK(!f.clears && !row("自动清星").value);
    passed("Cap change or loading cancels an active request without resuming");
    for (unsigned type : {KEROSENE_EVENT_EFFECTS_OFF, KEROSENE_EVENT_PLAYER_MODEL_CHANGED, KEROSENE_EVENT_TELEPORTED}) {
        fresh(); toggle("警察无视",1); toggle("自动清星",1);
        emit(type); emit(type); frame();
        CHECK(f.off==1 && !f.clears && !row("警察无视").value && !row("自动清星").value);
    }
    passed("Effects-off, model change and teleport release once and reset both switches");
    fresh(); toggle("警察无视",1); toggle("自动清星",1); frame();
    CHECK(f.clears==1 && f.on>0);
    toggle("自动清星",0); CHECK(row("警察无视").value && !row("自动清星").value);
    act("停止辅助"); act("停止辅助"); CHECK(f.off==1);
    fresh(); toggle("警察无视",1); shutdownPlugin(); shutdownPlugin(); CHECK(f.off==1);
    api.init_reason=KEROSENE_INIT_REENABLED;
    fresh(); CHECK(!row("警察无视").value && !row("自动清星").value);
    passed("Independent switches, explicit stop, duplicate shutdown and re-enable reset");
    fresh(); f.maxHp=0; act("恢复生命与体征",2); CHECK(!f.heal);
    f.maxHp=130; act("恢复生命与体征",2); frame();
    CHECK(f.health==130 && f.heal==1 && f.vitals==5);
    passed("Manual refill only; rejects invalid health and skips NaN vital");
    using wanted::Keys; using wanted::Command;
    Keys keys;
    CHECK(keys.sample(true,true,true,false)==Command::Stop);
    CHECK(keys.sample(true,false,false,false)==Command::None);
    CHECK(keys.sample(true,true,true,true)==Command::Stop);
    CHECK(keys.sample(true,true,true,true)==Command::None);
    CHECK(keys.sample(false,true,false,false)==Command::None);
    CHECK(keys.sample(true,true,false,true)==Command::None);
    CHECK(keys.sample(true,false,false,false)==Command::None);
    CHECK(keys.sample(true,true,false,true)==Command::Clear);
    CHECK(keys.sample(true,true,false,true)==Command::None);
    passed("Hotkey edge detection, held chords, focus re-entry and stop priority (pure input test)");
    fresh();
    row("持续时间").list(nullptr,1); toggle("自动清星",1);
    CHECK(read("执行状态")=="剩余 2:00");
    row("持续时间").list(nullptr,0); CHECK(read("执行状态")=="剩余 2:00");
    act("停止辅助"); toggle("警察无视",1); toggle("自动清星",1);
    CHECK(read("执行状态")=="剩余 0:30");
    passed("Preference change applies to next session only");
    const auto deadline=GetTickCount64()+30050;
    f.stars=0;
    while(GetTickCount64()<deadline){ Sleep(210); frame(); }
    CHECK(f.off==1 && !f.clears && !row("警察无视").value && !row("自动清星").value);
    CHECK(read("执行状态").find("到时")!=std::string::npos);
    passed("30 s wall-clock timeout with continuous frames and no global changes");
}
void regressions() {
    using wanted::Keys; using wanted::Command;
    Keys k;
    CHECK(k.sample(true,false,false,false)==Command::None);
    CHECK(k.sample(true,false,true,false)==Command::None);
    CHECK(k.sample(true,true,true,false)==Command::Stop);
    CHECK(k.sample(true,true,true,false)==Command::None);
    CHECK(k.sample(false,true,true,false)==Command::None);
    CHECK(k.sample(true,true,true,true,false)==Command::Stop);
    CHECK(k.sample(true,true,false,true)==Command::None);
    CHECK(k.sample(true,false,false,false)==Command::None);
    CHECK(k.sample(true,true,false,true,false)==Command::None);
    CHECK(k.sample(true,true,false,true)==Command::None);
    CHECK(k.sample(true,true,false,false)==Command::None);
    CHECK(k.sample(true,true,false,true)==Command::Clear);
    CHECK(k.sample(true,true,true,false)==Command::Stop);
    passed("Stop works with End first, lost edge or menu open; no held-key clear after focus/menu changes");

    fresh(); f.stars=0;
    toggle("自动清星",1); toggle("警察无视",1); frame();
    const int before=f.on;
    f.loading=true; Sleep(2000); f.loading=false; f.stars=3;
    // Kerosene can invoke action and toggle callbacks before its first tick on return.
    act("一键清星"); act("恢复生命与体征",2); toggle("自动清星",1); toggle("警察无视",1); frame();
    CHECK(f.on==before && !f.off && !f.clears && !f.heal && !f.vitals);
    CHECK(!row("自动清星").value && !row("警察无视").value);
    CHECK(read("执行状态").find("已暂停")!=std::string::npos);
    act("一键清星"); toggle("自动清星",1); frame(); frame(); Sleep(480); frame();
    CHECK(f.on==before && f.off==1 && f.lastOff==42 && !f.clears && f.stars==3);
    CHECK(read("执行状态").find("已请求解除无视")!=std::string::npos);
    passed("Same-handle 2 s callback gap: no first-frame writes, one conditional release only, no auto-resume");

    for(int i=0;i<5;++i) {
        fresh(); f.stars=0; toggle("警察无视",1); toggle("自动清星",1); frame();
        const auto start=f.on;
        Sleep(1060); f.stars=3; frame();
        switch(i) {
            case 0: f.player=99; break;
            case 1: f.loading=true; break;
            case 2: f.online=true; break;
            case 3: emit(KEROSENE_EVENT_TELEPORTED); break;
            case 4: f.cap=6; break;
        }
        frame(); f.player=42;f.loading=false;f.online=false;f.cap=5;frame();
        CHECK(!f.off && f.on==start && !f.clears && !row("自动清星").value && !row("警察无视").value);
        CHECK(read("执行状态").find("无视未核实")!=std::string::npos);
    }
    passed("Between-frame actor, load, network, teleport or cap changes abandon pending release permanently");

    fresh();
    toggle("自动清星",1); toggle("警察无视",1); frame();
    for(int i=0;i<6;++i) {
        Sleep(130); frame(); Sleep(480); frame(); Sleep(490); f.stars=3; frame();
    }
    CHECK(f.clears==5 && f.stars==3 && f.off==1 && h.note=="累计达限，已停止");
    CHECK(!row("自动清星").value && !row("警察无视").value);
    const int calls=f.queries; for(int i=0;i<2000;++i) frame();
    CHECK(calls==f.queries && f.clears==5);
    passed("1.1 s star refill loop stops at five clears, leaves stars intact and never self-restarts");

    fresh(); f.stars=6; f.cap=6; f.locked=true;
    toggle("警察无视",1); act("一键清星");
    for(int i=0;i<4;++i) {Sleep(480); --f.stars; frame();}
    CHECK(!row("警察无视").value && f.off==1 && f.stars==2 && h.note=="未清零，已停止");
    CHECK(f.cap==6 && f.clears==4);
    passed("Declining but nonzero stars hit the 1.8 s one-shot deadline and release companion effects");
}
template<class Fn> Fn load(HMODULE m,const char* s) {
    FARPROC p = GetProcAddress(m,s); CHECK(p); Fn fptr{}; static_assert(sizeof(fptr)==sizeof(p));
    std::memcpy(&fptr,&p,sizeof p); return fptr;
}
} // namespace
EXPORT int run_checks() {
    try {
        wchar_t path[MAX_PATH]{};
        CHECK(GetFullPathNameW(L"WantedManager.asi",MAX_PATH,path,nullptr) < MAX_PATH);
        const auto lib=LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        CHECK(lib);
        info=load<KeroseneAddonInfoFn>(lib,"kerosene_addon_info");
        init=load<KeroseneAddonInitFn>(lib,"kerosene_addon_init");
        shutdownPlugin=load<KeroseneAddonShutdownFn>(lib,"kerosene_addon_shutdown");
        host(); contract(); regressions(); scenario(); shutdownPlugin(); CHECK(FreeLibrary(lib));
        std::printf("PASS %d groups. No installed game or host loaded.\n",checks);
        return 0;
    } catch (const std::exception& e) { std::fprintf(stderr,"FAIL %s\n",e.what()); return 1; }
}
#endif
