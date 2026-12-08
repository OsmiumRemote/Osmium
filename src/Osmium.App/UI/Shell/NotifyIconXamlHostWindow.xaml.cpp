#include "XamlWorkaround.h"
#include "UI/Shell/NotifyIconXamlHostWindow.xaml.h"
#include "UI/Shell/NotifyIconXamlHostWindow.xaml.g.hpp"
#if __has_include("UI/Shell/NotifyIconXamlHostWindow.g.cpp")
#include "UI/Shell/NotifyIconXamlHostWindow.g.cpp"
#endif

import Osmium.Core.LocalizationService;

namespace winrt::Osmium::UI::Shell::implementation
{
    using Microsoft::UI::Xaml::RoutedEventArgs;
    using Windows::Foundation::IInspectable;
    using ::Osmium::Core::LocalizationService;

    void NotifyIconXamlHostWindow::Configure(hstring const& iconPath, TrayActions actions)
    {
        InitializeComponent();
        AppWindow().Hide();
        actions_ = std::move(actions);
        TrayIcon().Guid({ 0x92d7c40a, 0x523d, 0x47e6, { 0xa4, 0xf1, 0xb6, 0x9b, 0x08, 0xc2, 0x51, 0x73 } });
        TrayIcon().IconFile(iconPath);
    }

    void NotifyIconXamlHostWindow::Show()
    {
        if (removed_ || shown_) return;
        TrayIcon().Show();
        shown_ = true;
    }

    void NotifyIconXamlHostWindow::Remove() noexcept
    {
        if (removed_) return;
        removed_ = true;
        actions_ = {};
        try
        {
            // Show can throw after WinUIEssential has registered the icon.
            if (const auto icon = TrayIcon()) icon.Remove();
        }
        catch (...)
        {
        }
        try
        {
            Close();
        }
        catch (...)
        {
        }
    }

    void NotifyIconXamlHostWindow::SetTooltip(hstring const& text)
    {
        if (shown_ && !removed_) TrayIcon().ToolTip(text);
    }

    void NotifyIconXamlHostWindow::OpenMainWindow()
    {
        if (actions_.OpenWindow) actions_.OpenWindow();
    }

    void NotifyIconXamlHostWindow::TrayMenu_Opening(IInspectable const&, IInspectable const&)
    {
        OpenItem().Text(LocalizationService::GetString(L"Tray_OpenMain"));
        AutoStartItem().Text(LocalizationService::GetString(L"Tray_AutoStart"));
        DisconnectItem().Text(LocalizationService::GetString(L"Tray_DisconnectHost"));
        ExitItem().Text(LocalizationService::GetString(L"Tray_Exit"));
        if (actions_.GetAutoStart) AutoStartItem().IsChecked(actions_.GetAutoStart());
    }

    void NotifyIconXamlHostWindow::OpenItem_Click(IInspectable const&, RoutedEventArgs const&)
    {
        OpenMainWindow();
    }

    void NotifyIconXamlHostWindow::AutoStartItem_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (actions_.SetAutoStart) actions_.SetAutoStart(AutoStartItem().IsChecked());
        if (actions_.GetAutoStart) AutoStartItem().IsChecked(actions_.GetAutoStart());
    }

    void NotifyIconXamlHostWindow::DisconnectItem_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (actions_.Disconnect) actions_.Disconnect();
    }

    void NotifyIconXamlHostWindow::ExitItem_Click(IInspectable const&, RoutedEventArgs const&)
    {
        TrayMenu().Hide();
        if (actions_.Exit) actions_.Exit();
    }
}
