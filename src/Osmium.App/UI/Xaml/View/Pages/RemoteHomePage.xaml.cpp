#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/RemoteHomePage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/RemoteHomePage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/RemoteHomePage.g.cpp")
#include "UI/Xaml/View/Pages/RemoteHomePage.g.cpp"
#endif

import winrt.Microsoft.UI.Xaml.Media.Imaging;
import winrt.Windows.Storage.Streams;
import Osmium.Core.LocalizationService;
import Osmium.Core.WindowsWallpaper;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    using winrt::Windows::Foundation::IInspectable;
    using namespace Microsoft::UI::Xaml;
    using ::Osmium::Core::LocalizationService;

    RemoteHomePage::RemoteHomePage()
    {
        InitializeComponent();
        m_titleToolTip.Enable(deviceTitle_());
        m_profileToolTip.Enable(profile_());
        m_statusToolTip.Enable(status_());
        m_viewModel.PropertyChanged([weak = get_weak()](auto const&, auto const& args)
        {
            if (auto self = weak.get())
            {
                const auto name = args.PropertyName();
                if (name == L"IsConnected" || name == L"IsHosting") self->RefreshHeroWallpaper();
                else if (std::wstring_view(name).starts_with(L"ExtendedDisplay"))
                    self->RefreshExtendedDisplays();
            }
        });
        ActualThemeChanged([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get())
            {
                self->UpdateHeroShadow();
                self->RefreshHeroWallpaper();
            }
        });
    }

    hstring RemoteHomePage::InputLabel(bool enabled) const
    {
        return hstring{ ::Osmium::Core::LocalizationService::GetString(enabled ? L"Dock_InteractiveOn" : L"Dock_ViewOnlyOn") };
    }

    hstring RemoteHomePage::AudioLabel(bool enabled) const
    {
        return hstring{ ::Osmium::Core::LocalizationService::GetString(enabled ? L"Dock_AudioOn" : L"Dock_AudioMuted") };
    }

    hstring RemoteHomePage::RemoteAccessLabel(bool enabled) const
    {
        return hstring{ ::Osmium::Core::LocalizationService::GetString(enabled ? L"Home_MenuDisableRemote" : L"Home_MenuEnableRemote") };
    }

    Visibility RemoteHomePage::BadgeVisibility(int32_t state, bool connected, bool hosting) const noexcept
    {
        return state == (hosting ? 2 : connected ? 1 : 0) ? Visibility::Visible : Visibility::Collapsed;
    }

    Visibility RemoteHomePage::HostingVisibility(bool hosting) const noexcept
    {
        return hosting ? Visibility::Visible : Visibility::Collapsed;
    }

    void RemoteHomePage::HostAction_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        m_viewModel.RequestHostAction(unbox_value<hstring>(sender.as<FrameworkElement>().Tag()));
    }

    void RemoteHomePage::SystemServiceBar_CloseButtonClick(Microsoft::UI::Xaml::Controls::InfoBar const&, IInspectable const&)
    {
        m_viewModel.DismissServicePrompt();
    }

    void RemoteHomePage::Page_Loaded(IInspectable const&, RoutedEventArgs const&)
    {
        UpdateHeroShadow();
        RefreshHeroWallpaper();
        RefreshExtendedDisplays();
    }

    void RemoteHomePage::Page_Unloaded(IInspectable const&, RoutedEventArgs const&)
    {
        ++m_wallpaperRevision;
    }

    void RemoteHomePage::HeroCard_SizeChanged(IInspectable const&, SizeChangedEventArgs const&)
    {
        UpdateHeroShadow();
    }

    void RemoteHomePage::RefreshExtendedDisplays()
    {
        ExtendedDisplaysCard().Visibility(HostingVisibility(m_viewModel.ExtendedDisplaySupported()));
        const auto displays = m_viewModel.ExtendedDisplays();
        AddExtendedDisplay().IsEnabled(!m_viewModel.ExtendedDisplayBusy());
        InstallExtendedDisplayDriver().IsEnabled(!m_viewModel.ExtendedDisplayBusy());
        InstallExtendedDisplayDriver().Visibility(HostingVisibility(m_viewModel.ExtendedDisplayNeedsDriver()));
        ArrangeExtendedDisplays().Visibility(HostingVisibility(displays && displays.Size() > 0));
    }

    void RemoteHomePage::ExtendedDisplayDisconnect_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto sessionId = unbox_value<hstring>(sender.as<FrameworkElement>().Tag());
        m_viewModel.RequestHostAction(hstring{ L"DisconnectExtendedDisplay:" } + sessionId);
    }

    void RemoteHomePage::UpdateHeroShadow()
    {
        if (const auto card = HeroCard())
            m_heroShadow.Update(HeroShadowHost(), card.ActualWidth(), card.ActualHeight(), 12, ActualTheme() == ElementTheme::Dark);
    }

    void RemoteHomePage::RefreshHeroWallpaper()
    {
        if (!IsLoaded()) return;
        LoadHeroWallpaper(ActualTheme() == ElementTheme::Dark, !m_viewModel.IsConnected(), m_viewModel.IsHosting(), ++m_wallpaperRevision);
    }

    winrt::fire_and_forget RemoteHomePage::LoadHeroWallpaper(bool dark, bool offline, bool hosting, uint64_t revision)
    {
        auto lifetime = get_strong();
        const winrt::apartment_context uiThread;
        co_await winrt::resume_background();
        using ::Osmium::Core::WindowsWallpaper;
        std::vector<std::uint8_t> png;
        if (const auto path = WindowsWallpaper::ResolveCurrentDesktopWallpaperPath())
            png = WindowsWallpaper::ReadHeroWallpaperPng(*path, offline, hosting);
        if (png.empty())
            if (const auto fallback = WindowsWallpaper::ResolveDefaultWindowsWallpaperPath(dark, false))
                png = WindowsWallpaper::ReadHeroWallpaperPng(*fallback, offline, hosting);

        co_await uiThread;
        if (revision != m_wallpaperRevision) co_return;
        if (png.empty())
        {
            HeroWallpaper().Source(nullptr);
            co_return;
        }
        try
        {
            winrt::Windows::Storage::Streams::InMemoryRandomAccessStream stream;
            winrt::Windows::Storage::Streams::DataWriter writer(stream.GetOutputStreamAt(0));
            writer.WriteBytes(png);
            co_await writer.StoreAsync();
            writer.DetachStream();
            co_await stream.FlushAsync();
            stream.Seek(0);
            Media::Imaging::BitmapImage bitmap;
            co_await bitmap.SetSourceAsync(stream);
            if (revision == m_wallpaperRevision) HeroWallpaper().Source(bitmap);
        }
        catch (hresult_error const&)
        {
            if (revision == m_wallpaperRevision) HeroWallpaper().Source(nullptr);
        }
    }
}
