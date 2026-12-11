#pragma once

import std;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.WinUI3Package;

#include "UI/Shell/NotifyIconXamlHostWindow.g.h"

namespace winrt::Osmium::UI::Shell::implementation
{
    struct TrayActions
    {
        std::function<void()> OpenWindow;
        std::function<void(bool)> SetAutoStart;
        std::function<bool()> GetAutoStart;
        std::function<void()> Disconnect;
        std::function<void()> Exit;
    };

    struct NotifyIconXamlHostWindow : NotifyIconXamlHostWindowT<NotifyIconXamlHostWindow>
    {
        void Configure(hstring const& iconPath, TrayActions actions);
        void Show();
        void Remove() noexcept;
        void SetTooltip(hstring const& text);
        void ShowNotification(hstring const& title, hstring const& message);

        void OpenMainWindow();
        void TrayMenu_Opening(Windows::Foundation::IInspectable const&, Windows::Foundation::IInspectable const&);
        void OpenItem_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void AutoStartItem_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void DisconnectItem_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void ExitItem_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        TrayActions m_actions;
        bool m_shown{};
        bool m_removed{};
    };
}

namespace winrt::Osmium::UI::Shell::factory_implementation
{
    struct NotifyIconXamlHostWindow : NotifyIconXamlHostWindowT<NotifyIconXamlHostWindow, implementation::NotifyIconXamlHostWindow>
    {
    };
}
