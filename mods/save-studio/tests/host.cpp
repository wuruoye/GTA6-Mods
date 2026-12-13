// 在专有目录模拟 Kerosene，实际加载并点击 release 下的成品 DLL。
#include "../src/snapshot_store.h"
#include "kerosene_addon.h"
#include "sim.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <vector>
#include <limits>
#include <chrono>
#include <string>
using namespace studio;
unsigned checks=0;
void check(bool pass,const char* message){
    ++checks;
    if (!pass) {std::cerr<<"失败："<<message<<"\n"; std::exit(10);}
}
std::string root,msg;
std::vector<std::string> logs;
KeroTickFn tickFn=nullptr;
KeroEventFn eventFn=nullptr;
KeroIntFn pick=nullptr;
KeroToggleFn minimal=nullptr;
KeroStringFn label=nullptr;
struct Item {
    KeroItem id;
    std::string shown;
    KeroActionFn action=nullptr;
    KeroTextFn read=nullptr;
    void* data=nullptr;
};
std::map<std::string,Item> menu;
int pages=0, cap=999; uint32_t flags=0;
KeroItem seq=0;
bool queueAvailable=true;
int pathQueries=0;
struct Job { KeroJobFn fn=nullptr; void* ptr=nullptr; void run(){if(fn)fn(ptr);} } job;
void drain(){Job j=job; job={};j.run();}
KeroItem item(const char* n,KeroActionFn a=nullptr,KeroTextFn fn=nullptr,void* data=nullptr) {
    check(strlen(n)<=KEROSENE_MAX_LABEL,"按钮超长");
    if (int(seq)>=cap) return 0;
    menu[n]={++seq,n,a,fn,data};
    return seq;
}
void action(const char* n,bool run=true) {auto& it=menu.at(n); check(it.action!=nullptr,"按钮失效");it.action(nullptr);if(run)drain();}
void click2(const char* n) {action(n); Sleep(265);action(n);}
void event(uint32_t e) {KeroEventV1 evt{sizeof(KeroEventV1),e,0,nullptr,0};eventFn(nullptr,&evt);}
std::string info(const char* n) {
    auto& it=menu.at(n); char b[128]{};
    check(it.read!=nullptr,"信息行缺失");it.read(it.data,b,sizeof b);
    return b;
}
bool contains(const std::string& text,const char* s) {return text.find(s)!=std::string::npos;}
KeroseneApiV1 host(){
    menu.clear();pages=0;seq=0;job={};flags=0;msg.clear();cap=999;queueAvailable=true;
    KeroseneApiV1 a{};a.size=sizeof a; a.abi_major=1; a.abi_minor=1; a.game_build=Build;
    a.menu_create=[](void*,const char* title){if (!pages)check(!strcmp(title,"存档管理"),"首屏标题");return KeroMenu(++pages);};
    a.register_tick=[](void*,KeroTickFn fn,void*){tickFn=fn;return 0;};
    a.subscribe=[](void*,uint32_t,KeroEventFn fn,void*){eventFn=fn;return 1;};
    a.get_data_dir=[](void*,char* buf,uint32_t n){++pathQueries;snprintf(buf,n,"%s",root.c_str());return 0;};
    a.add_action=[](void*,KeroMenu,const char* n,const char*,KeroActionFn fn,void*){return item(n,fn);};
    a.add_info=[](void*,KeroMenu,const char* n,const char*,KeroTextFn fn,void* p){return item(n,nullptr,fn,p);};
    a.add_toggle=[](void*,KeroMenu,const char* n,const char*,int32_t,KeroToggleFn fn,void*){minimal=fn;return item(n);};
    a.add_list=[](void*,KeroMenu,const char* n,const char*,const char*const*,uint32_t c,int32_t,KeroIntFn fn,void*){
        check(c==Count,"菜单缺槽"); pick=fn;return item(n);};
    a.add_link=[](void*,KeroMenu,const char* n,const char*,KeroMenu){return item(n);};
    a.add_text_input=[](void*,KeroMenu,const char* n,const char*,const char*,const char*,KeroStringFn fn,void*){
        label=fn;return item(n);};
    a.add_header=[](void*,KeroMenu,const char* n){return item(n);};
    a.item_set_label=[](void*,KeroItem id,const char* text){
        for (auto& p:menu) if (p.second.id==id) {p.second.shown=text;return 0;}
        return 1;};
    a.item_set_list=[](void*,KeroItem,int32_t){return 0;};
    a.item_set_saved=[](void*,KeroItem,int32_t){return 0;};
    a.item_set_text=[](void*,KeroItem,const char*){return 0;};
    a.notify=[](void*,const char* text){msg=text;};
    a.log=[](void*,int32_t,const char* text){logs.push_back(text);};
    a.post_job=[](void*,const char*,KeroJobFn fn,void* p) {
        if (!queueAvailable) return int32_t(KEROSENE_QUEUE_FULL);
        check(!job.fn,"并发任务冲撞");job={fn,p};return 0;};
    a.get_state=[](void*){return flags;};
    return a;
}
void mockFile(const fs::path& path,std::string_view bytes) {
    std::ofstream s(path,std::ios::binary|std::ios::trunc);
    s.write(bytes.data(),std::streamsize(bytes.size()));s.close();check(s.good(),"合成文件写入");
}
std::string bytes(const fs::path& p) {
    std::ifstream f(p,std::ios::binary);
    return {std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};
}
void fsCases(const fs::path& dir) {
    Record r{};
    r.x=334; r.y=120; r.z=40; r.role=Lucia; r.time=134200000000000000ull;
    strcpy_s(r.name,"雨港");
    const auto path=filename(dir,8);
    Slot empty{};
    check(commit(dir,8,empty,r,{})==Status::Valid,"新建槽位");
    const auto orig=bytes(path);
    check(orig.size()==sizeof(File),"文件长度");
    auto s=read(dir,8);
    check(s.full() && s.data.body.now.role==Lucia,"原始读回");
    check(!valid(s.data,7),"槽位不可互换");
    check(!read(dir,10).safe() && !read(dir,-1).safe(),"槽号越界");
    check(commit(dir,8,empty,r,{})==Status::Changed && bytes(path)==orig,"阻止旧状态覆盖新档");
    r.x=55;
    mockFile(dir/".writing","占用");
    check(commit(dir,8,s,r,{})==Status::Busy && bytes(path)==orig,"写入锁与同名文件");
    check(bytes(dir/".writing")=="占用","外部锁内容保持");
    fs::remove(dir/".writing");
    {
        Handle guard(CreateFileW(path.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr));
        check(bool(guard) && !read(dir,8).safe(),"独占文件冲突");
        check(commit(dir,8,s,r,{})==Status::Changed,"文件打开失败禁止写");
    }
    check(bytes(path)==orig,"冲突不污染");
    check(SetFileAttributesW(path.c_str(),FILE_ATTRIBUTE_READONLY)!=0,"设置模拟只读");
    check(commit(dir,8,s,r,{})==Status::Failed && bytes(path)==orig,"替换失败不污染");
    check(SetFileAttributesW(path.c_str(),FILE_ATTRIBUTE_NORMAL)!=0,"恢复模拟属性");
    for (auto& f:fs::directory_iterator(dir)) check(f.path()==path,"回收提交临时文件");
    const auto other=filename(dir,7);
    fs::create_hard_link(path,other);
    check(!read(dir,8).safe() && !read(dir,7).safe(),"拒绝硬链接");
    fs::remove(other);
    mockFile(other,orig);
    check(!read(dir,7).safe(),"同内容复制到另一个槽");
    mockFile(other,orig.substr(0,110));
    check(!read(dir,7).safe(),"中断残留");
    mockFile(other,orig+"x");
    check(!read(dir,7).safe(),"尾部追加");
    fs::remove(other);
    fs::create_directory(other);
    check(!read(dir,7).safe(),"拒绝同名目录");
    fs::remove(other);
    for (size_t i=0;i<sizeof(File);++i) {
        File v=s.data;
        reinterpret_cast<unsigned char*>(&v)[i]^=1;
        check(!valid(v,8),"逐字节翻转均拒绝");
    }
    auto tamper=[&](File f){check(digest(f.body,f.sha) && !valid(f,8),"摘要正确但数据含义不合法");};
    auto flip=s.data;flip.body.build++;tamper(flip);
    flip=s.data;flip.body.schema++;tamper(flip);
    flip=s.data;flip.body.index++;tamper(flip);
    flip=s.data;flip.body.now.x=std::numeric_limits<float>::quiet_NaN();tamper(flip);
    flip=s.data;flip.body.now.minute=1440;tamper(flip);
    flip=s.data;flip.body.now.role=123;tamper(flip);
    flip=s.data;flip.body.now.time=0;tamper(flip);
    flip=s.data;memset(flip.body.now.name,'a',sizeof flip.body.now.name);tamper(flip);
    check(!goodName("\xFE") && !goodName("开头\n") && !goodName(" ") && !goodName("abcdefghijklm") &&
          goodName("十二字十二字十二字十二字") && goodName("港口🚕"),"命名边界");
    check(commit(dir,8,s,r,s.data.body.now)==Status::Valid,"有限历史");
    auto h=read(dir,8);
    check(h.undoable() && h.data.body.before.x==334 && h.data.body.now.x==55,"上一份和当前份在同一个文件");
    check(commit(dir,8,s,r,{})==Status::Changed,"过期句柄拒绝");
    fs::remove(path);
    std::cout<<"通过：真实磁盘写入、互斥锁、锁冲突、只读替换、强制校验、同名目录、硬链接、历史与损坏测试\n";
}

