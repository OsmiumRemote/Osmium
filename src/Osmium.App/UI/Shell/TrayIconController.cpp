module Osmium.UI.Shell.TrayIconController;

import std;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Windowing;
import winrt.WinUI3Package;
import Osmium.Core.LocalizationService;

namespace Osmium::UI::Shell
{

    struct TrayIconController::Impl final
    {
        Impl(std::filesystem::path const& iconPath, TrayActions callbacks)
            : actions(std::move(callbacks)), host(winrt::Microsoft::UI::Xaml::Window{}), page(winrt::Microsoft::UI::Xaml::Controls::Page{}),
            icon(winrt::WinUI3Package::TaskbarIcon{}), menu(winrt::Microsoft::UI::Xaml::Controls::MenuFlyout{}), autoStart(winrt::Microsoft::UI::Xaml::Controls::ToggleMenuFlyoutItem{})
        {
            icon.Guid({ 0x92d7c40a, 0x523d, 0x47e6,{ 0xa4, 0xf1, 0xb6, 0x9b, 0x08, 0xc2, 0x51, 0x73 } });
            icon.ToolTip(L"Osmium");
            icon.IconFile(iconPath.native());

            winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutItem open;
            open.Text(Core::LocalizationService::GetString(L"Tray_OpenMain"));
            open.Click([this](auto&&, auto&&)
                       {
                           if (actions.OpenWindow) actions.OpenWindow();
                       });
            menu.Items().Append(open);
            menu.Items().Append(winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutSeparator{});

            autoStart.Text(Core::LocalizationService::GetString(L"Tray_AutoStart"));
            autoStart.Click([this](auto&& sender, auto&&)
                            {
                                if (actions.SetAutoStart) actions.SetAutoStart(sender.as<winrt::Microsoft::UI::Xaml::Controls::ToggleMenuFlyoutItem>().IsChecked());
                            });
            menu.Items().Append(autoStart);

            winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutItem disconnect;
            disconnect.Text(Core::LocalizationService::GetString(L"Tray_DisconnectHost"));
            disconnect.Click([this](auto&&, auto&&)
                             {
                                 if (actions.Disconnect) actions.Disconnect();
                             });
            menu.Items().Append(disconnect);
            menu.Items().Append(winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutSeparator{});

            winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutItem exit;
            exit.Text(Core::LocalizationService::GetString(L"Tray_Exit"));
            exit.Click([this](auto&&, auto&&)
                       {
                           if (actions.Exit) actions.Exit();
                       });
            menu.Items().Append(exit);
            menu.Opening([this](auto&&, auto&&)
                         {
                             if (menu.Items().Size() >= 6)
                             {
                                 menu.Items().GetAt(0).as<winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutItem>().Text(Core::LocalizationService::GetString(L"Tray_OpenMain"));
                                 autoStart.Text(Core::LocalizationService::GetString(L"Tray_AutoStart"));
                                 menu.Items().GetAt(3).as<winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutItem>().Text(Core::LocalizationService::GetString(L"Tray_DisconnectHost"));
                                 menu.Items().GetAt(5).as<winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutItem>().Text(Core::LocalizationService::GetString(L"Tray_Exit"));
                             }
                             if (actions.GetAutoStart) autoStart.IsChecked(actions.GetAutoStart());
                         });

            icon.RightClickMenu(menu);
            icon.LeftPressed([this]
                             {
                                 if (actions.OpenWindow) actions.OpenWindow();
                             });
            icon.LeftDoublePressed([this]
                                   {
                                       if (actions.OpenWindow) actions.OpenWindow();
                                   });
            page.Resources().Insert(winrt::box_value(L"OsmiumTrayIcon"), icon);
            host.Content(page);
            host.AppWindow().Hide();
        }

        void Show()
        {
            if (removed) return;
            icon.Show();
            visible = true;
        }

        void Remove() noexcept
        {
            if (removed) return;
            removed = true;
            try
            {
                icon.Remove();
            }
            catch (...)
            {
            }
            try
            {
                host.Close();
            }
            catch (...)
            {
            }
            visible = false;
        }

        TrayActions actions;
        winrt::Microsoft::UI::Xaml::Window host{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Page page{ nullptr };
        winrt::WinUI3Package::TaskbarIcon icon{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::MenuFlyout menu{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ToggleMenuFlyoutItem autoStart{ nullptr };
        bool visible{};
        bool removed{};
    };

    TrayIconController::TrayIconController(std::filesystem::path const& iconPath, TrayActions actions)
        : impl_(std::make_unique<Impl>(iconPath, std::move(actions)))
    {
    }

    TrayIconController::~TrayIconController()
    {
        Remove();
    }
    void TrayIconController::Show()
    {
        if (impl_) impl_->Show();
    }
    void TrayIconController::Remove() noexcept
    {
        if (impl_) impl_->Remove();
    }
    void TrayIconController::SetTooltip(std::wstring_view text)
    {
        if (impl_ && !impl_->removed) impl_->icon.ToolTip(std::wstring(text));
    }
}
