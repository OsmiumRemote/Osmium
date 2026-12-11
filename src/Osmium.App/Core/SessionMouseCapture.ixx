module;
#include <windows.h>
#include <commctrl.h>

export module Osmium.Core.SessionMouseCapture;

import std;
import Osmium.Core.EmbeddedClientSession;
import Osmium.Core.NativeEngineApi;

export namespace Osmium::Core
{
    // Lives on the session window dispatcher. No background input registration.
    class SessionMouseCapture final
    {
    public:
        SessionMouseCapture() = default;
        ~SessionMouseCapture() { Release(); }
        SessionMouseCapture(SessionMouseCapture const&) = delete;
        SessionMouseCapture& operator=(SessionMouseCapture const&) = delete;

        bool Active() const noexcept { return window_ != nullptr; }

        static bool IsForeground(void* window) noexcept
        {
            const auto hwnd = static_cast<HWND>(window);
            return hwnd && GetForegroundWindow() == hwnd && IsWindowVisible(hwnd) && !IsIconic(hwnd);
        }

        static bool AnyButtonDown() noexcept
        {
            constexpr std::array keys{VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};
            return std::ranges::any_of(keys, [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; });
        }

        static std::optional<std::pair<int, int>> CursorInClient(void* window) noexcept
        {
            const auto hwnd = static_cast<HWND>(window);
            POINT point{};
            if (!IsForeground(window) || !GetCursorPos(&point) || GetAncestor(WindowFromPoint(point), GA_ROOT) != hwnd ||
                !ScreenToClient(hwnd, &point)) return std::nullopt;
            return std::pair{static_cast<int>(point.x), static_cast<int>(point.y)};
        }

        static bool MoveCursorInClient(void* window, int x, int y) noexcept
        {
            const auto hwnd = static_cast<HWND>(window);
            POINT point{x, y};
            return IsForeground(window) && ClientToScreen(hwnd, &point) &&
                GetAncestor(WindowFromPoint(point), GA_ROOT) == hwnd && SetCursorPos(point.x, point.y);
        }

        static bool KeyDown(int key) noexcept { return (GetKeyState(key) & 0x8000) != 0; }

        static std::uint16_t ExactVirtualKey(std::uint16_t key, std::uint16_t scan) noexcept
        {
            if (key != VK_SHIFT && key != VK_CONTROL && key != VK_MENU) return key;
            const auto mapped = MapVirtualKeyW(scan, MAPVK_VSC_TO_VK_EX);
            return mapped ? static_cast<std::uint16_t>(mapped) : key;
        }

        bool Capture(void* window, int clientX, int clientY, std::shared_ptr<EmbeddedClientSession> session,
            int quarterTurns, bool swapButtons, bool reverseScroll)
        {
            if (Active() || !session || session->StopRequested() || session->ViewOnly() ||
                !IsForeground(window) || AnyButtonDown()) return false;
            const auto hwnd = static_cast<HWND>(window);
            POINT center{clientX, clientY};
            if (!ClientToScreen(hwnd, &center) || GetAncestor(WindowFromPoint(center), GA_ROOT) != hwnd) return false;

            // Raw input registration is process-wide. Do not replace another window's registration.
            UINT count{};
            if (GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE)) == static_cast<UINT>(-1)) return false;
            std::vector<RAWINPUTDEVICE> registered(count);
            if (count && GetRegisteredRawInputDevices(registered.data(), &count, sizeof(RAWINPUTDEVICE)) == static_cast<UINT>(-1)) return false;
            for (auto const& device : registered)
            {
                if (device.usUsagePage != 1 || device.usUsage != 2) continue;
                if (device.hwndTarget != hwnd) return false;
                previousRegistration_ = device;
                break;
            }

