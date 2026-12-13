#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#pragma comment(lib, "bcrypt.lib")

namespace studio {
namespace fs = std::filesystem;
constexpr uint32_t Build = 1794606036u;  // 本机 1.0.2.1
constexpr uint32_t Jason = 0x072b3ff4, Lucia = 0xd058819f;
constexpr int Count = 10;
constexpr wchar_t Folder[] = L"wuruoye.save-studio";
constexpr wchar_t SlotFolder[] = L"scenes-v1-1794606036";

// 每个槽一次提交当前快照和前一份，清空槽也保留上次记录。文件中不保存运行时实体引用。
#pragma pack(push,1)
struct Record {
    uint64_t time;              // Windows FILETIME，UTC
    uint32_t role;              // 0 表示没有取得已知主角身份
    float x, y, z, heading;
    int32_t minute;             // 游戏时间；-1 表示未知
    uint32_t vehicle;           // 0 步行，1 乘车，2 未知
    char name[52];              // UTF-8，只用于显示
};
struct Body {
    uint32_t tag, schema, build, index;
    uint64_t revision;
    Record now, before;
};
struct File {
    Body body;
    unsigned char sha[32];
};
#pragma pack(pop)
static_assert(sizeof(Record)==88 && sizeof(Body)==200 && sizeof(File)==232);
constexpr uint32_t Magic = 0x33565353;
enum class Status { Empty, Valid, Invalid, Busy, Changed, Failed, Uncertain };
struct Slot {
    Status status=Status::Empty;
    File data{};
    bool safe() const { return status==Status::Empty || status==Status::Valid; }
    bool full() const { return status==Status::Valid && data.body.now.time!=0; }
    bool undoable() const { return status==Status::Valid && data.body.before.time!=0; }
};
struct Handle {
    HANDLE h;
    explicit Handle(HANDLE x):h(x) {}
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
    ~Handle() { if (h!=INVALID_HANDLE_VALUE) CloseHandle(h); }
    explicit operator bool() const { return h!=INVALID_HANDLE_VALUE; }
};
inline bool goodName(std::string_view s) {
    if (s.empty() || s.size()>48 || s.front()==' ' || s.back()==' ') return false;
    wchar_t label[50]{};
    const int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),label,50);
    if (!n) return false;
    int count=0;
    for (int i=0; i<n; ++i) {
        const auto c=label[i];
        if (c<32 || (c>=0x7f && c<=0x9f) || (c>=0x200b && c<=0x200f) ||
            (c>=0x2028 && c<=0x202e) || (c>=0x2060 && c<=0x206f) || c==0xfeff || c==0x3000)
            return false;
        if (c<0xdc00 || c>0xdfff) ++count;
    }
    return count<=12;
}
inline bool position(float x, float y, float z) {
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) &&
        std::fabs(x)<=50000.f && std::fabs(y)<=50000.f && std::fabs(z)<=5000.f &&
        (x!=0.f || y!=0.f || z!=0.f);
}
inline bool validRecord(const Record& r) {
    if (!r.time) {
        const Record empty{};
        return std::memcmp(&r,&empty,sizeof r)==0;
    }
    if (r.time<125911584000000000ull || r.time>157469184000000000ull) return false; // 2000～2100
    if (r.role && r.role!=Jason && r.role!=Lucia) return false;
    if (!position(r.x,r.y,r.z) || !std::isfinite(r.heading) || std::fabs(r.heading)>1000.f) return false;
    if (r.minute<-1 || r.minute>=1440 || r.vehicle>2) return false;
    const size_t n=strnlen_s(r.name,sizeof r.name);
    if (n==sizeof r.name || !goodName({r.name,n})) return false;
    return std::all_of(r.name+n,r.name+sizeof r.name,[](char c){return c==0;});
}
inline bool digest(const Body& body,unsigned char* out) {
    auto* bytes=reinterpret_cast<PUCHAR>(const_cast<Body*>(&body));
    return BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,bytes,sizeof body,out,32)>=0;
}
inline bool valid(const File& f, int index) {
    const Body& b=f.body;
    if (b.tag!=Magic || b.schema!=1 || b.build!=Build || b.index!=uint32_t(index+1) || !b.revision)
        return false;
    if (!validRecord(b.now) || !validRecord(b.before) || (!b.now.time && !b.before.time)) return false;
    unsigned char sum[32]{};
    return digest(b,sum) && !std::memcmp(sum,f.sha,32);
}
inline bool plainTree(const fs::path& folder) {
    if (!folder.is_absolute() || folder.root_name().wstring().size()!=2 ||
        folder!=folder.lexically_normal() || GetDriveTypeW(folder.root_path().c_str())!=DRIVE_FIXED) return false;
    for (auto d=folder; d!=d.root_path(); d=d.parent_path()) {
        const DWORD a=GetFileAttributesW(d.c_str());
        if (a==INVALID_FILE_ATTRIBUTES || !(a&FILE_ATTRIBUTE_DIRECTORY) || (a&FILE_ATTRIBUTE_REPARSE_POINT))
            return false;
    }
    return true;
}
inline bool named(const fs::path& folder) {
    auto d=folder;
    const wchar_t* parts[]={SlotFolder,Folder,L"addons",L"Kerosene",L"mods"};
    for (const auto* part:parts) {
        if (_wcsicmp(d.filename().c_str(),part)) return false;
        d=d.parent_path();
    }
    return true;
}
inline fs::path openFolder(const char* fromApi) {
    auto folder=fs::u8path(fromApi);
    if (folder.filename().empty()) folder=folder.parent_path();
    const auto path=folder/SlotFolder;
    if (!named(path) || !plainTree(folder)) return {};
    if (!CreateDirectoryW(path.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return {};
    return plainTree(path)?path:fs::path{};
}
inline fs::path filename(const fs::path& dir,int index) {
    wchar_t name[24]{};
    swprintf_s(name,L"scene-%02d.ssv",index+1);
    return dir/name;
}
inline Slot readAt(const fs::path& path,int index) {
    Handle h(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                         FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    if (!h) return {GetLastError()==ERROR_FILE_NOT_FOUND ? Status::Empty : Status::Invalid};
    BY_HANDLE_FILE_INFORMATION attr{};
    if (!GetFileInformationByHandle(h.h,&attr) || attr.nNumberOfLinks!=1 || attr.nFileSizeHigh ||
        attr.nFileSizeLow!=sizeof(File) || (attr.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))
        return {Status::Invalid};
    File file{};
    DWORD n=0;
    if (!ReadFile(h.h,&file,sizeof file,&n,nullptr) || n!=sizeof file || !valid(file,index))
        return {Status::Invalid};
    return {Status::Valid,file};
}
inline Slot read(const fs::path& dir,int index) {
    if (!named(dir) || !plainTree(dir) || index<0 || index>=Count) return {Status::Invalid};
    return readAt(filename(dir,index),index);
}
inline bool same(const Slot& a,const Slot& b) {
    return a.safe() && a.status==b.status && std::memcmp(&a.data,&b.data,sizeof(File))==0;
}

// 文件名与用户输入无关。仅处理固定的十个槽和本次创建的临时文件。
inline Status commit(const fs::path& dir,int index,const Slot& seen,const Record& now,const Record& before) {
    if (index<0 || index>=Count || !seen.safe() || !named(dir) || !plainTree(dir)) return Status::Failed;
    const auto path=filename(dir,index);
    const auto lockName=dir/L".writing";
    Handle lock(CreateFileW(lockName.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,
                            FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr));
    if (!lock) return Status::Busy;
    if (!same(seen,read(dir,index))) return Status::Changed;
    File next{{Magic,1,Build,uint32_t(index+1),seen.data.body.revision+1,now,before},{}};
    if (!digest(next.body,next.sha) || !valid(next,index)) return Status::Failed;
    const auto tmp=dir/(L".staging-"+std::to_wstring(GetCurrentProcessId())+L"-"+
                        std::to_wstring(GetTickCount64())+L".tmp");
    bool written=false;
    {
        Handle h(CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
        if (!h) return Status::Failed;
        DWORD n=0;
        written=WriteFile(h.h,&next,sizeof next,&n,nullptr) && n==sizeof next && FlushFileBuffers(h.h);
    }
    const auto discard=[&](Status error) {
        if (plainTree(dir)) DeleteFileW(tmp.c_str());
        return error;
    };
    const Slot expected{Status::Valid,next};
    if (!written || !same(expected,readAt(tmp,index))) return discard(Status::Failed);
    if (!same(seen,read(dir,index))) return discard(Status::Changed);
    const DWORD flags=MOVEFILE_WRITE_THROUGH | (seen.status==Status::Valid ? MOVEFILE_REPLACE_EXISTING : 0);
    if (!MoveFileExW(tmp.c_str(),path.c_str(),flags)) return discard(Status::Failed);
    return same(expected,read(dir,index)) ? Status::Valid : Status::Uncertain;
}
} // namespace studio
