#include "XamlWorkaround.h"
#include "ViewModels/SettingsViewModel.h"
#if __has_include("ViewModels/SettingsViewModel.g.cpp")
#include "ViewModels/SettingsViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    void SettingsViewModel::SystemServiceStatus(hstring const& value)
    {
        if (systemServiceStatus_ == value) return;
        systemServiceStatus_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SystemServiceStatus"});
    }

    void SettingsViewModel::LanguageIndex(int32_t value)
    {
        if (languageIndex_ == value) return;
        languageIndex_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"LanguageIndex"});
    }

    void SettingsViewModel::ThemeIndex(int32_t value)
    {
        if (themeIndex_ == value) return;
        themeIndex_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"ThemeIndex"});
    }

    void SettingsViewModel::ConnectionModeIndex(int32_t value)
    {
        if (connectionModeIndex_ == value) return;
        connectionModeIndex_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"ConnectionModeIndex"});
    }

    void SettingsViewModel::AllowRemoteControl(bool value)
    {
        if (allowRemoteControl_ == value) return;
        allowRemoteControl_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AllowRemoteControl"});
    }

    void SettingsViewModel::CloseToTray(bool value)
    {
        if (closeToTray_ == value) return;
        closeToTray_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"CloseToTray"});
    }

    void SettingsViewModel::HideToTrayOnMinimize(bool value)
    {
        if (hideToTrayOnMinimize_ == value) return;
        hideToTrayOnMinimize_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"HideToTrayOnMinimize"});
    }

    void SettingsViewModel::ShowSameAccountDevicesInSidebar(bool value)
    {
        if (showSameAccountDevicesInSidebar_ == value) return;
        showSameAccountDevicesInSidebar_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"ShowSameAccountDevicesInSidebar"});
    }

    void SettingsViewModel::ShowLocalDeviceInSidebar(bool value)
    {
        if (showLocalDeviceInSidebar_ == value) return;
        showLocalDeviceInSidebar_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"ShowLocalDeviceInSidebar"});
    }

    void SettingsViewModel::ShowSameAccountDevicesLabel(hstring const& value)
    {
        if (showSameAccountDevicesLabel_ == value) return;
        showSameAccountDevicesLabel_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"ShowSameAccountDevicesLabel"});
    }

    void SettingsViewModel::ShowLocalDeviceLabel(hstring const& value)
    {
        if (showLocalDeviceLabel_ == value) return;
        showLocalDeviceLabel_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"ShowLocalDeviceLabel"});
    }

    void SettingsViewModel::AutoStart(bool value)
    {
        if (autoStart_ == value) return;
        autoStart_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AutoStart"});
    }

    void SettingsViewModel::ServiceAutoStart(bool value)
    {
        if (serviceAutoStart_ == value) return;
        serviceAutoStart_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"ServiceAutoStart"});
    }

    void SettingsViewModel::RequireApproval(bool value)
    {
        if (requireApproval_ == value) return;
        requireApproval_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RequireApproval"});
    }

    void SettingsViewModel::EnableEncryption(bool value)
    {
        if (enableEncryption_ == value) return;
        enableEncryption_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"EnableEncryption"});
    }

    void SettingsViewModel::HostAllowRemotePower(bool value)
    {
        if (hostAllowRemotePower_ == value) return;
        hostAllowRemotePower_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"HostAllowRemotePower"});
    }

    void SettingsViewModel::HostAllowQuickLaunch(bool value)
    {
        if (hostAllowQuickLaunch_ == value) return;
        hostAllowQuickLaunch_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"HostAllowQuickLaunch"});
    }

    void SettingsViewModel::HostAllowFileTransfer(bool value)
    {
        if (hostAllowFileTransfer_ == value) return;
        hostAllowFileTransfer_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"HostAllowFileTransfer"});
    }

    void SettingsViewModel::HostAllowVirtualKeyboard(bool value)
    {
        if (hostAllowVirtualKeyboard_ == value) return;
        hostAllowVirtualKeyboard_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"HostAllowVirtualKeyboard"});
    }

    void SettingsViewModel::HostUsePrivacyWallpaper(bool value)
    {
        if (hostUsePrivacyWallpaper_ == value) return;
        hostUsePrivacyWallpaper_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"HostUsePrivacyWallpaper"});
    }

    void SettingsViewModel::EnableSharedClipboard(bool value)
    {
        if (enableSharedClipboard_ == value) return;
        enableSharedClipboard_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"EnableSharedClipboard"});
    }

    void SettingsViewModel::SharedClipboardImages(bool value)
    {
        if (sharedClipboardImages_ == value) return;
        sharedClipboardImages_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SharedClipboardImages"});
    }

    void SettingsViewModel::HostAllowPrivacyScreen(bool value)
    {
        if (hostAllowPrivacyScreen_ == value) return;
        hostAllowPrivacyScreen_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"HostAllowPrivacyScreen"});
    }

    void SettingsViewModel::HostMaxWidth(hstring const& value)
    {
        if (hostMaxWidth_ == value) return;
        hostMaxWidth_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"HostMaxWidth"});
    }

    void SettingsViewModel::HostMaxHeight(hstring const& value)
    {
        if (hostMaxHeight_ == value) return;
        hostMaxHeight_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"HostMaxHeight"});
    }

    void SettingsViewModel::HostMaxFps(hstring const& value)
    {
        if (hostMaxFps_ == value) return;
        hostMaxFps_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"HostMaxFps"});
    }

    void SettingsViewModel::HostMaxBitrate(hstring const& value)
    {
        if (hostMaxBitrate_ == value) return;
        hostMaxBitrate_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"HostMaxBitrate"});
    }

    void SettingsViewModel::FixedAccessCode(hstring const& value)
    {
        if (fixedAccessCode_ == value) return;
        fixedAccessCode_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"FixedAccessCode"});
    }

    void SettingsViewModel::UseFixedAccessCode(bool value)
    {
        if (useFixedAccessCode_ == value) return;
        useFixedAccessCode_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"UseFixedAccessCode"});
    }

    void SettingsViewModel::RefreshPolicyIndex(int32_t value)
    {
        if (refreshPolicyIndex_ == value) return;
        refreshPolicyIndex_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RefreshPolicyIndex"});
    }

    void SettingsViewModel::CredentialDeviceId(hstring const& value)
    {
        if (credentialDeviceId_ == value) return;
        credentialDeviceId_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"CredentialDeviceId"});
    }

    void SettingsViewModel::Passphrase(hstring const& value)
    {
        if (passphrase_ == value) return;
        passphrase_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"Passphrase"});
    }

    void SettingsViewModel::CredentialUsername(hstring const& value)
    {
        if (credentialUsername_ == value) return;
        credentialUsername_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"CredentialUsername"});
    }

    void SettingsViewModel::CredentialSecret(hstring const& value)
    {
        if (credentialSecret_ == value) return;
        credentialSecret_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"CredentialSecret"});
    }

    void SettingsViewModel::CredentialPrivateKey(hstring const& value)
    {
        if (credentialPrivateKey_ == value) return;
        credentialPrivateKey_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"CredentialPrivateKey"});
    }

    void SettingsViewModel::CredentialHostKey(hstring const& value)
    {
        if (credentialHostKey_ == value) return;
        credentialHostKey_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"CredentialHostKey"});
    }

    void SettingsViewModel::StoredCredentials(hstring const& value)
    {
        if (storedCredentials_ == value) return;
        storedCredentials_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"StoredCredentials"});
    }

    void SettingsViewModel::WallpaperDeviceId(hstring const& value)
    {
        if (wallpaperDeviceId_ == value) return;
        wallpaperDeviceId_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"WallpaperDeviceId"});
    }

    void SettingsViewModel::WallpaperPath(hstring const& value)
    {
        if (wallpaperPath_ == value) return;
        wallpaperPath_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"WallpaperPath"});
    }

    void SettingsViewModel::LogStatus(hstring const& value)
    {
        if (logStatus_ == value) return;
        logStatus_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"LogStatus"});
    }

    void SettingsViewModel::WakeMac(hstring const& value)
    {
        if (wakeMac_ == value) return;
        wakeMac_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"WakeMac"});
    }

    void SettingsViewModel::WakeBroadcast(hstring const& value)
    {
        if (wakeBroadcast_ == value) return;
        wakeBroadcast_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"WakeBroadcast"});
    }

    void SettingsViewModel::WakeResult(hstring const& value)
    {
        if (wakeResult_ == value) return;
        wakeResult_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"WakeResult"});
    }

    void SettingsViewModel::UpdateStatus(hstring const& value)
    {
        if (updateStatus_ == value) return;
        updateStatus_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"UpdateStatus"});
    }

    void SettingsViewModel::UpdateInstallerLinkVisibility(Microsoft::UI::Xaml::Visibility value)
    {
        if (updateInstallerLinkVisibility_ == value) return;
        updateInstallerLinkVisibility_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"UpdateInstallerLinkVisibility"});
    }

    void SettingsViewModel::UpdatePortableLinkVisibility(Microsoft::UI::Xaml::Visibility value)
    {
        if (updatePortableLinkVisibility_ == value) return;
        updatePortableLinkVisibility_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"UpdatePortableLinkVisibility"});
    }

    void SettingsViewModel::UpdatePortableLinkUri(Windows::Foundation::Uri const& value)
    {
        if (updatePortableLinkUri_ == value) return;
        updatePortableLinkUri_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"UpdatePortableLinkUri"});
    }
}
