#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/PeerDevicePage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/PeerDevicePage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/PeerDevicePage.g.cpp")
#include "UI/Xaml/View/Pages/PeerDevicePage.g.cpp"
#endif

import winrt.Microsoft.UI.Xaml.Media;
import winrt.Microsoft.UI.Xaml.Media.Imaging;
import winrt.Microsoft.UI.Xaml.Automation;
import winrt.Windows.Storage;
import winrt.Windows.Storage.Streams;
import Osmium.Core.LocalizationService;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using Windows::Foundation::IInspectable;
    using ::Osmium::Core::LocalizationService;

    PeerDevicePage::PeerDevicePage()
    {
        InitializeComponent();
        titleToolTip_.Enable(PeerDeviceNameText());
        ActualThemeChanged([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get())
            {
                self->UpdatePill();
                self->HeroCardClipGrid_SizeChanged(nullptr, nullptr);
            }
        });
        ApplyLocalization();
        SetActions(false, false, false, false, 0, L"");
        SetManagementActions(false, false, false, false, false, false, false);
    }

    void PeerDevicePage::ApplyLocalization()
    {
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
        const auto prefix = streaming_ ? L"OsmiumBadgeDanger" : online_ ? L"OsmiumBadgeSuccess" : L"OsmiumBadgeNeutral";
        auto resources = Application::Current().Resources();
        try
        {
            if (auto bg = resources.Lookup(box_value(std::wstring(prefix) + L"Bg")).try_as<Media::Brush>()) PeerStatePill().Background(bg);
            if (auto fg = resources.Lookup(box_value(std::wstring(prefix) + L"Fg")).try_as<Media::Brush>()) PeerStatePillText().Foreground(fg);
        }
        catch (winrt::hresult_error const&) {}
        PeerStatePillText().Text(LocalizationService::GetString(streaming_ ? L"Status_Streaming" : online_ ? L"Status_Online" : L"Status_Offline"));
    }

    void PeerDevicePage::SetDevice(hstring const& deviceId, hstring const& name, hstring const& os, hstring const& ip, hstring const& lastActive, bool online, bool streaming, hstring const& sessionTitle, hstring const& sessionDetail, hstring const& wallpaperPath)
    {
        ApplyLocalization();
        const bool changed = deviceId_ != deviceId;
        if (changed) SetStatus(L"");
        deviceId_ = deviceId;
        online_ = online;
        streaming_ = streaming;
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
        if (changed || wallpaperPath_ != wallpaperPath)
        {
            wallpaperPath_ = wallpaperPath;
            HeroWallpaperImage().Source(nullptr);
            HeroWallpaperImage().Opacity(0);
            ++wallpaperRevision_;
            if (!wallpaperPath.empty()) LoadWallpaper(wallpaperPath, wallpaperRevision_);
        }
    }

    winrt::fire_and_forget PeerDevicePage::LoadWallpaper(hstring path, uint64_t revision)
    {
        auto lifetime = get_strong();
        try
        {
            auto file = co_await Windows::Storage::StorageFile::GetFileFromPathAsync(path);
            auto stream = co_await file.OpenAsync(Windows::Storage::FileAccessMode::Read);
            if (revision != wallpaperRevision_) co_return;
            Media::Imaging::BitmapImage bitmap;
            bitmap.DecodePixelWidth(1280);
            co_await bitmap.SetSourceAsync(stream);
            if (revision != wallpaperRevision_) co_return;
            HeroWallpaperImage().Source(bitmap);
            HeroWallpaperImage().Opacity(1);
        }
        catch (...)
        {
            if (revision == wallpaperRevision_) wallpaperPath_.clear();
        }
    }

    void PeerDevicePage::SetActions(bool computer, bool connect, bool disconnect, bool blacklist, int32_t cooldownSeconds, hstring const& duration)
    {
        const auto visible = computer ? Visibility::Visible : Visibility::Collapsed;
        const GridLength width{computer ? 1.0 : 0.0, computer ? GridUnitType::Star : GridUnitType::Pixel};
        ColDockConnect().Width(width);
        ColDockViewOnly().Width(width);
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
    void PeerDevicePage::Request(hstring const& action) { actionRequested_(*this, box_value(action)); }
    event_token PeerDevicePage::ActionRequested(Windows::Foundation::EventHandler<IInspectable> const& handler) { return actionRequested_.add(handler); }
    void PeerDevicePage::ActionRequested(event_token const& token) noexcept { actionRequested_.remove(token); }

    void PeerDevicePage::ConnectInteractive_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"Connect"); }
    void PeerDevicePage::ConnectViewOnly_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"ViewOnly"); }
    void PeerDevicePage::DisconnectPeerSession_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"Disconnect"); }
    void PeerDevicePage::BlacklistController_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"Blacklist"); }
    void PeerDevicePage::CopyDeviceId_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"CopyId"); }
    void PeerDevicePage::RefreshDevice_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"Refresh"); }
    void PeerDevicePage::ManageDevices_Click(IInspectable const&, RoutedEventArgs const&) { Request(L"ManageDevices"); }

    void PeerDevicePage::HeroCardClipGrid_SizeChanged(IInspectable const&, SizeChangedEventArgs const&)
    {
        auto grid = HeroCardClipGrid();
        if (!grid) return;
        shadow_.Update(HeroCardShadowHost(), grid.ActualWidth(), grid.ActualHeight(), 12, ActualTheme() == ElementTheme::Dark);
        Media::RectangleGeometry clip;
        clip.Rect(Windows::Foundation::Rect{0, 0, static_cast<float>(grid.ActualWidth()), static_cast<float>(grid.ActualHeight())});
        grid.Clip(clip);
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
