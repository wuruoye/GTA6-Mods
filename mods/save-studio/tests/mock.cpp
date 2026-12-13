// 测试专用：仅承接候选的 6 个调用，不读取游戏、不与任何运行中进程通信。
#define NOMINMAX
#define VICEHOOK_BUILDING
#include "main.h"
#include "sim.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdlib>

Sim s;
Sim* sim(){return &s;}
static uint64_t op, args[16], result[16];
static size_t count;
static void check(bool b){if (!b) std::abort();}
void nativeInit(uint64_t id) {op=id; count=0; std::memset(result,0,sizeof result);}
BOOL nativeExists(uint64_t id) {return id!=s.missing;}
void nativePush64(uint64_t cell) {check(count<16); args[count++]=cell;}
uint64_t* nativeCall() {
    ++s.calls;
    check(op!=s.missing);
    switch (op) {
        case 0x6471F11FF69D8A77: result[0]=s.owner; break;
        case 0xC2AFEF69CD5E1C47: result[0]=222; break;
        case 0xE14D40F7F7B2B95D: result[0]=0x072B3FF4; break;
        case 0x3D4E6E6637D30DF7: result[0]=21; break;
        case 0x47DC2440B1E9DDCE: result[0]=35; break;
        case 0xE5D157829F6B52FE: result[0]=s.vehicle?95:0;break;
        case 0x6C660BB25792A0F9: {
            check(count==3); Vector3 p{s.x,s.y,s.z,0}; std::memcpy(result,&p,sizeof p); break;
        }
        case 0x91D0AAF83DCF226A: {
            float h=1.4f; std::memcpy(result,&h,sizeof h); break;
        }
        case 0x3374F13934AF2850:
            check(count==4 && args[2] && args[3]);
            *reinterpret_cast<float*>(args[2])=.18f; *reinterpret_cast<float*>(args[3])=.35f;
            result[0]=s.project;break;
        case 0xD1F0E9882BD42914:
        case 0x0430B50DC8065BD9:
        case 0xB7CB1BED799F158E: result[0]=s.blocked!=op; break;
        case 0x6F9A64F38E2B40A7:
        case 0xAD6886E212DF34E0:
        case 0x787C014AF7A11514:
        case 0x18AFB44582A4E077:
        case 0x53BB98DC221A3EDA:
        case 0xB68DFF497791C813:
        case 0x0E3B205C046D5EFD:
        case 0xA7E3A4AAB81B1688:
        case 0x7F07AEBCA854B5CF: result[0]=s.blocked==op;break;
        default: s.unknown=op; std::abort(); // 新增任何非白名单的游戏访问都必须先审查。
    }
    return result;
}
void drawRect(float x,float y,float w,float h,uint32_t) {
    check(x>=0 && y>=0 && w>0 && h>0 && x+w<=1 && y+h<=1);
    ++s.rect;
}
void drawText(const char* text,float x,float y,float height,uint32_t,int align) {
    check(text && x>0 && y>0 && x<1 && y<1 && height>0 && align==1);
    ++s.text;
    snprintf(s.HUD,sizeof s.HUD,"%s",text);
}
