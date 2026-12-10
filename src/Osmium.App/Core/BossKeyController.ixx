module;

#include <windows.h>
#include <commctrl.h>

export module Osmium.Core.BossKeyController;

import std;

export namespace Osmium::Core
{
    class BossKeyController final
    {
    public:
        using Callback = void (*)(void*) noexcept;

        BossKeyController(void* window, void* context, Callback callback) noexcept
            : window_(static_cast<HWND>(window)), context_(context), callback_(callback)
        {
            if (window_ && IsWindow(window_))
                attached_ = SetWindowSubclass(window_, &Subclass, reinterpret_cast<UINT_PTR>(this),
                    reinterpret_cast<DWORD_PTR>(this)) != FALSE;
        }

        BossKeyController(BossKeyController const&) = delete;
        BossKeyController& operator=(BossKeyController const&) = delete;

        ~BossKeyController() { Reset(); }

        bool TryRegister(std::uint32_t modifiers, std::uint32_t key) noexcept
        {
            if (!attached_ || !IsValid(modifiers, key)) return false;
            const std::uint32_t shortcut = (modifiers << 16) | key;
            if (shortcut == shortcut_.load(std::memory_order_acquire) && registration_) return true;
            const int next = registration_ == FirstId ? SecondId : FirstId;
            if (!RegisterHotKey(window_, next, modifiers | ModNoRepeat, key)) return false;
            if (registration_) UnregisterHotKey(window_, registration_);
            registration_ = next;
            shortcut_.store(shortcut, std::memory_order_release);
            return true;
        }

        bool Matches(std::uint16_t key, std::uint32_t modifiers) const noexcept
        {
            return shortcut_.load(std::memory_order_acquire) == ((modifiers << 16) | key);
        }

        // Invoke on the window thread; the remote keyboard hook dispatches here through its queue.
        void Trigger() const noexcept
        {
            if (attached_ && callback_) callback_(context_);
        }

        static bool IsValid(std::uint32_t modifiers, std::uint32_t key) noexcept
        {
            if (modifiers == 0 || modifiers > 15) return false;
            const bool ordinary = (key >= 0x30 && key <= 0x39) || (key >= 0x41 && key <= 0x5A);
            const bool function = key >= 0x70 && key <= 0x87;
            if (!ordinary && !function) return false;
            return !(modifiers == 7 && (key == 'M' || key == 'Q' || key == 'F' || key == 'O' || key == 'I'));
        }

        static std::uint32_t ReadModifiers() noexcept
        {
            return ((GetAsyncKeyState(VK_MENU) < 0) ? ModAlt : 0) |
                ((GetAsyncKeyState(VK_CONTROL) < 0) ? ModControl : 0) |
                ((GetAsyncKeyState(VK_SHIFT) < 0) ? ModShift : 0) |
                ((GetAsyncKeyState(VK_LWIN) < 0 || GetAsyncKeyState(VK_RWIN) < 0) ? ModWin : 0);
        }

        static std::wstring Format(std::uint32_t modifiers, std::uint32_t key)
        {
            if (!IsValid(modifiers, key)) return L"Ctrl+Alt+Shift+B";
            std::wstring result;
            const auto append = [&](std::wstring_view part)
            {
                if (!result.empty()) result += L"+";
                result += part;
            };
            if (modifiers & ModControl) append(L"Ctrl");
            if (modifiers & ModAlt) append(L"Alt");
            if (modifiers & ModShift) append(L"Shift");
            if (modifiers & ModWin) append(L"Win");
            if ((key >= 0x30 && key <= 0x39) || (key >= 0x41 && key <= 0x5A))
            {
                const wchar_t character = static_cast<wchar_t>(key);
                append(std::wstring_view(&character, 1));
            }
            else
            {
                constexpr std::array<std::wstring_view, 24> functionKeys{
                    L"F1", L"F2", L"F3", L"F4", L"F5", L"F6", L"F7", L"F8",
                    L"F9", L"F10", L"F11", L"F12", L"F13", L"F14", L"F15", L"F16",
                    L"F17", L"F18", L"F19", L"F20", L"F21", L"F22", L"F23", L"F24"};
                if (key >= 0x70 && key <= 0x87) append(functionKeys[key - 0x70]);
                else append(L"");
            }
            return result;
        }

        void Reset() noexcept
        {
            if (!attached_) return;
            if (registration_) UnregisterHotKey(window_, registration_);
            registration_ = 0;
            shortcut_.store(0, std::memory_order_release);
            RemoveWindowSubclass(window_, &Subclass, reinterpret_cast<UINT_PTR>(this));
            attached_ = false;
        }

    private:
        static constexpr int FirstId = 0x4111;
        static constexpr int SecondId = 0x4112;
        static constexpr std::uint32_t ModAlt = 0x1;
        static constexpr std::uint32_t ModControl = 0x2;
        static constexpr std::uint32_t ModShift = 0x4;
        static constexpr std::uint32_t ModWin = 0x8;
        static constexpr std::uint32_t ModNoRepeat = 0x4000;

        static LRESULT CALLBACK Subclass(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
            UINT_PTR, DWORD_PTR data) noexcept
        {
            auto* self = reinterpret_cast<BossKeyController*>(data);
            if (!self) return DefSubclassProc(window, message, wParam, lParam);
            if (message == WM_HOTKEY && self->registration_ &&
                static_cast<int>(wParam) == self->registration_)
            {
                if (self->callback_) self->callback_(self->context_);
                return 0;
            }
            if (message == WM_NCDESTROY)
            {
                self->Reset();
                return DefSubclassProc(window, message, wParam, lParam);
            }
            return DefSubclassProc(window, message, wParam, lParam);
        }

        HWND window_{};
        void* context_{};
        Callback callback_{};
        int registration_{};
        // RemoteSessionWindow reads this packed shortcut from its dedicated hook thread.
        std::atomic<std::uint32_t> shortcut_{};
        bool attached_{};
    };
}
