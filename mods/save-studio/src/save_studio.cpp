// 存档管理 3.0.0 • 单机现场快照。无自动存档调用、无角色写入、无地图句柄。
#include "snapshot_store.h"
#include "kerosene_addon.h"
#include "natives.h"
#include <cstdarg>

namespace {
using namespace studio;
using U64=uint64_t;
constexpr U64 ConfirmMs=5000, MinConfirmMs=250, SampleMs=150, ArriveMs=1000;
constexpr float ArrivalRadius=7.0f, ArrivalHeight=3.5f;
enum class Act { None, Refresh, Save, Clear, Undo, Name, Guide };
struct Request {
    Act act=Act::None;
    int index=0;
    Record record{};
    U64 ticket=0;
};
struct Guide {
    int index=-1;
    Entity owner{};
    Record target{};
    U64 sample=0, nearSince=0;
    float start=0, distance=0, dz=0;
    char text[100]{};
};
struct State {
    const KeroseneApiV1* api=nullptr;
    fs::path dir;
    std::array<Slot,Count> slots{};
    KeroItem selector=0,name=0,route=0,save=0,clear=0,undo=0;
    int active=0;
    bool ready=false, marker=false, mini=false, clock=false, vehicle=false, role=false, scene=false;
    Act armed=Act::None;
    int armedSlot=-1;
    U64 armedAt=0, lastQuick=0;
    Request job;
    Guide guide;
    char message[104]="正在校验快照";
};
State g;
uintptr_t sequence=0;
void* ctx(){return g.api->context;}
inline Slot& selected(){return g.slots[g.active];}
void say(const char* msg,bool warn=false) {
    snprintf(g.message,sizeof g.message,"%s",msg);
    g.api->log(ctx(),warn?KEROSENE_LOG_WARNING:KEROSENE_LOG_INFO,msg);
    g.api->notify(ctx(),msg);
}
void note(const char* fmt,...) {
    char buf[150]{};
    va_list args; va_start(args,fmt); vsnprintf(buf,sizeof buf,fmt,args); va_end(args);
    g.api->log(ctx(),KEROSENE_LOG_INFO,buf);
}
const char* who(const Record& r){return r.role==Jason?"杰森":r.role==Lucia?"露西娅":"角色未知";}
const char* travel(const Record& r){return r.vehicle==1?"乘车":r.vehicle==0?"步行":"方式未知";}
SYSTEMTIME local(U64 value) {
    FILETIME f{DWORD(value),DWORD(value>>32)};
    SYSTEMTIME utc{},out{};
    if (!FileTimeToSystemTime(&f,&utc) || !SystemTimeToTzSpecificLocalTime(nullptr,&utc,&out)) return utc;
    return out;
}
U64 nowUtc() {
    FILETIME f{}; GetSystemTimeAsFileTime(&f);
    return U64(f.dwLowDateTime)|(U64(f.dwHighDateTime)<<32);
}
void refreshUi() {
    const auto& s=selected();
    const bool confirm=g.armedSlot==g.active;
    g.api->item_set_text(ctx(),g.name,s.full()?s.data.body.now.name:"");
    g.api->item_set_label(ctx(),g.route,g.guide.index>=0?"停止引导":"引导回现场");
    g.api->item_set_label(ctx(),g.save,confirm && g.armed==Act::Save?"再按确认覆盖":"存到当前槽位");
    g.api->item_set_label(ctx(),g.clear,confirm && g.armed==Act::Clear?"再按确认清空":"清空当前槽位");
    g.api->item_set_label(ctx(),g.undo,confirm && g.armed==Act::Undo?"再按确认还原":"还原上一份");
}
void cancel() {
    if (g.armed==Act::None) return;
    g.armed=Act::None; g.armedSlot=-1;
    snprintf(g.message,sizeof g.message,"已取消确认");
    refreshUi();
}
bool confirm(Act act) {
    const U64 t=GetTickCount64();
    if (act==g.armed && g.armedSlot==g.active && t-g.armedAt<=ConfirmMs) {
        if (t-g.armedAt<MinConfirmMs) return false;
        cancel();
        return true;
    }
    g.armed=act; g.armedSlot=g.active; g.armedAt=t;
    char msg[100]{};
    snprintf(msg,sizeof msg,"5 秒内再按确认%s %02d 号",act==Act::Save?"覆盖":act==Act::Clear?"清空":"还原",g.active+1);
    refreshUi(); say(msg);
    return false;
}
void stopGuide(const char* msg) {
    if (g.guide.index<0) return;
    g.guide={}; refreshUi();
    if (msg) say(msg);
}
void selectSlot(int i) {
    if (i<0 || i>=Count) return;
    cancel();
    if (g.active!=i) stopGuide(nullptr);
    g.active=i;
    g.api->item_set_list(ctx(),g.selector,i);
    refreshUi();
}
bool supported(std::initializer_list<U64> ids) {
    for (auto id:ids) if (!nativeExists(id)) return false;
    return true;
}
// 只在点击或引导期间读取公开 SDK 模型；无法区分所有剧情任务，不做复位或传送。
const char* observe(Ped& me,Vector3& p,bool recording) {
    if (!g.scene) return "缺少场景接口，保留已有记录";
    if (DLC::GET_IS_LOADING_SCREEN_ACTIVE() || STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS() ||
        PLAYER::IS_PLAYER_TELEPORT_ACTIVE() || !CAM::IS_SCREEN_FADED_IN() || !CAM::IS_GAMEPLAY_CAM_RENDERING())
        return "场景切换中，暂不可用";
    me=PLAYER::PLAYER_PED_ID();
    if (!me.valid() || !ENTITY::DOES_ENTITY_EXIST(me) || ENTITY::IS_ENTITY_DEAD(me)) return "角色尚未就绪";
    p=ENTITY::GET_ENTITY_COORDS(me,FALSE);
    if (!position(p.x,p.y,p.z)) return "坐标无效，请稍后再试";
    if (!recording) return nullptr;
    if (ENTITY::IS_ENTITY_IN_WATER(me) || ENTITY::IS_ENTITY_IN_AIR(me) || PED::IS_PED_FALLING(me) ||
        PED::IS_PED_RAGDOLL(me) || PED::IS_PED_USING_ANY_SCENARIO(me,FALSE))
        return "请在地面自由活动时记录";
    return nullptr;
}
const char* capture(Record& r,int index) {
    Ped me{}; Vector3 p{};
    if (const auto err=observe(me,p,true)) return err;
    r.time=nowUtc();
    r.x=p.x; r.y=p.y; r.z=p.z; r.heading=ENTITY::GET_ENTITY_HEADING(me);
    if (g.role) {
        auto pc=PERSCHAR::_GET_PERSCHAR_INDEX_FROM_PED_INDEX(me);
        const auto hash=pc.valid()?uint32_t(PERSCHAR::VI_GET_PERSCHAR_CHARACTER_HASH(pc)):0u;
        if (hash==Jason || hash==Lucia) r.role=hash;
    }
    r.minute=-1;
    if (g.clock) {
        int h=CLOCK::GET_CLOCK_HOURS(), m=CLOCK::GET_CLOCK_MINUTES();
        if (h>=0 && h<24 && m>=0 && m<60) r.minute=h*60+m;
    }
    r.vehicle=2;
    if (g.vehicle) {
        auto v=PED::GET_VEHICLE_PED_IS_USING(me,FALSE);
        r.vehicle=v.valid() && ENTITY::DOES_ENTITY_EXIST(v)?1:0;
    }
    const auto date=local(r.time);
    snprintf(r.name,sizeof r.name,"%02d · %02u:%02u",index+1,unsigned(date.wHour),unsigned(date.wMinute));
    if (g.slots[index].full()) memcpy(r.name,g.slots[index].data.body.now.name,sizeof r.name);
    return validRecord(r)?nullptr:"场景数据不完整";
}
void beginGuide(int index,const Record& r) {
    Ped me{}; Vector3 p{};
    if (const auto err=observe(me,p,false)) return say(err,true);
    const float dist=std::hypot(r.x-p.x,r.y-p.y);
    if (dist<ArrivalRadius && std::fabs(r.z-p.z)<ArrivalHeight) return say("已在记录位置附近");
    g.guide={};
    auto& guide=g.guide;
    guide.index=index; guide.owner=me; guide.target=r; guide.start=std::max(dist,1.f);
    say("引导已开启，关闭菜单查看方向");
}
void drawGuide(U64 t) {
    auto& a=g.guide;
    if (a.index<0) return;
    const auto flags=g.api->get_state(ctx());
    if (flags&KEROSENE_STATE_CLEAN_MODE) return;
    if (!a.sample || t-a.sample>=SampleMs) {
        a.sample=t;
        Ped me{}; Vector3 p{};
        if (observe(me,p,false) || me!=a.owner) return stopGuide("场景已切换，引导已结束");
        float x=a.target.x-p.x,y=a.target.y-p.y;
        a.distance=std::hypot(x,y); a.dz=a.target.z-p.z;
        if (a.distance<ArrivalRadius && std::fabs(a.dz)<ArrivalHeight) {
            if (!a.nearSince) a.nearSince=t;
            if (t-a.nearSince>=ArriveMs) return stopGuide("已到达快照附近");
        } else a.nearSince=0;
        // XY 平面的八个绝对方向。高度单独提示，避免在桥下误判到达。
        static const char* dirs[]={"北","东北","东","东南","南","西南","西","西北"};
        int d=(int(std::lround(std::atan2(x,y)*1.273239545f))+8)%8;
        char level[30]="同层";
        if (std::fabs(a.dz)>=ArrivalHeight) snprintf(level,sizeof level,"%s %.0f 米",a.dz>0?"上方":"下方",std::fabs(a.dz));
        snprintf(a.text,sizeof a.text,"%s  ·  %.0f 米  ·  %s",a.distance<2.f?"此处":dirs[d],a.distance,level);
    }
    if (flags&KEROSENE_STATE_MENU_OPEN) return;
    constexpr uint32_t mint=0x74E6BDFF, ink=0x0A1722DF, type=0xF5FAFCFF;
    const float h=g.mini?.039f:.064f;
    drawRect(.388f,.055f,.224f,h,ink);
    drawRect(.388f,.055f,.002f,h,mint);
    if (!g.mini) drawText(a.target.name,.5f,.061f,.017f,mint,1);
    drawText(a.text,.5f,g.mini?.063f:.085f,.020f,type,1);
    float progress=std::clamp(1.f-a.distance/a.start,0.f,1.f);
    drawRect(.39f,.055f+h,.222f,.0023f,0x37505CFF);
    if (progress>0.f) drawRect(.39f,.055f+h,.222f*progress,.0023f,mint);
    if (!g.marker || g.mini) return;
    Vector3 mark{a.target.x,a.target.y,a.target.z+1.4f,0};
    alignas(16) float x[4]{},y[4]{};
    if (!GRAPHICS::GET_SCREEN_COORD_FROM_WORLD_COORD(mark,reinterpret_cast<Any>(x),reinterpret_cast<Any>(y))) return;
    if (!(x[0]>.055f && x[0]<.945f && y[0]>.16f && y[0]<.92f)) return;
    drawRect(x[0]-.008f,y[0]-.016f,.016f,.028f,ink);
    drawRect(x[0]-.004f,y[0]-.009f,.008f,.014f,mint);
    drawRect(x[0]-.0008f,y[0]+.012f,.0016f,.018f,mint);
}

// 只在 Kerosene 工作队列里读写；退出、停用或重启前排过的旧任务不能接着执行。
void probe();
void reload() {
    // get_data_dir 本身也会创建目录。注册菜单时不碰磁盘，等宿主工作队列里再做。
    const bool first=g.dir.empty();
    g.ready=false;
    g.slots={};
    char path[1024]{};
    if (g.api->get_data_dir(ctx(),path,sizeof path)!=KEROSENE_OK || !memchr(path,0,sizeof path))
        return say("目录不可用，请在整理快照中重新检查",true);
    auto dir=openFolder(path);
    if (dir.empty() || (!first && dir!=g.dir))
        return say("快照目录异常，已暂停读写",true);
    // 批量读取期间固定当前目录，避免对每个槽位重复遍历整条路径。
    Handle pin(CreateFileW(dir.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    if (!pin || !plainTree(dir)) return say("快照目录忙，请重新检查",true);
    if (first) {
        probe();
        note("3.0.0 单机现场快照，场景=%d，投影=%d，角色=%d，时钟=%d，载具=%d",
             int(g.scene),int(g.marker),int(g.role),int(g.clock),int(g.vehicle));
        g.dir=dir;
    }
    int protectedSlots=0;
    for (int i=0;i<Count;++i) {
        g.slots[i]=readAt(filename(g.dir,i),i);
        if (!g.slots[i].safe()) ++protectedSlots;
    }
    g.ready=true;
    if (protectedSlots) snprintf(g.message,sizeof g.message,"%d 个槽位已保护，请检查文件",protectedSlots);
    else snprintf(g.message,sizeof g.message,"已就绪 · 剧情请用游戏手动档");
    note("已检查 %d 个槽，保护 %d 个",Count,protectedSlots);
}
void dispatch(const Request& req) {
    if (req.act==Act::Refresh) { reload(); return; }
    auto& slot=g.slots[req.index];
    if (req.act==Act::Guide) {
        const auto disk=read(g.dir,req.index);
        if (!same(disk,slot) || !disk.full()) {
            slot=disk;
            return say("文件已变化，请重新核对后引导",true);
        }
        return beginGuide(req.index,disk.data.body.now);
    }
    const auto& old=slot.data.body;
    Record current=req.record, previous=old.before;
    if (req.act==Act::Clear || (req.act==Act::Save && slot.full())) previous=old.now;
    if (req.act==Act::Undo) {
        current=old.before; previous=old.now;
    }
    const auto state=commit(g.dir,req.index,slot,current,previous);
    note("槽位 %02d 操作 %d 结果 %d",req.index+1,int(req.act),int(state));
    if (state==Status::Busy) return say("目录正忙或只读，未写入",true);
    if (state==Status::Failed) return say("未能写入，原记录保留",true);
    const auto rev=old.revision;
    slot=read(g.dir,req.index);
    if (state==Status::Changed) return say("文件已变化，已中止，请重新核对",true);
    if (state!=Status::Valid || slot.status!=Status::Valid || slot.data.body.revision!=rev+1 ||
        memcmp(&current,&slot.data.body.now,sizeof current))
        return say("写后校验未通过，请重新检查",true);
    if (g.guide.index==req.index) stopGuide(nullptr);
    selectSlot(req.index);
    char msg[88]{};
    const char* action=req.act==Act::Clear?"已清空，可还原":req.act==Act::Name?"已命名":
                       req.act==Act::Undo?"已还原上一份":"现场已记下，不含剧情";
    snprintf(msg,sizeof msg,"%02d 号 · %s",req.index+1,action);
    say(msg);
}
void worker(void* opaque) {
    if (!g.api || !g.job.ticket || g.job.ticket!=reinterpret_cast<uintptr_t>(opaque)) return;
    const auto req=g.job;
    try { dispatch(req); }
    catch (...) { g.ready=false; say("快照操作中断，请重新检查",true); }
    g.job={};
    refreshUi();
}
bool idle() {
    if (g.job.act!=Act::None) { say("正在处理，稍后再试"); return false; }
    if (!g.ready) { say("请到整理快照中重新检查"); return false; }
    return true;
}
void queue(Act act,int i,const Record& r={}) {
    cancel();
    g.job={act,i,r,++sequence};
    if (g.api->post_job(ctx(),"存档管理",worker,reinterpret_cast<void*>(sequence))!=KEROSENE_OK) {
        g.job={};
        return say("队列繁忙，请重新操作",true);
    }
    snprintf(g.message,sizeof g.message,"正在处理");
}
void reloadAction(void*) {
    if (g.job.act!=Act::None) return say("正在处理，请稍后重试");
    stopGuide(nullptr);
    queue(Act::Refresh,0);
}
void onSlot(void*,int32_t value) {
    if (g.job.act!=Act::None && g.job.act!=Act::Refresh) {
        g.api->item_set_list(ctx(),g.selector,g.active);
        return;
    }
    selectSlot(value);
}
void quick(void*) {
    if (!idle()) return;
    cancel();
    const auto t=GetTickCount64();
    if (g.lastQuick && t-g.lastQuick<800) return;
    // 优先完全未用过的空位，再使用已清空且可以撤回的空位。
    int free=-1;
    for (int n=0;n<Count;++n) {
        const int i=(g.active+n)%Count;
        const auto& slot=g.slots[i];
        if (slot.status==Status::Empty) {free=i; break;}
        if (slot.safe() && !slot.full() && free<0) free=i;
    }
    if (free<0) return say("没有空位，请选槽后确认覆盖");
    Record r{};
    if (const char* err=capture(r,free)) return say(err,true);
    g.lastQuick=t;
    queue(Act::Save,free,r);
}
void save(void*) {
    if (!idle()) return;
    if (!selected().safe()) return say("当前槽位已保护，请换一个",true);
    if (selected().full() && !confirm(Act::Save)) return;
    Record r{};
    if (const char* err=capture(r,g.active)) return say(err,true);
    queue(Act::Save,g.active,r);
}
void clear(void*) {
    if (!idle()) return;
    if (!selected().full()) { cancel(); return say("当前没有可清空的快照"); }
    if (confirm(Act::Clear)) queue(Act::Clear,g.active);
}
void undo(void*) {
    if (!idle()) return;
    if (!selected().undoable()) { cancel(); return say("当前没有上一份快照"); }
    if (confirm(Act::Undo)) queue(Act::Undo,g.active);
}
void name(void*,const char* text) {
    cancel();
    if (!idle()) { refreshUi(); return; }
    if (!selected().full()) { refreshUi(); return say("请先在当前槽位保存"); }
    if (!text || !goodName(text)) { refreshUi(); return say("请用 1～12 个字，不含首尾空格"); }
    Record r=selected().data.body.now;
    if (!strcmp(text,r.name)) return;
    memset(r.name,0,sizeof r.name);
    memcpy(r.name,text,strlen(text));
    refreshUi();
    queue(Act::Name,g.active,r);
}
void guide(void*) {
    cancel();
    if (g.guide.index>=0) return stopGuide("已停止引导");
    if (!idle()) return;
    if (!selected().full()) return say("请选择有效快照");
    queue(Act::Guide,g.active);
}
void mini(void*,int32_t v) { g.mini=v!=0; cancel(); }
void titleInfo(void*,char* out,uint32_t cap) {
    const auto& s=selected();
    if (!g.ready) {snprintf(out,cap,"%s",g.job.act==Act::Refresh?"检查中":"请重新检查");return;}
    if (s.full()) {snprintf(out,cap,"%s",s.data.body.now.name);return;}
    snprintf(out,cap,"%s",!s.safe()?"已保护":s.undoable()?"空位 · 可还原":"空位");
}
void timeInfo(void*,char* out,uint32_t cap) {
    if (!selected().full()) {snprintf(out,cap,"暂无记录");return;}
    const auto& r=selected().data.body.now;
    const auto d=local(r.time);
    snprintf(out,cap,"%02u/%02u %02u:%02u · %s · %s",unsigned(d.wMonth),unsigned(d.wDay),
             unsigned(d.wHour),unsigned(d.wMinute),who(r),travel(r));
}
void whereInfo(void*,char* out,uint32_t cap) {
    if (!selected().full()) {snprintf(out,cap,"暂无记录");return;}
    const auto& r=selected().data.body.now;
    char clock[16]="--:--";
    if (r.minute>=0) snprintf(clock,sizeof clock,"%02d:%02d",r.minute/60,r.minute%60);
    snprintf(out,cap,"%s  ·  %.0f, %.0f, %.0f",clock,r.x,r.y,r.z);
}
void priorInfo(void*,char* out,uint32_t cap) {
    if (!selected().undoable()) {snprintf(out,cap,"无");return;}
    const auto& r=selected().data.body.before;
    const auto d=local(r.time);
    snprintf(out,cap,"%s · %02u/%02u %02u:%02u",r.name,unsigned(d.wMonth),unsigned(d.wDay),
             unsigned(d.wHour),unsigned(d.wMinute));
}
void status(void*,char* out,uint32_t cap) {snprintf(out,cap,"%s",g.message);}
void summary(void* opaque,char* out,uint32_t cap) {
    if (!g.ready) {snprintf(out,cap,"%s",g.job.act==Act::Refresh?"检查中":"请重新检查");return;}
    const int i=int(reinterpret_cast<intptr_t>(opaque));
    const auto& s=g.slots[i];
    if (!s.full()) {
        snprintf(out,cap,"%s",!s.safe()?"已保护":s.undoable()?"空位 · 可还原":"空位");
        return;
    }
    const auto& r=s.data.body.now;
    const auto d=local(r.time);
    snprintf(out,cap,"%s  %02u/%02u %02u:%02u",r.name,unsigned(d.wMonth),unsigned(d.wDay),
             unsigned(d.wHour),unsigned(d.wMinute));
}
void event(void*,const KeroEventV1* e) {
    if (!g.api || !e || e->size<sizeof(KeroEventV1)) return;
    if (e->type==KEROSENE_EVENT_MENU_CLOSED) return cancel();
    cancel();
    stopGuide(nullptr);
    if (g.job.act!=Act::Refresh && g.job.act!=Act::None) {
        g.job={};
        snprintf(g.message,sizeof g.message,"场景已变化，操作取消");
    }
}
void tick(void*,double) {
    if (!g.api || (g.armed==Act::None && g.guide.index<0)) return;
    const U64 t=GetTickCount64();
    if (g.armed!=Act::None && t-g.armedAt>ConfirmMs) cancel();
    drawGuide(t);
}

bool buildMenu() {
    const auto* a=g.api;
    const auto c=ctx();
    const auto home=a->menu_create(c,"存档管理");
    const auto edit=a->menu_create(c,"整理快照");
    const auto list=a->menu_create(c,"全部快照");
    if (!home || !edit || !list) return false;
    static const char* labels[]={"01 / 10","02 / 10","03 / 10","04 / 10","05 / 10",
                                 "06 / 10","07 / 10","08 / 10","09 / 10","10 / 10"};
    constexpr const char* warning="现场快照，不是剧情存档，不能回滚任务。剧情请在游戏里手动存档。";
    bool ok=true;
    auto row=[&ok](KeroItem h){if (!h) ok=false; return h;};
    row(a->add_header(c,home,"现场快照 · 不含剧情"));
    row(a->add_action(c,home,"存到空位","选用空位，不覆盖已有记录。只保存现场信息，剧情请在游戏里手动存档。",quick,nullptr));
    g.selector=row(a->add_list(c,home,"槽位","左右切换。切换会结束引导，并取消本次操作确认。",labels,Count,0,onSlot,nullptr));
    row(a->add_info(c,home,"快照名称",warning,titleInfo,nullptr));
    row(a->add_info(c,home,"记录时间","本地日期与时间、角色及移动方式。只记录信息，不改变角色状态。",timeInfo,nullptr));
    g.route=row(a->add_action(c,home,"引导回现场","关闭菜单查看直线方向、距离和高差。到达后结束，不传送，不修改地图。",guide,nullptr));
    g.save=row(a->add_action(c,home,"存到当前槽位","已有快照需再次确认，覆盖后保留上一份。",save,nullptr));
    row(a->add_link(c,home,"整理快照","为当前槽位命名、还原上一份、清空，或重新检查文件。",edit));
    row(a->add_link(c,home,"全部快照","浏览十个槽位的名称和时间；在主页用左右键切换。",list));
    const auto slim=row(a->add_toggle(c,home,"精简引导","仅显示方位、距离和高差，隐藏快照名称和场景光标。",0,mini,nullptr));
    row(a->add_info(c,home,"状态",warning,status,nullptr));

    row(a->add_info(c,edit,"当前快照",warning,titleInfo,nullptr));
    row(a->add_info(c,edit,"游戏时间 · 坐标","游戏内的时刻和 X、Y、Z 坐标。",whereInfo,nullptr));
    g.name=row(a->add_text_input(c,edit,"命名","最多 12 个字。允许重名，快照按槽号区分。","快照名称 · 1～12 个字","",name,nullptr));
    row(a->add_header(c,edit,"历史 · 仅保留一份"));
    row(a->add_info(c,edit,"上一份","上次覆盖或清空时保留的快照。",priorInfo,nullptr));
    g.undo=row(a->add_action(c,edit,"还原上一份","再次确认后，还原当前槽位上一份快照。当前有内容时，两份互换。",undo,nullptr));
    g.clear=row(a->add_action(c,edit,"清空当前槽位","再次确认后清空。当前内容会替代上一份，可用「还原上一份」找回。",clear,nullptr));
    row(a->add_action(c,edit,"重新检查文件","重新校验各槽，不会修复或覆盖受保护的记录。",reloadAction,nullptr));
    row(a->add_info(c,edit,"状态",warning,status,nullptr));
    for (int i=0;i<Count;++i) {
        char key[16]{}; snprintf(key,sizeof key,"%02d 号",i+1);
        row(a->add_info(c,list,key,warning,summary,reinterpret_cast<void*>(intptr_t(i))));
    }
    if (!ok) return false;
    a->item_set_saved(c,g.selector,1); a->item_set_saved(c,slim,1);
    for (uint32_t type:{KEROSENE_EVENT_MENU_CLOSED,KEROSENE_EVENT_PLAYER_MODEL_CHANGED,
                        KEROSENE_EVENT_EFFECTS_OFF,KEROSENE_EVENT_TELEPORTED}) {
        if (a->subscribe(c,type,event,nullptr)<=0) return false;
    }
    return a->register_tick(c,tick,nullptr)==KEROSENE_OK;
}
bool hasApi(const KeroseneApiV1* a) {
    if (!a || a->size<sizeof(KeroseneApiV1) || a->abi_major!=1 || a->abi_minor<1) return false;
    return a->menu_create && a->add_header && a->add_action && a->add_list && a->add_info &&
           a->add_link && a->add_toggle && a->add_text_input && a->item_set_saved && a->item_set_list &&
           a->item_set_label && a->item_set_text && a->post_job && a->register_tick && a->subscribe &&
           a->notify && a->log && a->get_data_dir && a->get_state;
}
void probe() {
    // 仅使用本机 1.0.2.1 SDK 中有明确签名的读取接口。元数据和投影缺失时降级。
    g.scene=supported({0x6F9A64F38E2B40A7,0xAD6886E212DF34E0,0x787C014AF7A11514,
        0x0430B50DC8065BD9,0xB7CB1BED799F158E,0x6471F11FF69D8A77,0xD1F0E9882BD42914,
        0x18AFB44582A4E077,0x6C660BB25792A0F9,0x91D0AAF83DCF226A,0x53BB98DC221A3EDA,
        0xB68DFF497791C813,0x0E3B205C046D5EFD,0xA7E3A4AAB81B1688,0x7F07AEBCA854B5CF});
    g.marker=supported({0x3374F13934AF2850});
    g.role=supported({0xC2AFEF69CD5E1C47,0xE14D40F7F7B2B95D});
    g.clock=supported({0x3D4E6E6637D30DF7,0x47DC2440B1E9DDCE});
    g.vehicle=supported({0xE5D157829F6B52FE});
}
} // namespace

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    if (!out || out->size<sizeof(*out)) return KEROSENE_BAD_ARG;
    out->abi_major=1; out->abi_minor=1; out->flags=0;
    strcpy_s(out->id,"wuruoye.save-studio");
    strcpy_s(out->name,"存档管理");
    strcpy_s(out->version,"3.0.0");
    return KEROSENE_OK;
}
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (!hasApi(api) || api->game_build!=Build) return KEROSENE_UNSUPPORTED_ABI;
    if (g.api || GetModuleHandleW(L"SaveAnywhere.asi") || GetModuleHandleW(L"SaveAnywhereLite.asi"))
        return KEROSENE_DUPLICATE_ID;
    try {
        g={}; g.api=api;
        if (!buildMenu()) {g={}; return KEROSENE_LIMIT;}
        queue(Act::Refresh,0);
        return KEROSENE_OK;
    } catch (...) {
        g={}; return KEROSENE_ERROR;
    }
}
KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown() {g={};}
}