            if (!SetWindowSubclass(hwnd, &Subclass, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this)))
            {
                previousRegistration_.reset();
                return false;
            }
            window_ = hwnd;
            session_ = std::move(session);
            rotation_ = quarterTurns;
            swapButtons_ = swapButtons;
            reverseScroll_ = reverseScroll;
            RAWINPUTDEVICE device{1, 2, 0, hwnd};
            if (!RegisterRawInputDevices(&device, 1, sizeof(device)))
            {
                Release();
                return false;
            }
            registered_ = true;
            clip_ = {center.x, center.y, center.x + 1, center.y + 1};
            if (!ClipCursor(&clip_))
            {
                Release();
                return false;
            }
            clipped_ = true;
            if (!SetTimer(hwnd, reinterpret_cast<UINT_PTR>(this), 8, nullptr))
            {
                Release();
                return false;
            }
            try
            {
                session_->Invoke<decltype(&Osmium_ClientSetMouseMotionMode)>("Osmium_ClientSetMouseMotionMode", 0);
                return true;
            }
            catch (...) { Release(); return false; }
        }

        void Release() noexcept
        {
            auto hwnd = std::exchange(window_, nullptr);
            if (!hwnd) return;
            KillTimer(hwnd, reinterpret_cast<UINT_PTR>(this));
            RemoveWindowSubclass(hwnd, &Subclass, reinterpret_cast<UINT_PTR>(this));
            if (clipped_)
            {
                RECT current{};
                if (GetClipCursor(&current) && EqualRect(&current, &clip_)) ClipCursor(nullptr);
            }
            clipped_ = false;
            if (registered_)
            {
                // A different window may have registered the mouse while this window was active.
                // Only restore the registration if it still belongs to us.
                try
                {
                    UINT count{};
                    if (GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE)) != static_cast<UINT>(-1))
                    {
                        std::vector<RAWINPUTDEVICE> devices(count);
                        if (count && GetRegisteredRawInputDevices(devices.data(), &count, sizeof(RAWINPUTDEVICE)) != static_cast<UINT>(-1))
                        {
                            for (auto const& device : devices)
                            {
                                if (device.usUsagePage != 1 || device.usUsage != 2 || device.hwndTarget != hwnd) continue;
                                RAWINPUTDEVICE restore = previousRegistration_.value_or(RAWINPUTDEVICE{1, 2, RIDEV_REMOVE, nullptr});
                                RegisterRawInputDevices(&restore, 1, sizeof(restore));
                                break;
                            }
                        }
                    }
                }
                catch (...) {}
            }
            registered_ = false;
            previousRegistration_.reset();
            dx_ = dy_ = 0;
            if (auto session = std::exchange(session_, {}))
            {
                try
                {
                    session->Invoke<decltype(&Osmium_ClientReleaseHeldInput)>("Osmium_ClientReleaseHeldInput", 0);
                    session->Invoke<decltype(&Osmium_ClientSetMouseMotionMode)>("Osmium_ClientSetMouseMotionMode", 1);
                }
                catch (...) {}
            }
        }

    private:
        static LRESULT CALLBACK Subclass(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam,
            UINT_PTR id, DWORD_PTR context) noexcept
        {
            auto& self = *reinterpret_cast<SessionMouseCapture*>(context);
            try
            {
                if (message == WM_NCDESTROY || message == WM_CANCELMODE ||
                    (message == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE) ||
                    (message == WM_ACTIVATEAPP && !wParam) || (message == WM_SIZE && wParam == SIZE_MINIMIZED))
                {
                    self.Release();
                }
                else if (message == WM_INPUT && GET_RAWINPUT_CODE_WPARAM(wParam) == RIM_INPUT)
                {
                    if (!IsForeground(hwnd) || !self.session_ || self.session_->StopRequested()) self.Release();
                    else self.ReadRaw(reinterpret_cast<HRAWINPUT>(lParam));
                    // The system requires DefWindowProc for foreground WM_INPUT cleanup.
                }
                else if (message == WM_TIMER && wParam == id)
                {
                    if (!IsForeground(hwnd) || !self.session_ || self.session_->StopRequested()) self.Release();
                    else self.Flush();
                    return 0;
                }
                else if (message == WM_SETCURSOR && self.Active() && IsForeground(hwnd))
                {
                    SetCursor(nullptr);
                    return TRUE;
                }
            }
            catch (...) { self.Release(); }
            return DefSubclassProc(hwnd, message, wParam, lParam);
        }

        void ReadRaw(HRAWINPUT input)
        {
            RAWINPUT raw{};
            UINT size = sizeof(raw);
            const auto received = GetRawInputData(input, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER));
            if (received == static_cast<UINT>(-1) || received < sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE) ||
                raw.header.dwType != RIM_TYPEMOUSE) return;
            auto const& mouse = raw.data.mouse;
            if (!(mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
            {
                dx_ += mouse.lLastX;
                dy_ += mouse.lLastY;
            }
            const auto flags = mouse.usButtonFlags;
            if (!flags) return;
            // Flush motion before button or wheel events, preserving input order.
            Flush();
            struct ButtonMapping
            {
                USHORT down;
                USHORT up;
                std::uint8_t button;
            };
            constexpr std::array<ButtonMapping, 5> buttons{{
                {RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_LEFT_BUTTON_UP, 1},
                {RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_UP, 2},
                {RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_UP, 3},
                {RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_4_UP, 4},
                {RI_MOUSE_BUTTON_5_DOWN, RI_MOUSE_BUTTON_5_UP, 5}
            }};
            for (auto [down, up, button] : buttons)
            {
                if (swapButtons_ && (button == 1 || button == 3)) button = button == 1 ? 3 : 1;
                if (flags & down) session_->Invoke<decltype(&Osmium_ClientSendMouseButton)>("Osmium_ClientSendMouseButton", button, 1);
                if (flags & up) session_->Invoke<decltype(&Osmium_ClientSendMouseButton)>("Osmium_ClientSendMouseButton", button, 0);
            }
            const auto wheel = static_cast<std::int16_t>(mouse.usButtonData);
            if (flags & RI_MOUSE_WHEEL)
            {
                const auto y = reverseScroll_ ? std::clamp(-static_cast<int>(wheel), -32768, 32767) : wheel;
                session_->Invoke<decltype(&Osmium_ClientSendMouseWheel)>("Osmium_ClientSendMouseWheel", std::int16_t{}, static_cast<std::int16_t>(y));
            }
            if (flags & RI_MOUSE_HWHEEL)
                session_->Invoke<decltype(&Osmium_ClientSendMouseWheel)>("Osmium_ClientSendMouseWheel", wheel, std::int16_t{});
        }

        void Flush()
        {
            if (dx_ == 0 && dy_ == 0) return;
            auto x = static_cast<float>(std::exchange(dx_, 0.0));
            auto y = static_cast<float>(std::exchange(dy_, 0.0));
            switch (rotation_ & 3)
            {
            case 1: { auto old = x; x = y; y = -old; break; }
            case 2: x = -x; y = -y; break;
            case 3: { auto old = x; x = -y; y = old; break; }
            }
            session_->Invoke<decltype(&Osmium_ClientSendMouseMove)>("Osmium_ClientSendMouseMove", 0, x, y);
        }

        HWND window_{};
        RECT clip_{};
        bool registered_{}, clipped_{}, swapButtons_{}, reverseScroll_{};
        int rotation_{};
        double dx_{}, dy_{};
        std::optional<RAWINPUTDEVICE> previousRegistration_;
        std::shared_ptr<EmbeddedClientSession> session_;
    };
}
