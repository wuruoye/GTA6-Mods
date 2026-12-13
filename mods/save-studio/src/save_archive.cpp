// 仅由用户选择已导出的副本。无自动发现、自动加载、游戏路径和原档写回功能。
#include "snapshot_store.h"
#include <shobjidl.h>
#include <wrl/client.h>
#include <array>
#include <stdexcept>
#include <vector>
#include <functional>
#include <cwctype>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

// 异常类型出现在 MSVC RTTI 中。具名空间可避免把构建目录哈希编入二进制。
namespace save_archive {
struct Failure {const wchar_t* reason;};
}
namespace {
using save_archive::Failure;
using namespace studio;
using Microsoft::WRL::ComPtr;
using W=std::wstring;
constexpr wchar_t Inbox[]=L"副本收件箱", Vault[]=L"历史归档", Title[]=L"存档管理  ·  离线副本";
constexpr wchar_t Usage[]=L"只接受主动选出的 v数字 文件夹，例如 v42。请先将已导出的副本放进同级「副本收件箱」。";
constexpr size_t MaxSize=32u*1024u*1024u;
constexpr const wchar_t* Files[]={L"0",L"1",L"manifest"};
void require(bool ok,const wchar_t* msg){if (!ok) throw Failure{msg};}
struct HandleSet {
    HANDLE data[3]={INVALID_HANDLE_VALUE,INVALID_HANDLE_VALUE,INVALID_HANDLE_VALUE};
    ~HandleSet(){for (auto h:data) if (h!=INVALID_HANDLE_VALUE) CloseHandle(h);}
    HandleSet()=default;
    HandleSet(const HandleSet&)=delete;
};
struct Bundle {
    std::array<DWORD,3> size{};
    std::vector<unsigned char> bytes;
    W hash;
};
fs::path base() {
    wchar_t exe[1024]{};
    DWORD n=GetModuleFileNameW(nullptr,exe,1024);
    require(n && n<1024,L"不能核对工具位置。");
    const auto root=fs::path(exe).parent_path();
    require(root.filename()==L"save" && plainTree(root) && plainTree(root/Inbox),
            L"请在合集的 save 目录运行，确保「副本收件箱」存在且是本地普通目录。");
    return root;
}
bool version(const W& name) {
    return name.size()>=2 && name.size()<=19 && name[0]==L'v' && name[1]!=L'0' &&
        name.find_first_not_of(L"0123456789",1)==W::npos;
}
bool sha(const W& s) {
    return s.size()==64 && s.find_first_not_of(L"0123456789abcdef")==W::npos;
}
bool archiveName(const W& s) {
    auto sep=s.find(L'-');
    return sep!=W::npos && version(s.substr(0,sep)) && sha(s.substr(sep+1));
}
void verifyNames(const fs::path& folder) {
    int count=0;
    for (const auto& f:fs::directory_iterator(folder)) {
        auto name=f.path().filename();
        require(name==Files[0] || name==Files[1] || name==Files[2],L"请选只含 0、1、manifest 的副本目录。");
        ++count;
    }
    require(count==3,L"副本不完整。需要文件 0、1、manifest。");
}
Bundle inspect(const fs::path& folder,HandleSet& handles) {
    require(plainTree(folder),L"副本路径无效，拒绝链接和网络盘。");
    verifyNames(folder);
    Bundle b;
    for (int i=0;i<3;++i) {
        auto path=folder/Files[i];
        HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
        require(h!=INVALID_HANDLE_VALUE,L"文件不可读或正在写入，未归档。");
        handles.data[i]=h;
        BY_HANDLE_FILE_INFORMATION info{};
        require(GetFileInformationByHandle(h,&info) && info.nNumberOfLinks==1 &&
                !(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)),
                L"拒绝目录、文件链接和硬链接。");
        DWORD n=info.nFileSizeLow;
        require(!info.nFileSizeHigh && (i==0 ? n>=384 && n<=MaxSize : i==1 ? n==296 : n==62),
                L"文件大小与已知格式不符。");
        size_t start=b.bytes.size();
        b.bytes.resize(start+n);
        DWORD read=0;
        require(ReadFile(h,b.bytes.data()+start,n,&read,nullptr) && read==n,L"副本读取不完整。");
        b.size[i]=n;
    }
    const auto* header=b.bytes.data()+b.size[0];
    const auto* manifest=header+b.size[1];
    uint32_t length=0;
    memcpy(&length,header+4,4);
    require(!memcmp(b.bytes.data(),"ASAV",4) && length==b.size[0],L"主文件格式或头部长度不符。");
    require(!memcmp(manifest+4,"SARC0015",8) && !memcmp(manifest+16,"SARC0015",8),
            L"当前只支持已导出的 SARC0015 自动档副本。");
    unsigned char sum[32]{};
    require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,b.bytes.data(),ULONG(b.bytes.size()),sum,32)>=0,
            L"不能生成摘要，未归档。");
    static const wchar_t* digits=L"0123456789abcdef";
    for (auto ch:sum) {b.hash+=digits[ch>>4];b.hash+=digits[ch&15];}
    return b;
}
void publish(const fs::path& root,const W& ver,const W& expected) {
    require(version(ver) && sha(expected),Usage);
    const auto from=root/Inbox/ver;
    HandleSet handles;
    const auto b=inspect(from,handles);
    require(b.hash==expected,L"副本与预览摘要或给定原始摘要不符，未归档。");
    const auto vault=root/Vault;
    require(CreateDirectoryW(vault.c_str(),nullptr) || GetLastError()==ERROR_ALREADY_EXISTS,L"不能建立归档目录。");
    require(plainTree(vault),L"归档目录无效，拒绝链接。");
    const auto to=vault/(ver+L"-"+b.hash);
    require(GetFileAttributesW(to.c_str())==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND,
            L"同名归档已存在或不可访问，未覆盖。可重新选择该归档做校验。");
    auto tmp=vault/(L".staging-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    require(CreateDirectoryW(tmp.c_str(),nullptr)!=FALSE,L"不能新建临时归档，未操作原文件。");
    int made=0;
    try {
        size_t offset=0;
        for (int i=0;i<3;++i) {
            require(plainTree(tmp),L"临时目录发生变化，停止归档。");
            Handle h(CreateFileW((tmp/Files[i]).c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
            require(bool(h),L"不能创建新文件，未覆盖已有文件。");
            ++made;
            DWORD n=0;
            require(WriteFile(h.h,b.bytes.data()+offset,b.size[i],&n,nullptr) && n==b.size[i] && FlushFileBuffers(h.h),
                    L"写入失败，请检查权限和可用磁盘空间。");
            offset+=n;
        }
        {
            HandleSet copy;
            const auto staged=inspect(tmp,copy);
            require(staged.hash==b.hash && staged.size==b.size && staged.bytes==b.bytes,L"新副本校验失败，未发布。");
        }
        verifyNames(from);
        require(plainTree(tmp) && plainTree(from) && MoveFileExW(tmp.c_str(),to.c_str(),MOVEFILE_WRITE_THROUGH),
                L"归档目标冲突或路径已变更，未覆盖。");
    } catch (...) {
        if (plainTree(tmp)) {
            for (int i=0;i<made;++i) DeleteFileW((tmp/Files[i]).c_str());
            RemoveDirectoryW(tmp.c_str());
        }
        throw;
    }
    HandleSet finalFiles;
    require(inspect(to,finalFiles).hash==b.hash,L"新目录已创建但未通过最终校验，请勿使用。原副本未改动。");
}

W preview(const fs::path& root,const W& part,bool archived,const W& expected=L"") {
    require(archived?archiveName(part):version(part),Usage);
    HandleSet held;
    auto b=inspect(root/(archived?Vault:Inbox)/part,held);
    const auto original=archived ? part.substr(part.find(L'-')+1) : expected;
    require(original.empty() || b.hash==original,L"与给定的原始摘要不符，文件未改动。");
    return b.hash;
}
void cli(const fs::path& root,int argc,wchar_t** argv,W& out) {
    require(argc==3 || argc==4,L"参数：--preview v数字 [小写SHA256]，--archive v数字 小写SHA256，--verify v数字-小写SHA256。");
    W mode=argv[1], name=argv[2], hash=argc==4?argv[3]:L"";
    if (argc==4) require(sha(hash),L"摘要应为 64 个小写十六进制字符。");
    if (mode==L"--preview") out=preview(root,name,false,hash);
    else if (mode==L"--verify" && argc==3) out=preview(root,name,true);
    else if (mode==L"--archive" && argc==4) {publish(root,name,hash);out=name+L"-"+hash;}
    else throw Failure{L"拒绝未知指令或缺少摘要。默认仅预览。"};
}
void interactive(const fs::path& root) {
    require(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE)),L"文件选择窗口不可用。");
    struct Guard {~Guard(){CoUninitialize();}} guard;
    ComPtr<IFileOpenDialog> dialog; ComPtr<IShellItem> start,choice;
    auto startDir=(root/Inbox).wstring();
    require(SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog))) &&
            SUCCEEDED(SHCreateItemFromParsingName(startDir.c_str(),nullptr,IID_PPV_ARGS(&start))),
            L"无法打开副本收件箱。");
    dialog->SetOptions(FOS_PICKFOLDERS|FOS_PATHMUSTEXIST|FOS_FORCEFILESYSTEM|FOS_DONTADDTORECENT|FOS_NODEREFERENCELINKS);
    dialog->SetFolder(start.Get());
    dialog->SetTitle(L"选择「副本收件箱」内的 v数字，或「历史归档」内的一份归档");
    dialog->SetOkButtonLabel(L"仅检查");
    auto r=dialog->Show(nullptr);
    if (r==HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
    PWSTR path=nullptr;
    require(SUCCEEDED(r) && SUCCEEDED(dialog->GetResult(&choice)) &&
            SUCCEEDED(choice->GetDisplayName(SIGDN_FILESYSPATH,&path)),L"无法取得副本路径。");
    const fs::path picked(path);
    CoTaskMemFree(path);
    const W name=picked.filename().wstring();
    const bool archived=picked.parent_path()==root/Vault;
    require(archived || picked.parent_path()==root/Inbox,Usage);
    const W hash=preview(root,name,archived);
    if (archived) {
        MessageBoxW(nullptr,L"文件结构与归档时的 SHA-256 相符。\n没有改动文件。",Title,MB_OK|MB_ICONINFORMATION);
        return;
    }
    W message=L"副本 "+name+L"  ·  三个文件的结构和长度相符。\n\n"
        L"SHA-256（0、1、manifest 顺序拼接）\n"+hash+L"\n\n"
        L"没有原始摘要时，无法确认内容从未损坏。此检查也不能保证游戏可载入。\n\n"
        L"是否另存到「历史归档」？不会覆盖副本，也不会写入游戏。";
    if (MessageBoxW(nullptr,message.c_str(),Title,MB_ICONQUESTION|MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
    publish(root,name,hash);
    MessageBoxW(nullptr,(L"新归档已逐字节核对。\n\n位置：历史归档\\"+name+L"-"+hash).c_str(),
                Title,MB_ICONINFORMATION|MB_OK);
}
void line(const W& value) {
    auto text=fs::path(value+L"\r\n").u8string();
    DWORD n=0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),text.data(),DWORD(text.size()),&n,nullptr);
}
} // namespace

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    int argc=0;
    auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if (!argv || argc<1) return 2;
    const bool gui=argc==1;
    W msg;
    int code=0;
    try {
        auto root=base();
        if (gui) interactive(root);
        else cli(root,argc,argv,msg);
    } catch (Failure f) {code=1;msg=f.reason;}
      catch (...) {code=2;msg=L"检查或归档失败。请检查目录权限、占用和磁盘空间；没有写回原存档。";}
    LocalFree(argv);
    if (!gui) line(msg);
    else if (code) MessageBoxW(nullptr,msg.c_str(),Title,MB_OK|MB_ICONWARNING);
    return code;
}
