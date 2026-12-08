#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/SettingsViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct SettingsViewModel : SettingsViewModelT<SettingsViewModel>
    {
        SettingsViewModel() = default;
        hstring SystemServiceStatus() const { return systemServiceStatus_; }
        void SystemServiceStatus(hstring const& value);
        int32_t LanguageIndex() const { return languageIndex_; }
        void LanguageIndex(int32_t value);
        int32_t ThemeIndex() const { return themeIndex_; }
        void ThemeIndex(int32_t value);
        int32_t ConnectionModeIndex() const { return connectionModeIndex_; }
        void ConnectionModeIndex(int32_t value);
        bool AllowRemoteControl() const { return allowRemoteControl_; }
        void AllowRemoteControl(bool value);
        bool CloseToTray() const { return closeToTray_; }
        void CloseToTray(bool value);
        bool HideToTrayOnMinimize() const { return hideToTrayOnMinimize_; }
        void HideToTrayOnMinimize(bool value);
        bool ShowSameAccountDevicesInSidebar() const { return showSameAccountDevicesInSidebar_; }
        void ShowSameAccountDevicesInSidebar(bool value);
        bool ShowLocalDeviceInSidebar() const { return showLocalDeviceInSidebar_; }
        void ShowLocalDeviceInSidebar(bool value);
        hstring ShowSameAccountDevicesLabel() const { return showSameAccountDevicesLabel_; }
        void ShowSameAccountDevicesLabel(hstring const& value);
        hstring ShowLocalDeviceLabel() const { return showLocalDeviceLabel_; }
        void ShowLocalDeviceLabel(hstring const& value);
        bool AutoStart() const { return autoStart_; }
        void AutoStart(bool value);
        bool ServiceAutoStart() const { return serviceAutoStart_; }
        void ServiceAutoStart(bool value);
        bool RequireApproval() const { return requireApproval_; }
        void RequireApproval(bool value);
        bool EnableEncryption() const { return enableEncryption_; }
        void EnableEncryption(bool value);
        bool HostAllowRemotePower() const { return hostAllowRemotePower_; }
        void HostAllowRemotePower(bool value);
        bool HostAllowQuickLaunch() const { return hostAllowQuickLaunch_; }
        void HostAllowQuickLaunch(bool value);
        bool HostAllowFileTransfer() const { return hostAllowFileTransfer_; }
        void HostAllowFileTransfer(bool value);
        bool HostAllowVirtualKeyboard() const { return hostAllowVirtualKeyboard_; }
        void HostAllowVirtualKeyboard(bool value);
        bool HostUsePrivacyWallpaper() const { return hostUsePrivacyWallpaper_; }
        void HostUsePrivacyWallpaper(bool value);
        bool EnableSharedClipboard() const { return enableSharedClipboard_; }
        void EnableSharedClipboard(bool value);
        bool SharedClipboardImages() const { return sharedClipboardImages_; }
        void SharedClipboardImages(bool value);
        bool HostAllowPrivacyScreen() const { return hostAllowPrivacyScreen_; }
        void HostAllowPrivacyScreen(bool value);
        hstring HostMaxWidth() const { return hostMaxWidth_; }
        void HostMaxWidth(hstring const& value);
        hstring HostMaxHeight() const { return hostMaxHeight_; }
        void HostMaxHeight(hstring const& value);
        hstring HostMaxFps() const { return hostMaxFps_; }
        void HostMaxFps(hstring const& value);
        hstring HostMaxBitrate() const { return hostMaxBitrate_; }
        void HostMaxBitrate(hstring const& value);
        hstring FixedAccessCode() const { return fixedAccessCode_; }
        void FixedAccessCode(hstring const& value);
        bool UseFixedAccessCode() const { return useFixedAccessCode_; }
        void UseFixedAccessCode(bool value);
        int32_t RefreshPolicyIndex() const { return refreshPolicyIndex_; }
        void RefreshPolicyIndex(int32_t value);
        hstring CredentialDeviceId() const { return credentialDeviceId_; }
        void CredentialDeviceId(hstring const& value);
        hstring Passphrase() const { return passphrase_; }
        void Passphrase(hstring const& value);
        hstring CredentialUsername() const { return credentialUsername_; }
        void CredentialUsername(hstring const& value);
        hstring CredentialSecret() const { return credentialSecret_; }
        void CredentialSecret(hstring const& value);
        hstring CredentialPrivateKey() const { return credentialPrivateKey_; }
        void CredentialPrivateKey(hstring const& value);
        hstring CredentialHostKey() const { return credentialHostKey_; }
        void CredentialHostKey(hstring const& value);
        hstring StoredCredentials() const { return storedCredentials_; }
        void StoredCredentials(hstring const& value);
        hstring WallpaperDeviceId() const { return wallpaperDeviceId_; }
        void WallpaperDeviceId(hstring const& value);
        hstring WallpaperPath() const { return wallpaperPath_; }
        void WallpaperPath(hstring const& value);
        hstring LogStatus() const { return logStatus_; }
        void LogStatus(hstring const& value);
        hstring WakeMac() const { return wakeMac_; }
        void WakeMac(hstring const& value);
        hstring WakeBroadcast() const { return wakeBroadcast_; }
        void WakeBroadcast(hstring const& value);
        hstring WakeResult() const { return wakeResult_; }
        void WakeResult(hstring const& value);
        hstring UpdateStatus() const { return updateStatus_; }
        void UpdateStatus(hstring const& value);
        Microsoft::UI::Xaml::Visibility UpdateInstallerLinkVisibility() const { return updateInstallerLinkVisibility_; }
        void UpdateInstallerLinkVisibility(Microsoft::UI::Xaml::Visibility value);
        Microsoft::UI::Xaml::Visibility UpdatePortableLinkVisibility() const { return updatePortableLinkVisibility_; }
        void UpdatePortableLinkVisibility(Microsoft::UI::Xaml::Visibility value);
        Windows::Foundation::Uri UpdatePortableLinkUri() const { return updatePortableLinkUri_; }
        void UpdatePortableLinkUri(Windows::Foundation::Uri const& value);
        void RequestAction(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args)
        {
            actions_.RequestAction(sender, args);
        }
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler)
        {
            return actions_.ActionRequested(handler);
        }
        void ActionRequested(event_token const& token) noexcept { actions_.ActionRequested(token); }
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler) { return propertyChanged_.add(handler); }
        void PropertyChanged(event_token const& token) noexcept { propertyChanged_.remove(token); }

    private:
        hstring systemServiceStatus_{};
        int32_t languageIndex_{};
        int32_t themeIndex_{};
        int32_t connectionModeIndex_{};
        bool allowRemoteControl_{};
        bool closeToTray_{};
        bool hideToTrayOnMinimize_{};
        bool showSameAccountDevicesInSidebar_{true};
        bool showLocalDeviceInSidebar_{true};
        hstring showSameAccountDevicesLabel_{L"Show same-account devices in sidebar"};
        hstring showLocalDeviceLabel_{L"Show this device in sidebar"};
        bool autoStart_{};
        bool serviceAutoStart_{};
        bool requireApproval_{};
        bool enableEncryption_{};
        bool hostAllowRemotePower_{};
        bool hostAllowQuickLaunch_{};
        bool hostAllowFileTransfer_{};
        bool hostAllowVirtualKeyboard_{};
        bool hostUsePrivacyWallpaper_{};
        bool enableSharedClipboard_{};
        bool sharedClipboardImages_{};
        bool hostAllowPrivacyScreen_{};
        hstring hostMaxWidth_{};
        hstring hostMaxHeight_{};
        hstring hostMaxFps_{};
        hstring hostMaxBitrate_{};
        hstring fixedAccessCode_{};
        bool useFixedAccessCode_{};
        int32_t refreshPolicyIndex_{1};
        hstring credentialDeviceId_{};
        hstring passphrase_{};
        hstring credentialUsername_{};
        hstring credentialSecret_{};
        hstring credentialPrivateKey_{};
        hstring credentialHostKey_{};
        hstring storedCredentials_{};
        hstring wallpaperDeviceId_{};
        hstring wallpaperPath_{};
        hstring logStatus_{};
        hstring wakeMac_{};
        hstring wakeBroadcast_{};
        hstring wakeResult_{};
        hstring updateStatus_{};
        Microsoft::UI::Xaml::Visibility updateInstallerLinkVisibility_{Microsoft::UI::Xaml::Visibility::Collapsed};
        Microsoft::UI::Xaml::Visibility updatePortableLinkVisibility_{Microsoft::UI::Xaml::Visibility::Collapsed};
        Windows::Foundation::Uri updatePortableLinkUri_{nullptr};
        winrt::Osmium::ViewModels::PageActionViewModel actions_;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct SettingsViewModel : SettingsViewModelT<SettingsViewModel, implementation::SettingsViewModel> {};
}
