#pragma once

#include "OsmiumCommon.h"

#include <algorithm>
#include <cmath>

namespace osmium
{
    inline INPUT MakeAbsoluteMouseInput(const RECT& disp, float normX, float normY, POINT& target)
    {
        constexpr double range = 65535.0;
        const int dispW = std::max(1L, disp.right - disp.left);
        const int dispH = std::max(1L, disp.bottom - disp.top);
        const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const int vw = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN));
        const int vh = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));
        const double x = disp.left + std::clamp<double>(normX, 0.0, 1.0) * std::max(1, dispW - 1);
        const double y = disp.top + std::clamp<double>(normY, 0.0, 1.0) * std::max(1, dispH - 1);
        target = {static_cast<LONG>(std::lround(x)), static_cast<LONG>(std::lround(y))};

        INPUT input{};
        input.type = INPUT_MOUSE;
        input.mi.dx = std::clamp(std::lround((x - vx) * range / std::max(1, vw - 1)), 0L, 65535L);
        input.mi.dy = std::clamp(std::lround((y - vy) * range / std::max(1, vh - 1)), 0L, 65535L);
        input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
        if (vx != 0 || vy != 0 || vw != dispW || vh != dispH || disp.left != 0 || disp.top != 0)
            input.mi.dwFlags |= MOUSEEVENTF_VIRTUALDESK;
        return input;
    }

    inline INPUT MakeMouseButtonInput(uint8_t button, bool isDown)
    {
        INPUT input{};
        input.type = INPUT_MOUSE;
        switch (button)
        {
        case 1: input.mi.dwFlags = isDown ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
            break;
        case 2: input.mi.dwFlags = isDown ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
            break;
        case 3: input.mi.dwFlags = isDown ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
            break;
        case 4: input.mi.dwFlags = isDown ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
            input.mi.mouseData = XBUTTON1;
            break;
        case 5: input.mi.dwFlags = isDown ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
            input.mi.mouseData = XBUTTON2;
            break;
        }
        return input;
    }

    inline bool SendMouseClickInput(uint8_t button, const INPUT* position = nullptr)
    {
        INPUT events[]{position ? *position : INPUT{}, MakeMouseButtonInput(button, true),
                       MakeMouseButtonInput(button, false)};
        if (events[1].mi.dwFlags == 0) return false;

        const UINT count = position ? 3 : 2;
        SetLastError(ERROR_SUCCESS);
        UINT sent = SendInput(count, events + (3 - count), sizeof(INPUT));
        if (sent == count - 1) sent += SendInput(1, &events[2], sizeof(INPUT));
        return sent == count;
    }
}
