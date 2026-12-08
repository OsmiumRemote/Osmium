module;

#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>

module Osmium.UI.Shell.TrayIconController;

import std;
import winrt_base;
import Osmium.Core.LocalizationService;

namespace Osmium::UI::Shell
{
    namespace
    {
        constexpr wchar_t WindowClass[] = L"Osmium.TrayIcon";
        constexpr UINT TrayMessage = WM_APP + 1;
        constexpr UINT IconId = 1;
        constexpr GUID IconGuid{ 0x92d7c40a, 0x523d, 0x47e6, { 0xa4, 0xf1, 0xb6, 0x9b, 0x08, 0xc2, 0x51, 0x73 } };

        enum MenuCommand : UINT { Open = 1, AutoStart, Disconnect, Exit };
    }

    struct TrayIconController::Impl final
    {
        Impl(std::filesystem::path const& iconPath, TrayActions callbacks) : actions(std::move(callbacks))
        {
            const auto module = GetModuleHandleW(nullptr);
            const WNDCLASSW windowClass{ .lpfnWndProc = WindowProc, .hInstance = module, .lpszClassName = WindowClass };
            if (!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) winrt::throw_last_error();
            window = CreateWindowExW(0, WindowClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, module, this);
            if (!window) winrt::throw_last_error();

            icon = static_cast<HICON>(LoadImageW(nullptr, iconPath.c_str(), IMAGE_ICON,
                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_LOADFROMFILE));
            ownsIcon = icon != nullptr;
            if (!icon) icon = LoadIconW(module, L"IDI_OSMIUM");
            if (!icon) icon = LoadIconW(nullptr, IDI_APPLICATION);
        }

        ~Impl()
        {
            Remove();
            if (ownsIcon) DestroyIcon(icon);
        }

        NOTIFYICONDATAW NotifyData() const
        {
            NOTIFYICONDATAW data{};
            data.cbSize = sizeof(data);
            data.hWnd = window;
            data.uID = IconId;
            data.uFlags = NIF_GUID;
            data.guidItem = IconGuid;
            return data;
        }

        bool Show()
        {
            if (!window) return false;
            if (visible) return true;
            auto data = NotifyData();
            data.uFlags |= NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
            data.uCallbackMessage = TrayMessage;
            data.hIcon = icon;
            CopyTooltip(data);
            if (!Shell_NotifyIconW(NIM_ADD, &data)) return false;
            visible = true;
            data.uVersion = NOTIFYICON_VERSION_4;
            version4 = Shell_NotifyIconW(NIM_SETVERSION, &data) != FALSE;
            return true;
        }

        void Remove() noexcept
        {
            if (!window) return;
            if (visible)
            {
                auto data = NotifyData();
                Shell_NotifyIconW(NIM_DELETE, &data);
                visible = false;
            }
            DestroyWindow(window);
            window = nullptr;
        }

        void SetTooltip(std::wstring_view text)
        {
            tooltip = text;
            if (!visible) return;
            auto data = NotifyData();
            data.uFlags |= NIF_TIP | NIF_SHOWTIP;
            CopyTooltip(data);
            Shell_NotifyIconW(NIM_MODIFY, &data);
        }

        void CopyTooltip(NOTIFYICONDATAW& data) const
        {
            tooltip.copy(data.szTip, std::size(data.szTip) - 1);
        }

        void ShowMenu(POINT point)
        {
            if (menuOpen) return;
            const auto labelOpen = Core::LocalizationService::GetString(L"Tray_OpenMain");
            const auto labelAutoStart = Core::LocalizationService::GetString(L"Tray_AutoStart");
            const auto labelDisconnect = Core::LocalizationService::GetString(L"Tray_DisconnectHost");
            const auto labelExit = Core::LocalizationService::GetString(L"Tray_Exit");
            const bool autoStart = actions.GetAutoStart && actions.GetAutoStart();
            const auto menu = CreatePopupMenu();
            if (!menu) return;
            AppendMenuW(menu, MF_STRING, Open, labelOpen.c_str());
            SetMenuDefaultItem(menu, Open, FALSE);
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING | (autoStart ? MF_CHECKED : MF_UNCHECKED), AutoStart, labelAutoStart.c_str());
            AppendMenuW(menu, MF_STRING, Disconnect, labelDisconnect.c_str());
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, Exit, labelExit.c_str());
            SetForegroundWindow(window);
            menuOpen = true;
            const auto command = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, point.x, point.y, window, nullptr);
            menuOpen = false;
            DestroyMenu(menu);
            PostMessageW(window, WM_NULL, 0, 0);

            switch (command)
            {
            case Open: if (actions.OpenWindow) actions.OpenWindow(); break;
            case AutoStart: if (actions.SetAutoStart) actions.SetAutoStart(!autoStart); break;
            case Disconnect: if (actions.Disconnect) actions.Disconnect(); break;
            case Exit: if (actions.Exit) actions.Exit(); break;
            }
        }

        static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) noexcept
        {
            if (message == WM_NCCREATE)
            {
                const auto create = reinterpret_cast<CREATESTRUCTW const*>(lParam);
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
            }
            auto self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
            if (message == self->taskbarCreated && self->visible)
            {
                self->visible = false;
                self->Show();
                return 0;
            }
            if (message != TrayMessage) return DefWindowProcW(hwnd, message, wParam, lParam);

            try
            {
                switch (LOWORD(lParam))
                {
                case NIN_SELECT:
                case NIN_KEYSELECT:
                case WM_LBUTTONUP:
                    if (self->actions.OpenWindow) self->actions.OpenWindow();
                    break;
                case WM_CONTEXTMENU:
                    if (self->version4)
                    {
                        self->ShowMenu({ GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam) });
                        break;
                    }
                    [[fallthrough]];
                case WM_RBUTTONUP:
                    if (self->version4) break;
                    POINT point{};
                    if (GetCursorPos(&point)) self->ShowMenu(point);
                    break;
                }
            }
            catch (...)
            {
                OutputDebugStringW(L"Osmium tray action failed.\r\n");
            }
            return 0;
        }

        TrayActions actions;
        HWND window{};
        HICON icon{};
        std::wstring tooltip{ L"Osmium" };
        UINT taskbarCreated{ RegisterWindowMessageW(L"TaskbarCreated") };
        bool ownsIcon{};
        bool visible{};
        bool version4{};
        bool menuOpen{};
    };

    TrayIconController::TrayIconController(std::filesystem::path const& iconPath, TrayActions actions)
        : impl_(std::make_unique<Impl>(iconPath, std::move(actions)))
    {
    }

    TrayIconController::~TrayIconController() = default;

    void TrayIconController::Show()
    {
        if (impl_ && !impl_->Show()) winrt::throw_hresult(E_FAIL);
    }

    void TrayIconController::Remove() noexcept
    {
        if (impl_) impl_->Remove();
    }

    void TrayIconController::SetTooltip(std::wstring_view text)
    {
        if (impl_) impl_->SetTooltip(text);
    }
}
