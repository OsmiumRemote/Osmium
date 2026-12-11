#pragma once

import winrt.Osmium.ViewModels;
import Osmium.UI.Shell.HeroCardShadowController;
import Osmium.UI.Shell.TrimmedToolTipController;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/RemoteHomePage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct RemoteHomePage : RemoteHomePageT<RemoteHomePage>
    {
        RemoteHomePage();
        winrt::Osmium::ViewModels::RemoteHomeViewModel ViewModel() const { return m_viewModel; }
        hstring InputLabel(bool enabled) const;
        hstring AudioLabel(bool enabled) const;
        hstring RemoteAccessLabel(bool enabled) const;
        Microsoft::UI::Xaml::Visibility BadgeVisibility(int32_t state, bool connected, bool hosting) const noexcept;
        Microsoft::UI::Xaml::Visibility HostingVisibility(bool hosting) const noexcept;
        bool CanChangeHost(bool hosting) const noexcept { return !hosting; }
        void HostAction_Click(winrt::Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void ExtendedDisplayDisconnect_Click(winrt::Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void SystemServiceBar_CloseButtonClick(Microsoft::UI::Xaml::Controls::InfoBar const&, winrt::Windows::Foundation::IInspectable const&);
        void Page_Loaded(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Page_Unloaded(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void HeroCard_SizeChanged(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::SizeChangedEventArgs const&);

    private:
        void UpdateHeroShadow();
        void RefreshExtendedDisplays();
        void RefreshHeroWallpaper();
        winrt::fire_and_forget LoadHeroWallpaper(bool dark, bool offline, bool hosting, uint64_t revision);
        ::Osmium::UI::Shell::HeroCardShadowController m_heroShadow;
        ::Osmium::UI::Shell::TrimmedToolTipController m_titleToolTip;
        ::Osmium::UI::Shell::TrimmedToolTipController m_profileToolTip;
        ::Osmium::UI::Shell::TrimmedToolTipController m_statusToolTip;
        winrt::Osmium::ViewModels::RemoteHomeViewModel m_viewModel;
        uint64_t m_wallpaperRevision{};
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct RemoteHomePage : RemoteHomePageT<RemoteHomePage, implementation::RemoteHomePage> {};
}
