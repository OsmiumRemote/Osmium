#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Input;
import winrt.Microsoft.UI.Composition;
import Osmium.UI.Shell.HeroCardShadowController;
import Osmium.UI.Shell.TrimmedToolTipController;
#include "UI/Xaml/View/Pages/PeerDevicePage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct PeerDevicePage : PeerDevicePageT<PeerDevicePage>
    {
        PeerDevicePage();
        void SetDevice(hstring const& deviceId, hstring const& name, hstring const& os, hstring const& ip, hstring const& lastActive, bool online, bool streaming, hstring const& sessionTitle, hstring const& sessionDetail, hstring const& wallpaperPath);
        void SetActions(bool computer, bool connect, bool disconnect, bool blacklist, int32_t cooldownSeconds, hstring const& duration);
        void SetManagementActions(bool rename, bool showWake, bool showOnlinePower, bool canWake, bool canOnlinePower, bool profileComplete, bool hasMacs);
        void SetRemoteUpdateAction(bool visible, bool enabled);
        void SetStatus(hstring const& message);
        void RemoteUpdate_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void RenamePeerDevice_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void PowerWake_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void PowerRestart_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void PowerShutdown_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void ActionRequested(event_token const& token) noexcept;
        void ConnectInteractive_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void ConnectViewOnly_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void DisconnectPeerSession_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void BlacklistController_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void CopyDeviceId_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void RefreshDevice_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void ManageDevices_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void HeroCardClipGrid_SizeChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::SizeChangedEventArgs const&);
        void WallpaperConnectBtn_PointerEntered(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void WallpaperConnectBtn_PointerExited(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void WallpaperConnectBtn_IsEnabledChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::DependencyPropertyChangedEventArgs const&);

    private:
        void ApplyLocalization();
        void UpdatePill();
        void Request(hstring const& action);
        void RefreshWallpaper(bool reset = false);
        winrt::fire_and_forget LoadWallpaper(hstring path, bool dark, bool offline, bool blur, uint64_t revision);
        hstring deviceId_, wallpaperPath_;
        std::wstring wallpaperIdentity_;
        uint64_t wallpaperRevision_{};
        bool online_{}, streaming_{}, wallpaperDark_{}, wallpaperOffline_{}, wallpaperBlur_{}, wallpaperPending_{};
        Microsoft::UI::Composition::CompositionRoundedRectangleGeometry heroClip_{nullptr};
        ::Osmium::UI::Shell::HeroCardShadowController shadow_;
        ::Osmium::UI::Shell::TrimmedToolTipController titleToolTip_;
        winrt::event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> actionRequested_;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct PeerDevicePage : PeerDevicePageT<PeerDevicePage, implementation::PeerDevicePage> {};
}
