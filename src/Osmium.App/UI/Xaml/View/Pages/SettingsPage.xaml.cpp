#include "XamlWorkaround.h"
#include "UI/Xaml/Control/TogglePasswordBox.xaml.h"
#include "UI/Xaml/View/Pages/SettingsPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/SettingsPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/SettingsPage.g.cpp")
#include "UI/Xaml/View/Pages/SettingsPage.g.cpp"
#endif

import std;
import Osmium.Core.LocalizationService;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;

    SettingsPage::SettingsPage()
    {
        InitializeComponent();
        UiDisplayModeRow().Title(::Osmium::Core::LocalizationService::GetString(L"Set_UiMode"));
        constexpr std::array<std::wstring_view, 3> uiDisplayModeKeys{
            L"Set_UiWindowed", L"Set_UiMaximized", L"Set_UiFullscreen" };
        for (const auto key : uiDisplayModeKeys)
            UiDisplayModeCombo().Items().Append(winrt::box_value(
                winrt::hstring(::Osmium::Core::LocalizationService::GetString(key))));
        LaunchAnimationRow().Title(::Osmium::Core::LocalizationService::GetString(L"Set_ShowLaunchAnimation"));
        KeepAwakeRow().Title(::Osmium::Core::LocalizationService::GetString(L"Set_KeepAwake"));
        KeepAwakeRow().Description(::Osmium::Core::LocalizationService::GetString(L"Set_KeepAwakeDesc"));
        BossKeyRow().Title(::Osmium::Core::LocalizationService::GetString(L"Set_BossKey"));
        AutomaticRelayFallbackRow().Title(::Osmium::Core::LocalizationService::GetString(L"Session_AutomaticRelayFallback"));
        AutomaticRelayFallbackRow().Description(::Osmium::Core::LocalizationService::GetString(L"Session_AutomaticRelayFallbackDesc"));
        HostFixedFrameRateRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_FixedFrameRate"));
        HostFixedFrameRateRow().Description(::Osmium::Core::LocalizationService::GetString(L"Host_FixedFrameRateDesc"));
        HostDisplayBehaviorRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_DisplayBehavior"));
        HostWakeDisplayOnConnectRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_RowWakeDisplayOnConnect"));
        HostWakeDisplayOnConnectRow().Description(::Osmium::Core::LocalizationService::GetString(L"Host_RowWakeDisplayOnConnectDesc"));
        HostDisableEnergySaverRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_RowDisableEnergySaver"));
        HostDisableEnergySaverRow().Description(::Osmium::Core::LocalizationService::GetString(L"Host_RowDisableEnergySaverDesc"));
        HostPermissionsTitle().Text(::Osmium::Core::LocalizationService::GetString(L"Host_SecPermissions"));
        HostCaptureAudioRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_RowAudio"));
        HostAllowInputControlRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_RowInput"));
        HostCaptureCursorRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_RowCursor"));
        HostAllowRemoteDriverMgmtRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_RowAllowDriverMgmt"));
        HostAllowRemoteDriverMgmtRow().Description(::Osmium::Core::LocalizationService::GetString(L"Host_RowAllowDriverMgmtDesc"));
        HostRequireDriverConfirmRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_RowRequireDriverConfirm"));
        HostRequireDriverConfirmRow().Description(::Osmium::Core::LocalizationService::GetString(L"Host_RowRequireDriverConfirmDesc"));
        HostAlertsTitle().Text(::Osmium::Core::LocalizationService::GetString(L"Host_SecAlerts"));
        HostNotifyOnConnectRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_RowNotifyOnConnect"));
        HostNotifyOnConnectRow().Description(::Osmium::Core::LocalizationService::GetString(L"Host_RowNotifyOnConnectDesc"));
        HostFlashTaskbarOnConnectRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_RowFlashTaskbarOnConnect"));
        HostFlashTaskbarOnConnectRow().Description(::Osmium::Core::LocalizationService::GetString(L"Host_RowFlashTaskbarOnConnectDesc"));
        HostPopupWindowOnConnectRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_RowPopupWindowOnConnect"));
        HostPopupWindowOnConnectRow().Description(::Osmium::Core::LocalizationService::GetString(L"Host_RowPopupWindowOnConnectDesc"));
        HostPopupWindowOnlyNonSameAccountRow().Title(
            ::Osmium::Core::LocalizationService::GetString(L"Host_RowPopupWindowOnlyNonSameAccount"));
        HostPopupWindowOnlyNonSameAccountRow().Description(
            ::Osmium::Core::LocalizationService::GetString(L"Host_RowPopupWindowOnlyNonSameAccountDesc"));
        HostLockWindowDuringRemoteRow().Title(::Osmium::Core::LocalizationService::GetString(L"Set_HostLockWindowTitle"));
        HostLockWindowDuringRemoteRow().Description(::Osmium::Core::LocalizationService::GetString(L"Set_HostLockWindowDesc"));
        HostLockScreenAfterSessionRow().Title(::Osmium::Core::LocalizationService::GetString(L"Host_RowLockScreenAfterSession"));
        HostLockScreenAfterSessionRow().Description(::Osmium::Core::LocalizationService::GetString(L"Host_RowLockScreenAfterSessionDesc"));
        constexpr std::array<std::wstring_view, 4> hostDisplayBehaviorKeys{
            L"Host_DisplayBehaviorUnchanged", L"Host_DisplayBehaviorExtend",
            L"Host_DisplayBehaviorPrimary", L"Host_DisplayBehaviorOnly" };
        for (const auto key : hostDisplayBehaviorKeys)
            HostDisplayBehaviorCombo().Items().Append(winrt::box_value(
                winrt::hstring(::Osmium::Core::LocalizationService::GetString(key))));
        SettingsNavigation().SelectedItem(SettingsNavigation().MenuItems().GetAt(0));
        m_updateStatusToolTip.Enable(updateStatus_());
        m_logStatusToolTip.Enable(logStatus_());
        m_wakeResultToolTip.Enable(wakeResult_());
    }

    void SettingsPage::SettingsNavigation_SelectionChanged(NavigationView const&, NavigationViewSelectionChangedEventArgs const& args)
    {
        const auto item = args.SelectedItem().try_as<NavigationViewItem>();
        if (!item) return;
        const auto tag = unbox_value<hstring>(item.Tag());
        const std::array panels{
            std::pair{ L"General", GeneralPanel() },
            std::pair{ L"CaptureSecurity", CaptureSecurityPanel() },
            std::pair{ L"RemotePower", RemotePowerPanel() },
            std::pair{ L"Video", VideoPanel() },
            std::pair{ L"Network", NetworkPanel() },
            std::pair{ L"Devices", DevicesPanel() },
            std::pair{ L"Advanced", AdvancedPanel() },
            std::pair{ L"About", AboutPanel() },
        };
        for (auto const& [section, panel] : panels)
            panel.Visibility(tag == section ? Visibility::Visible : Visibility::Collapsed);
        SettingsScroll().ChangeView(nullptr, box_value(0.0).as<winrt::Windows::Foundation::IReference<double>>(), nullptr, true);
    }
}