int wmain(int argc,wchar_t** argv) try {
    if (argc!=2) return 2;
    const auto wd=fs::current_path();
    const auto modDir = wd.parent_path().parent_path().filename();
    check(wd.filename()==L"verify" && wd.parent_path().filename()==L".work" &&
          (modDir==L"save" || modDir==L"save-studio") && plainTree(wd),"隔离测试目录");
    const auto base=wd/("run-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    check(fs::create_directory(base),"不接管已有测试目录");
    const auto addon=base/L"临时游戏"/L"mods"/L"Kerosene"/L"addons"/Folder;
    fs::create_directories(addon);
    const auto untouched=base/L"模拟剧情档";
    mockFile(untouched,"不可变：测试数据");
    root=addon.u8string()+"\\";
    auto dir=openFolder(root.c_str());
    check(!dir.empty(),"中文路径");
    check(openFolder("relative").empty() && openFolder(base.u8string().c_str()).empty(),"拒绝无效根");
    fsCases(dir);
    const auto dll=fs::absolute(argv[1]).lexically_normal();
    check(dll==wd.parent_path().parent_path()/L"release"/L"SaveStudio.asi","规范化成品位置");
    HMODULE mod=LoadLibraryExW(dll.c_str(),nullptr,LOAD_LIBRARY_SEARCH_APPLICATION_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    check(bool(mod),"加载成品");
    auto init=reinterpret_cast<KeroseneAddonInitFn>(GetProcAddress(mod,"kerosene_addon_init"));
    auto infoFn=reinterpret_cast<KeroseneAddonInfoFn>(GetProcAddress(mod,"kerosene_addon_info"));
    auto stop=reinterpret_cast<KeroseneAddonShutdownFn>(GetProcAddress(mod,"kerosene_addon_shutdown"));
    check(init && infoFn && stop,"导出");
    KeroseneAddonInfoV1 meta{};
    check(infoFn(nullptr)==KEROSENE_BAD_ARG && infoFn(&meta)==KEROSENE_BAD_ARG,"过短元信息");
    meta.size=sizeof meta;
    check(!infoFn(&meta) && !strcmp(meta.name,"存档管理") && !strcmp(meta.version,"3.0.0") &&
          !strcmp(meta.id,"wuruoye.save-studio") && meta.abi_minor==1,"插件元信息");
    auto a=host(), b=a;
    b.game_build++;check(init(&b)==KEROSENE_UNSUPPORTED_ABI,"不兼容游戏");
    b=a;b.abi_minor=0;check(init(&b)==KEROSENE_UNSUPPORTED_ABI,"错误 ABI");
    b=a;b.size--;check(init(&b)==KEROSENE_UNSUPPORTED_ABI,"缺失尾部");
    b=a;b.add_header=nullptr;check(init(&b)==KEROSENE_UNSUPPORTED_ABI,"缺失菜单回调");
    cap=3;check(init(&a)==KEROSENE_LIMIT,"菜单注册失败");
    a=host();check(init(&a)==0 && pages==3 && pick && label && tickFn && eventFn,"三页原生菜单");
    check(!pathQueries && logs.empty() && job.fn,"注册菜单不访问目录、不输出日志");
    check(info("快照名称")=="检查中" && info("01 号")=="检查中","完成前不显示假空槽");
    stop();drain();
    check(!pathQueries,"停用后不再启动目录扫描");
    a=host();queueAvailable=false; check(!init(&a) && !job.fn && !pathQueries,"首次排队失败可恢复");
    queueAvailable=true;
    auto originalRoot=root;
    root=base.u8string();
    action("重新检查文件");
    check(pathQueries==1 && info("快照名称")=="请重新检查","不合规目录受保护");
    action("存到空位");
    check(contains(msg,"重新检查"),"校验失败阻止写入");
    root=originalRoot;
    action("重新检查文件");
    check(info("快照名称")=="空位","真实目录恢复后可重试");
    stop();a=host();
    const auto t0=std::chrono::steady_clock::now();
    const int lastQueries=pathQueries;
    check(!init(&a) && job.fn && lastQueries==pathQueries,"再次加载仍不在初始化碰目录");
    const auto t1=std::chrono::steady_clock::now();
    drain();
    const auto t2=std::chrono::steady_clock::now();
    std::cout<<"模拟宿主注册 "<<std::chrono::duration<double,std::milli>(t1-t0).count()
             <<" ms，首轮检查 "<<std::chrono::duration<double,std::milli>(t2-t1).count()<<" ms\n";
    check(init(&a)==KEROSENE_DUPLICATE_ID,"避免重复加载");
    drain();
    check(info("快照名称")=="空位","首次空槽");
    auto& s=*sim();
    const auto path=filename(dir,0);
    for (int i=0;i<60000;++i) tickFn(nullptr,.016);
    check(!s.calls && !s.text && !s.rect,"六万帧空闲无游戏访问、无绘制");
    for (auto id:{0x6F9A64F38E2B40A7ull,0xAD6886E212DF34E0ull,0x787C014AF7A11514ull,0x0430B50DC8065BD9ull,
           0xB7CB1BED799F158Eull,0xD1F0E9882BD42914ull,0x18AFB44582A4E077ull,0x53BB98DC221A3EDAull,
           0xB68DFF497791C813ull,0x0E3B205C046D5EFDull,0xA7E3A4AAB81B1688ull,0x7F07AEBCA854B5CFull}) {
        s.blocked=id;action("存到当前槽位");check(!fs::exists(path),"异常场景禁止落盘");
    }
    s.blocked=0;s.owner=0;action("存到空位");check(!fs::exists(path),"角色未就绪");
    s.owner=44;s.x=std::numeric_limits<float>::infinity(); action("存到当前槽位");check(!fs::exists(path),"非数坐标");
    s.x=125;
    queueAvailable=false;action("存到当前槽位");check(!fs::exists(path) && contains(msg,"队列"),"队列满可恢复");queueAvailable=true;
    action("存到空位",false);
    check(job.fn && !fs::exists(path),"不在绘制回调写入");
    action("存到空位",false);drain();
    check(read(dir,0).full() && !fs::exists(filename(dir,1)),"快速记录不连写");
    check(contains(info("记录时间"),"杰森") && contains(info("记录时间"),"步行") &&
          contains(info("游戏时间 · 坐标"),"21:35"),"记录时间与身份");
    label(nullptr,"海边落日");drain();
    check(info("快照名称")=="海边落日","中文命名");
    label(nullptr,"过长的测试字串应该拒绝写入任何槽位");drain();
    check(info("快照名称")=="海边落日","无效名字不变");
    auto first=bytes(path);
    s.x=237;s.vehicle=true;
    action("存到当前槽位");
    check(bytes(path)==first && contains(menu["存到当前槽位"].shown,"确认"),"首次覆盖不写");
    action("存到当前槽位");check(bytes(path)==first,"过快连点");
    event(KEROSENE_EVENT_MENU_CLOSED);Sleep(270);action("存到当前槽位");
    check(bytes(path)==first,"关闭菜单解除确认");
    pick(nullptr,1);action("存到当前槽位");label(nullptr,"海边落日");drain();
    check(read(dir,1).data.body.now.x==237 && contains(info("记录时间"),"乘车") && bytes(path)==first,"槽位同名不冲突");
    pick(nullptr,0);click2("存到当前槽位");
    check(read(dir,0).data.body.now.x==237 && read(dir,0).data.body.before.x==125,"覆盖保留上一份");
    click2("还原上一份");
    check(read(dir,0).data.body.now.x==125 && read(dir,0).data.body.before.x==237,"覆盖可撤回");
    click2("清空当前槽位");
    check(read(dir,0).undoable() && !read(dir,0).full(),"清空仍可撤回");
    click2("还原上一份");
    check(read(dir,0).data.body.now.x==125,"撤回清空");
    std::cout<<"通过：实际加载成品、导出、菜单、12 项状态拦截、命名、二次确认、覆盖与清空撤回\n";

    s.z=2;action("引导回现场");
    check(menu["引导回现场"].shown=="停止引导","开启引导");
    flags=KEROSENE_STATE_MENU_OPEN;tickFn(nullptr,.016);check(!s.text && !s.rect,"菜单打开不绘制");
    flags=KEROSENE_STATE_CLEAN_MODE;tickFn(nullptr,.016);check(!s.text && !s.rect,"净屏模式不绘制");
    flags=0;tickFn(nullptr,.016);
    check(s.text==2 && s.rect>=6 && contains(s.HUD,"西") && contains(s.HUD,"112 米") &&
          contains(s.HUD,"上方 15 米"),"西向、距离、垂直高差显示");
    s.text=0;s.rect=0;minimal(nullptr,1);tickFn(nullptr,.016);
    check(s.text==1 && s.rect==3,"精简显示不绘制场景光标");
    minimal(nullptr,0);action("引导回现场");check(contains(msg,"停止"),"主动停止");
    action("引导回现场");event(KEROSENE_EVENT_TELEPORTED);
    check(menu["引导回现场"].shown=="引导回现场","宿主传送事件停止引导");
    action("引导回现场");event(KEROSENE_EVENT_PLAYER_MODEL_CHANGED);
    check(menu["引导回现场"].shown=="引导回现场","切换主角");
    action("引导回现场");s.owner=77;tickFn(nullptr,.016);
    check(contains(msg,"场景已切换"),"角色实体变化");
    s.owner=44;s.x=125;action("引导回现场");tickFn(nullptr,.016);
    check(menu["引导回现场"].shown=="停止引导" && contains(s.HUD,"上方"),"不同楼层不判到达");
    s.z=17;Sleep(180);tickFn(nullptr,.016);Sleep(1050);tickFn(nullptr,.016);
    check(contains(msg,"已到达"),"连续到达后停止");
    action("引导回现场");check(contains(msg,"已在"),"位于目标不重启引导");
    std::cout<<"通过：主动引导、屏幕投影、方位与高差、净屏、到达状态与切换场景\n";
    auto healthy=bytes(path),bad=healthy; bad.back()^=1;mockFile(path,bad);
    action("引导回现场");
    check(info("快照名称")=="已保护" && contains(msg,"变化"),"读取前再次校验");
    action("存到当前槽位");action("清空当前槽位");check(bytes(path)==bad,"损坏文件不覆盖");
    mockFile(path,healthy);action("重新检查文件");check(info("快照名称")=="海边落日","重检恢复显示");
    for (int i=2;i<Count;++i) {pick(nullptr,i);action("存到当前槽位");check(read(dir,i).full(),"填满十槽");}
    action("存到空位");check(contains(msg,"没有空位") && bytes(path)==healthy,"槽满不循环覆盖");
    pick(nullptr,0);label(nullptr,"不可执行");event(KEROSENE_EVENT_EFFECTS_OFF);drain();
    check(bytes(path)==healthy,"总开关停止队列");
    label(nullptr,"退出前");
    auto late=job;
    stop();
    late.run();
    check(bytes(path)==healthy,"退出不触发排队写入");
    a=host();check(!init(&a),"重新启用");
    late.run();drain();
    check(bytes(path)==healthy && info("快照名称")=="海边落日","重启后拒绝旧回调，正确恢复已有记录");
    action("清空当前槽位");Sleep(5100);tickFn(nullptr,.016);action("清空当前槽位");
    check(bytes(path)==healthy && contains(menu["清空当前槽位"].shown,"确认"),"确认超时需重选");
    stop();a=host();s.missing=0x6471F11FF69D8A77;check(!init(&a),"不完整 SDK 降级");drain();
    action("存到当前槽位");Sleep(265);action("存到当前槽位");check(contains(msg,"缺少场景") && bytes(path)==healthy,"缺少必要接口不写入");
    stop();s.missing=0x3374F13934AF2850;a=host();check(!init(&a),"投影缺失能启用");drain();
    s.x=725;s.rect=s.text=0;action("引导回现场");tickFn(nullptr,.016);
    check(s.text==2 && s.rect==3 && contains(s.HUD,"600 米"),"无投影仍能引导");
    stop();FreeLibrary(mod);
    check(bytes(untouched)=="不可变：测试数据" && !s.unknown,"模拟剧情档保持不变，游戏访问限读取白名单");
    for (auto& f:fs::directory_iterator(dir)) check(f.path().extension()==L".ssv","无临时残留");
    for (int i=0;i<Count;++i) fs::remove(filename(dir,i));
    fs::remove(untouched);
    for (auto d=dir;d!=wd && d.has_parent_path() && d!=d.root_path();d=d.parent_path()) {
        if (!plainTree(d) || d.wstring().rfind(base.wstring(),0)!=0) break;
        fs::remove(d); // 只清理本次创建且已经空掉的逐级测试目录
    }
    std::cout<<"通过：十槽满位、损坏保护、排队、停用、超时和功能降级；共 "<<checks<<" 项断言（含循环）\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<"失败："<<e.what()<<'\n';return 1;
}
