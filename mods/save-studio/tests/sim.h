#pragma once
#include <cstdint>

struct Sim {
    float x=125, y=-403, z=17;
    uint64_t missing=0, blocked=0, unknown=0, calls=0, owner=44;
    bool vehicle=false, project=true, clean=true;
    int text=0, rect=0;
    char HUD[128]{};
};
#ifdef VICEHOOK_BUILDING
extern "C" __declspec(dllexport) Sim* sim();
#else
extern "C" __declspec(dllimport) Sim* sim();
#endif
