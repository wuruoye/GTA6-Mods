#define NOMINMAX
#include <windows.h>
#include <cstring>
#include <cstdio>
#include "kerosene_addon.h"
extern "C" int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1*);
extern "C" int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1*);
int main(int argc, char** argv) {
    if (argc!=3 || GetModuleHandleW(L"ViceHook.dll")!=nullptr) return 1;
    KeroseneAddonInfoV1 info{};
    if (kerosene_addon_info(nullptr)!=KEROSENE_BAD_ARG) return 2;
    info.size=sizeof(info)-1;
    if (kerosene_addon_info(&info)!=KEROSENE_BAD_ARG) return 3;
    info.size=sizeof(info);
    if (kerosene_addon_info(&info)!=KEROSENE_OK) return 4;
    if (info.abi_major!=KEROSENE_ADDON_ABI_MAJOR || info.abi_minor!=1 ||
        std::strcmp(info.id,argv[1]) || std::strcmp(info.version,argv[2])) return 5;
    KeroseneApiV1 api{};
    api.size=sizeof(api)-1;
    if (kerosene_addon_init(nullptr)!=KEROSENE_UNSUPPORTED_ABI ||
        kerosene_addon_init(&api)!=KEROSENE_UNSUPPORTED_ABI) return 6;
    if (GetModuleHandleW(L"ViceHook.dll")!=nullptr) return 7;
    std::printf("PASS: %s %s ABI %u.%u: metadata + reject null / short structs; ViceHook not loaded\n",
               info.id, info.version, unsigned(info.abi_major), unsigned(info.abi_minor));
    return 0;
}