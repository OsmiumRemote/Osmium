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
        m_actions = std::move(actions);
        TrayIcon().Guid({ 0x92d7c40a, 0x523d, 0x47e6, { 0xa4, 0xf1, 0xb6, 0x9b, 0x08, 0xc2, 0x51, 0x73 } });
        TrayIcon().IconFile(iconPath);
    }

    void NotifyIconXamlHostWindow::Show()
    {
        if (m_removed || m_shown) return;
        TrayIcon().Show();
        m_shown = true;
    }

    void NotifyIconXamlHostWindow::Remove() noexcept
    {
        if (m_removed) return;
        m_removed = true;
        m_actions = {};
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
        if (m_shown && !m_removed) TrayIcon().ToolTip(text);
    }

    void NotifyIconXamlHostWindow::OpenMainWindow()
    {
        if (m_actions.OpenWindow) m_actions.OpenWindow();
    }

    void NotifyIconXamlHostWindow::TrayMenu_Opening(IInspectable const&, IInspectable const&)
    {
        OpenItem().Text(LocalizationService::GetString(L"Tray_OpenMain"));
        AutoStartItem().Text(LocalizationService::GetString(L"Tray_AutoStart"));
        DisconnectItem().Text(LocalizationService::GetString(L"Tray_DisconnectHost"));
        ExitItem().Text(LocalizationService::GetString(L"Tray_Exit"));
        if (m_actions.GetAutoStart) AutoStartItem().IsChecked(m_actions.GetAutoStart());
    }

    void NotifyIconXamlHostWindow::OpenItem_Click(IInspectable const&, RoutedEventArgs const&)
    {
        OpenMainWindow();
    }

    void NotifyIconXamlHostWindow::AutoStartItem_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (m_actions.SetAutoStart) m_actions.SetAutoStart(AutoStartItem().IsChecked());
        if (m_actions.GetAutoStart) AutoStartItem().IsChecked(m_actions.GetAutoStart());
    }

    void NotifyIconXamlHostWindow::DisconnectItem_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (m_actions.Disconnect) m_actions.Disconnect();
    }

    void NotifyIconXamlHostWindow::ExitItem_Click(IInspectable const&, RoutedEventArgs const&)
    {
        TrayMenu().Hide();
        if (m_actions.Exit) m_actions.Exit();
    }
}
