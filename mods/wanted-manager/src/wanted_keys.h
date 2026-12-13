#pragma once
#include <windows.h>

namespace wanted {
enum class Command { None, Stop, Clear };

// 停止只看完整组合，不要求 End 的按下沿。清星严格要求先在前台、菜单外松开再按。
struct Keys {
    bool armed = false, stopHeld = false;

    Command sample(bool focus, bool ctrlShift, bool stopDown, bool clearDown, bool allowClear = true) {
        if (!focus) {
            armed = stopHeld = false;
            return Command::None;
        }
        const bool stop = ctrlShift && stopDown;
        const bool newStop = stop && !stopHeld;
        stopHeld = stop;
        if (!allowClear || stopDown) {
            armed = false;
            return newStop ? Command::Stop : Command::None;
        }
        const bool clear = armed && ctrlShift && clearDown;
        armed = !clearDown;
        return clear ? Command::Clear : Command::None;
    }
};
} // namespace wanted
