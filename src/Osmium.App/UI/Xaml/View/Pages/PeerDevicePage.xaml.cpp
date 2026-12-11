#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/PeerDevicePage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/PeerDevicePage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/PeerDevicePage.g.cpp")
#include "UI/Xaml/View/Pages/PeerDevicePage.g.cpp"
#endif

import winrt.Microsoft.UI.Xaml.Media;
import winrt.Microsoft.UI.Xaml.Media.Imaging;
import winrt.Microsoft.UI.Xaml.Automation;
import winrt.Microsoft.UI.Composition;
import winrt.Microsoft.UI.Xaml.Hosting;
import winrt.Windows.Foundation.Numerics;
import winrt.Windows.Storage.Streams;
import Osmium.Core.LocalizationService;
import Osmium.Core.WindowsWallpaper;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using winrt::Windows::Foundation::IInspectable;
    using ::Osmium::Core::LocalizationService;

    PeerDevicePage::PeerDevicePage()
    {
        InitializeComponent();
        m_titleToolTip.Enable(PeerDeviceNameText());
        ActualThemeChanged([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get())
            {
                self->UpdatePill();
                self->HeroCardClipGrid_SizeChanged(nullptr, nullptr);
                self->RefreshWallpaper();
            }
        });
        ApplyLocalization();
        SetActions(false, false, false, false, 0, L"");
        SetManagementActions(false, false, false, false, false, false, false);
    }

    void PeerDevicePage::ApplyLocalization()
    {
        FileTransferButtonLabel().Text(LocalizationService::GetString(L"Peer_UploadFilesAction"));
        MenuConnectItem().Text(LocalizationService::GetString(L"Peer_ConnectAction"));
        MenuViewOnlyItem().Text(LocalizationService::GetString(L"Peer_ViewOnlyAction"));
        MenuCopyIdItem().Text(LocalizationService::GetString(L"Peer_CopyIdAction"));
        MenuRefreshItem().Text(LocalizationService::GetString(L"Gamepad_RefreshBtn"));
        MenuRemoteUpdateItem().Text(LocalizationService::GetString(L"Peer_RemoteUpdate"));
        FlyoutRemoteUpdate().Text(MenuRemoteUpdateItem().Text());
        MenuRenameItem().Text(LocalizationService::GetString(L"Set_DeviceRenameTitle"));
        FlyoutRenameDevice().Text(MenuRenameItem().Text());
        DockWakeLabel().Text(LocalizationService::GetString(L"Power_ActionWake"));
        DockRestartLabel().Text(LocalizationService::GetString(L"Power_ActionRestart"));
        DockShutdownLabel().Text(LocalizationService::GetString(L"Power_ActionShutdown"));
        FlyoutCopyId().Text(MenuCopyIdItem().Text());
        FlyoutRefresh().Text(MenuRefreshItem().Text());
        FlyoutManageDevices().Text(LocalizationService::GetString(L"Acc_TabDevices"));
        WallpaperConnectLabel().Text(LocalizationService::GetString(L"Peer_StartControlAction"));
        Automation::AutomationProperties::SetName(WallpaperConnectBtn(), WallpaperConnectLabel().Text());
        DockViewOnlyLabel().Text(MenuViewOnlyItem().Text());
        DockDisconnectLabel().Text(LocalizationService::GetString(L"Home_DisconnectBtn"));
        DockBlacklistLabel().Text(LocalizationService::GetString(L"Peer_BlacklistControllerBtn"));
        BannerDisconnectBtn().Content(box_value(DockDisconnectLabel().Text()));
        BannerBlacklistBtn().Content(box_value(DockBlacklistLabel().Text()));
        MetaOsLabel().Text(LocalizationService::GetString(L"Peer_MetaOs"));
        MetaIpLabel().Text(LocalizationService::GetString(L"Peer_MetaIp"));
        MetaActiveLabel().Text(LocalizationService::GetString(L"Peer_MetaLastActive"));
    }

    void PeerDevicePage::UpdatePill()
    {
        const auto prefix = m_streaming ? L"OsmiumBadgeDanger" : m_online ? L"OsmiumBadgeSuccess" : L"OsmiumBadgeNeutral";
        auto resources = Application::Current().Resources();
        try
        {
            if (auto bg = resources.Lookup(box_value(hstring(std::wstring(prefix) + L"Bg"))).try_as<Media::Brush>()) PeerStatePill().Background(bg);
            if (auto fg = resources.Lookup(box_value(hstring(std::wstring(prefix) + L"Fg"))).try_as<Media::Brush>()) PeerStatePillText().Foreground(fg);
        }
        catch (winrt::hresult_error const&) {}
        PeerStatePillText().Text(LocalizationService::GetString(m_streaming ? L"Status_Streaming" : m_online ? L"Status_Online" : L"Status_Offline"));
    }

    void PeerDevicePage::SetDevice(hstring const& deviceId, hstring const& name, hstring const& os, hstring const& ip, hstring const& lastActive, bool online, bool streaming, hstring const& sessionTitle, hstring const& sessionDetail, hstring const& wallpaperPath)
    {
        ApplyLocalization();
        const bool changed = m_deviceId != deviceId;
        if (changed) SetStatus(L"");
        m_deviceId = deviceId;
        m_online = online;
        m_streaming = streaming;
        PeerDeviceNameText().Text(name);
        PeerDeviceIdText().Text(deviceId);
        MetaOsValue().Text(os);
        MetaIpValue().Text(ip.empty() ? hstring(L"-") : ip);
        MetaActiveValue().Text(lastActive);
        UpdatePill();
        ActivePeerBannerTitle().Text(sessionTitle);
        ActivePeerBannerMessage().Text(sessionDetail);
        if (changed || !streaming) ActivePeerBanner().IsExpanded(false);
        ActivePeerBanner().Visibility(streaming ? Visibility::Visible : Visibility::Collapsed);
        PeerControllingTitleText().Text(sessionTitle);
        PeerControllingOverlay().Visibility(streaming ? Visibility::Visible : Visibility::Collapsed);
        PeerControllingOverlay().Opacity(streaming ? 1.0 : 0.0);
        m_wallpaperPath = wallpaperPath;
        RefreshWallpaper(changed);
    }

    void PeerDevicePage::RefreshWallpaper(bool reset)
    {
        if (m_deviceId.empty()) return;
        const bool dark = ActualTheme() == ElementTheme::Dark;
        const bool offline = !m_online;
        const bool blur = m_streaming;
        std::wstring identity;
        try
        {
            const std::filesystem::path path(m_wallpaperPath.c_str());
            if (!path.empty() && std::filesystem::is_regular_file(path))
                identity = path.native() + L"|" + std::to_wstring(std::filesystem::last_write_time(path).time_since_epoch().count()) +
                    L"|" + std::to_wstring(std::filesystem::file_size(path));
        }
        catch (...) {}
        if (!reset && identity == m_wallpaperIdentity && dark == m_wallpaperDark && offline == m_wallpaperOffline &&
            blur == m_wallpaperBlur && (m_wallpaperPending || HeroWallpaperImage().Source())) return;

        m_wallpaperIdentity = std::move(identity);
        m_wallpaperDark = dark;
        m_wallpaperOffline = offline;
        m_wallpaperBlur = blur;
        if (reset)
        {
            auto image = HeroWallpaperImage();
            Hosting::ElementCompositionPreview::GetElementVisual(image).StopAnimation(L"Opacity");
            image.Source(nullptr);
            image.Opacity(0);
            HeroWallpaperBackImage().Source(nullptr);
            HeroWallpaperBackImage().Opacity(0);
        }
        m_wallpaperPending = true;
        LoadWallpaper(m_wallpaperPath, dark, offline, blur, ++m_wallpaperRevision);
    }

    winrt::fire_and_forget PeerDevicePage::LoadWallpaper(hstring path, bool dark, bool offline, bool blur, uint64_t revision)
    {
        auto lifetime = get_strong();
        const winrt::apartment_context uiThread;
        co_await winrt::resume_background();
        using ::Osmium::Core::WindowsWallpaper;
        std::vector<std::uint8_t> png;
        try
        {
            if (!path.empty()) png = WindowsWallpaper::ReadHeroWallpaperPng(std::filesystem::path(path.c_str()), offline, blur);
            if (png.empty())
            {
                if (auto fallback = WindowsWallpaper::ResolveDefaultWindowsWallpaperPath(dark, true))
                    png = WindowsWallpaper::ReadHeroWallpaperPng(*fallback, offline, blur);
            }
        }
        catch (...) {}
        co_await uiThread;
        if (revision != m_wallpaperRevision) co_return;
        try
        {
            if (!png.empty())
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
                if (revision != m_wallpaperRevision) co_return;

                auto front = HeroWallpaperImage();
                auto back = HeroWallpaperBackImage();
                const auto visual = Hosting::ElementCompositionPreview::GetElementVisual(front);
                visual.StopAnimation(L"Opacity");
                back.Source(front.Source());
                back.Opacity(back.Source() ? 1.0 : 0.0);
                front.Source(bitmap);
                front.Opacity(1.0);
                auto fade = visual.Compositor().CreateScalarKeyFrameAnimation();
                fade.InsertKeyFrame(0.0f, 0.0f);
                fade.InsertKeyFrame(1.0f, 1.0f);
                fade.Duration(std::chrono::milliseconds(back.Source() ? 420 : 380));
                visual.StartAnimation(L"Opacity", fade);
            }
        }
        catch (...) {}
        if (revision == m_wallpaperRevision) m_wallpaperPending = false;
    }

    void PeerDevicePage::SetActions(bool computer, bool connect, bool disconnect, bool blacklist, int32_t cooldownSeconds, hstring const& duration)
    {
        const auto visible = computer ? Visibility::Visible : Visibility::Collapsed;
        const GridLength width{computer ? 1.0 : 0.0, computer ? GridUnitType::Star : GridUnitType::Pixel};
        ColDockConnect().Width(width);
        ColDockViewOnly().Width(width);
        FileTransferButton().Visibility(visible);
        DockConnectBtn().Visibility(visible);
        DockViewOnlyBtn().Visibility(visible);
        DockConnectDivider().Visibility(visible);
        MenuConnectItem().Visibility(visible);
        MenuViewOnlyItem().Visibility(visible);
        DockConnectBtn().IsEnabled(connect);
        DockViewOnlyBtn().IsEnabled(connect);
        MenuConnectItem().IsEnabled(connect);
        MenuViewOnlyItem().IsEnabled(connect);
        DockDisconnectBtn().IsEnabled(disconnect);
        BannerDisconnectBtn().IsEnabled(disconnect);
        DockBlacklistBtn().IsEnabled(blacklist);
        BannerBlacklistBtn().IsEnabled(blacklist);
        BannerBlacklistBtn().Visibility(blacklist ? Visibility::Visible : Visibility::Collapsed);
        DockBlacklistBtn().Visibility(computer ? Visibility::Visible : Visibility::Collapsed);
        DockBlacklistDivider().Visibility(DockBlacklistBtn().Visibility());
        ColDockBlacklist().Width(width);
        if (cooldownSeconds > 0)
        {
            const std::array args{std::to_wstring(cooldownSeconds)};
            DockConnectLabel().Text(LocalizationService::Format(L"Assist_ConnectCooldownFmt", args));
        }
        else DockConnectLabel().Text(LocalizationService::GetString(L"Peer_ConnectAction"));
        PeerControllingDurationText().Text(duration);
    }

    void PeerDevicePage::SetManagementActions(bool rename, bool showWake, bool showOnlinePower, bool canWake, bool canOnlinePower, bool profileComplete, bool hasMacs)
    {
        MenuRenameItem().IsEnabled(rename);
        FlyoutRenameDevice().IsEnabled(rename);
        const auto setPower = [](bool show, bool enabled, ColumnDefinition const& column, Button const& button, Border const& divider)
        {
            column.Width(GridLength{show ? 1.0 : 0.0, show ? GridUnitType::Star : GridUnitType::Pixel});
            button.Visibility(show ? Visibility::Visible : Visibility::Collapsed);
            divider.Visibility(button.Visibility());
            button.IsEnabled(enabled);
        };
        setPower(showWake, canWake, ColDockWake(), DockWakeBtn(), DockWakeDivider());
        setPower(showOnlinePower, canOnlinePower, ColDockRestart(), DockRestartBtn(), DockRestartDivider());
        setPower(showOnlinePower, canOnlinePower, ColDockShutdown(), DockShutdownBtn(), DockShutdownDivider());
        IInspectable profileTip{nullptr};
        if (!profileComplete) profileTip = box_value(hstring(LocalizationService::GetString(L"Power_ProfileIncompleteHint")));
        IInspectable wakeTip = profileTip;
        if (profileComplete && !hasMacs) wakeTip = box_value(hstring(LocalizationService::GetString(L"Power_TargetNoMacHint")));
        ToolTipService::SetToolTip(DockWakeBtn(), wakeTip);
        ToolTipService::SetToolTip(DockRestartBtn(), profileTip);
        ToolTipService::SetToolTip(DockShutdownBtn(), profileTip);
    }

    void PeerDevicePage::RenamePeerDevice_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"Rename"); }
    void PeerDevicePage::PowerWake_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"Wake"); }
    void PeerDevicePage::PowerRestart_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"Restart"); }
    void PeerDevicePage::PowerShutdown_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"Shutdown"); }

    void PeerDevicePage::SetRemoteUpdateAction(bool visible, bool enabled)
    {
        MenuRemoteUpdateItem().Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
        FlyoutRemoteUpdate().Visibility(MenuRemoteUpdateItem().Visibility());
        MenuRemoteUpdateItem().IsEnabled(enabled);
        FlyoutRemoteUpdate().IsEnabled(enabled);
    }

    void PeerDevicePage::RemoteUpdate_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"RemoteUpdate"); }

    void PeerDevicePage::SetStatus(hstring const& message) { ActionStatus().Text(message); }
    void PeerDevicePage::Request(hstring const& action) { m_actionRequested(*this, box_value(action)); }
    event_token PeerDevicePage::ActionRequested(winrt::Windows::Foundation::EventHandler<IInspectable> const& handler) { return m_actionRequested.add(handler); }
    void PeerDevicePage::ActionRequested(event_token const& token) noexcept { m_actionRequested.remove(token); }

    void PeerDevicePage::ConnectInteractive_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"Connect"); }
    void PeerDevicePage::SetExtendedDisplayAction(bool visible, bool enabled, bool active, hstring const& description)
    {
        m_isExtendedDisplay = active;
        const auto visibility = visible ? Visibility::Visible : Visibility::Collapsed;
        ColDockExtDisplay().Width(visible ? GridLength{1, GridUnitType::Star} : GridLength{0, GridUnitType::Pixel});
        DockExtendedDisplayDivider().Visibility(visibility);
        DockExtendedDisplay().Visibility(visibility);
        DockExtendedDisplay().IsEnabled(enabled);
        DockExtendedDisplayLabel().Text(LocalizationService::GetString(active
            ? L"ExtDisplay_DisconnectAction" : L"ExtDisplay_UseAsAction"));
        ExtendedDisplayStatusCard().Visibility(active ? Visibility::Visible : Visibility::Collapsed);
        ExtendedDisplayStatus().Text(description);
    }

    void PeerDevicePage::ExtendedDisplay_Click(IInspectable const&, RoutedEventArgs const&)
    {
        Request(m_isExtendedDisplay ? L"DisconnectExtendedDisplay" : L"InviteExtendedDisplay");
    }

    void PeerDevicePage::ConnectViewOnly_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"ViewOnly"); }
    void PeerDevicePage::DisconnectPeerSession_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"Disconnect"); }
    void PeerDevicePage::BlacklistController_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"Blacklist"); }
    void PeerDevicePage::CopyDeviceId_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"CopyId"); }
    void PeerDevicePage::RefreshDevice_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"Refresh"); }
    void PeerDevicePage::FileTransfer_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"FileTransfer"); }
    void PeerDevicePage::ManageDevices_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"ManageDevices"); }

    void PeerDevicePage::HeroCardClipGrid_SizeChanged(IInspectable const&, SizeChangedEventArgs const&)
    {
        try
        {
            auto grid = HeroCardClipGrid();
            if (!grid || grid.ActualWidth() <= 0 || grid.ActualHeight() <= 0) return;
            const auto visual = Hosting::ElementCompositionPreview::GetElementVisual(grid);
            if (!m_heroClip)
            {
                m_heroClip = visual.Compositor().CreateRoundedRectangleGeometry();
                m_heroClip.CornerRadius({12.0f, 12.0f});
                visual.Clip(visual.Compositor().CreateGeometricClip(m_heroClip));
            }
            m_heroClip.Size({static_cast<float>(grid.ActualWidth()), static_cast<float>(grid.ActualHeight())});
            m_shadow.Update(HeroCardShadowHost(), grid.ActualWidth(), grid.ActualHeight(), 12, ActualTheme() == ElementTheme::Dark);
        }
        catch (...) {}
    }

    void PeerDevicePage::WallpaperConnectBtn_PointerEntered(IInspectable const&, Input::PointerRoutedEventArgs const&)
    {
        WallpaperConnectPrompt().Opacity(WallpaperConnectBtn().IsEnabled() ? 1.0 : 0.0);
    }

    void PeerDevicePage::WallpaperConnectBtn_PointerExited(IInspectable const&, Input::PointerRoutedEventArgs const&)
    {
        WallpaperConnectPrompt().Opacity(0);
    }

    void PeerDevicePage::WallpaperConnectBtn_IsEnabledChanged(IInspectable const&, DependencyPropertyChangedEventArgs const&)
    {
        if (auto prompt = WallpaperConnectPrompt(); prompt && !WallpaperConnectBtn().IsEnabled()) prompt.Opacity(0);
    }
}
