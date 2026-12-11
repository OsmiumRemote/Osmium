#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
import winrt.Microsoft.UI.Xaml.Media;
#include "ViewModels/AccountViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct AccountViewModel : AccountViewModelT<AccountViewModel>
    {
        using Entry = winrt::Osmium::ViewModels::ListEntry;
        using Entries = Windows::Foundation::Collections::IObservableVector<Entry>;
        using Strings = Windows::Foundation::Collections::IObservableVector<hstring>;
        using DeviceEntry = winrt::Osmium::ViewModels::RemoteDeviceEntry;
        using DeviceEntries = Windows::Foundation::Collections::IObservableVector<DeviceEntry>;

        AccountViewModel() = default;
        hstring AccountSecurityStatus() const { return m_accountSecurityStatus; }
        void AccountSecurityStatus(hstring const& value);
        hstring NewAccountEmail() const { return m_newAccountEmail; }
        void NewAccountEmail(hstring const& value);
        hstring CurrentAccountPassword() const { return m_currentAccountPassword; }
        void CurrentAccountPassword(hstring const& value);
        hstring EmailChangeCode() const { return m_emailChangeCode; }
        void EmailChangeCode(hstring const& value);
        hstring PasswordConfirmEmail() const { return m_passwordConfirmEmail; }
        void PasswordConfirmEmail(hstring const& value);
        hstring PasswordSetCode() const { return m_passwordSetCode; }
        void PasswordSetCode(hstring const& value);
        hstring NewAccountPassword() const { return m_newAccountPassword; }
        void NewAccountPassword(hstring const& value);
        hstring RecoveryEmail() const { return m_recoveryEmail; }
        void RecoveryEmail(hstring const& value);
        hstring RecoveryEmailCode() const { return m_recoveryEmailCode; }
        void RecoveryEmailCode(hstring const& value);
        hstring AccountLockCode() const { return m_accountLockCode; }
        void AccountLockCode(hstring const& value);
        hstring AccountEmail() const { return m_accountEmail; }
        void AccountEmail(hstring const& value);
        int32_t RecoveryChannelIndex() const { return m_recoveryChannelIndex; }
        void RecoveryChannelIndex(int32_t value);
        hstring ConfirmEmail() const { return m_confirmEmail; }
        void ConfirmEmail(hstring const& value);
        hstring RecoveryCode() const { return m_recoveryCode; }
        void RecoveryCode(hstring const& value);
        hstring NewPassword() const { return m_newPassword; }
        void NewPassword(hstring const& value);
        hstring RecoveryTokenStatus() const { return m_recoveryTokenStatus; }
        void RecoveryTokenStatus(hstring const& value);
        hstring AccountPassword() const { return m_accountPassword; }
        void AccountPassword(hstring const& value);
        hstring RegistrationUsername() const { return m_registrationUsername; }
        void RegistrationUsername(hstring const& value);
        hstring RegistrationCode() const { return m_registrationCode; }
        void RegistrationCode(hstring const& value);
        hstring LoginKey() const { return m_loginKey; }
        void LoginKey(hstring const& value);
        hstring TwoFaCode() const { return m_twoFaCode; }
        void TwoFaCode(hstring const& value);
        Microsoft::UI::Xaml::Visibility TwoFaCodeVisibility() const { return m_twoFaCodeVisibility; }
        void TwoFaCodeVisibility(Microsoft::UI::Xaml::Visibility value);
        hstring TwoFaPassword() const { return m_twoFaPassword; }
        void TwoFaPassword(hstring const& value);
        hstring TwoFaSetupCode() const { return m_twoFaSetupCode; }
        void TwoFaSetupCode(hstring const& value);
        hstring TwoFaSetupInfo() const { return m_twoFaSetupInfo; }
        void TwoFaSetupInfo(hstring const& value);
        hstring LoginKeyConfirmEmail() const { return m_loginKeyConfirmEmail; }
        void LoginKeyConfirmEmail(hstring const& value);
        hstring LoginKeyCreateCode() const { return m_loginKeyCreateCode; }
        void LoginKeyCreateCode(hstring const& value);
        hstring LoginKeyCreateName() const { return m_loginKeyCreateName; }
        void LoginKeyCreateName(hstring const& value);
        hstring NewLoginKeyValue() const { return m_newLoginKeyValue; }
        void NewLoginKeyValue(hstring const& value);
        hstring AccountStatus() const { return m_accountStatus; }
        void AccountStatus(hstring const& value);
        bool IsSignedIn() const noexcept { return m_isSignedIn; }
        void IsSignedIn(bool value);
        hstring QrStatus() const { return m_qrStatus; }
        void QrStatus(hstring const& value);
        Microsoft::UI::Xaml::Media::ImageSource QrImageSource() const { return m_qrImageSource; }
        void QrImageSource(Microsoft::UI::Xaml::Media::ImageSource const& value);
        Microsoft::UI::Xaml::Visibility QrImageVisibility() const { return m_qrImageVisibility; }
        void QrImageVisibility(Microsoft::UI::Xaml::Visibility value);
        hstring AccountUsername() const { return m_accountUsername; }
        void AccountUsername(hstring const& value);
        hstring BlacklistStatus() const { return m_blacklistStatus; }
        void BlacklistStatus(hstring const& value);
        hstring AccountHistoryStatus() const { return m_accountHistoryStatus; }
        void AccountHistoryStatus(hstring const& value);
        int32_t OauthProviderIndex() const { return m_oauthProviderIndex; }
        void OauthProviderIndex(int32_t value);
        Microsoft::UI::Xaml::Visibility OAuthGoogleVisibility() const { return m_oAuthGoogleVisibility; }
        void OAuthGoogleVisibility(Microsoft::UI::Xaml::Visibility value);
        Microsoft::UI::Xaml::Visibility OAuthQqVisibility() const { return m_oAuthQqVisibility; }
        void OAuthQqVisibility(Microsoft::UI::Xaml::Visibility value);
        Microsoft::UI::Xaml::Visibility OAuthWechatVisibility() const { return m_oAuthWechatVisibility; }
        void OAuthWechatVisibility(Microsoft::UI::Xaml::Visibility value);
        Entries LoginKeys() const { return m_loginKeys; }
        Entry SelectedLoginKeys() const { return m_selectedLoginKeys; }
        void SelectedLoginKeys(Entry const& value);
        Entries Blacklist() const { return m_blacklist; }
        Entry SelectedBlacklist() const { return m_selectedBlacklist; }
        void SelectedBlacklist(Entry const& value);
        Strings LoginHistory() const { return m_loginHistory; }
        Strings RemoteHistory() const { return m_remoteHistory; }
        DeviceEntries ManagedDevices() const { return m_managedDevices; }
        DeviceEntry SelectedManagedDevice() const { return m_selectedManagedDevice; }
        void SelectedManagedDevice(DeviceEntry const& value);
        hstring ManagedDeviceCountText() const { return m_managedDeviceCountText; }
        hstring ManagedDeviceStatus() const { return m_managedDeviceStatus; }
        void ManagedDeviceStatus(hstring const& value);
        int32_t ManagedDevicePageOffset() const noexcept { return m_managedDevicePageOffset; }
        bool IsManagedDevicePageLoading() const noexcept { return m_isManagedDevicePageLoading; }
        bool CanRefreshManagedDevices() const noexcept { return !m_isManagedDevicePageLoading; }
        void IsManagedDevicePageLoading(bool value);
        bool HasPreviousManagedDevicePage() const noexcept { return !m_isManagedDevicePageLoading && m_managedDevicePageOffset > 0; }
        bool HasNextManagedDevicePage() const noexcept { return !m_isManagedDevicePageLoading && m_managedDeviceNextOffset >= 0; }
        void UpdateManagedDevicePage(Windows::Foundation::Collections::IVectorView<DeviceEntry> const& entries,
                                     hstring const& countText, int32_t offset, int32_t nextOffset);
        void RequestManagedDevicePage(int32_t offset);
        void RequestPreviousManagedDevicePage();
        void RequestNextManagedDevicePage();
        void RequestRefreshManagedDevices();
        void RequestManagedDeviceAction(hstring const& action, DeviceEntry const& device);
        void RequestAction(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args)
        {
            m_actions.RequestAction(sender, args);
        }
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler)
        {
            return m_actions.ActionRequested(handler);
        }
        void ActionRequested(event_token const& token) noexcept { m_actions.ActionRequested(token); }
        event_token ManagedDevicePageRequested(Windows::Foundation::EventHandler<int32_t> const& handler);
        void ManagedDevicePageRequested(event_token const& token) noexcept;
        event_token ManagedDeviceActionRequested(Windows::Foundation::TypedEventHandler<DeviceEntry, hstring> const& handler);
        void ManagedDeviceActionRequested(event_token const& token) noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler) { return m_propertyChanged.add(handler); }
        void PropertyChanged(event_token const& token) noexcept { m_propertyChanged.remove(token); }

    private:
        hstring m_accountSecurityStatus{};
        hstring m_newAccountEmail{};
        hstring m_currentAccountPassword{};
        hstring m_emailChangeCode{};
        hstring m_passwordConfirmEmail{};
        hstring m_passwordSetCode{};
        hstring m_newAccountPassword{};
        hstring m_recoveryEmail{};
        hstring m_recoveryEmailCode{};
        hstring m_accountLockCode{};
        hstring m_accountEmail{};
        int32_t m_recoveryChannelIndex{};
        hstring m_confirmEmail{};
        hstring m_recoveryCode{};
        hstring m_newPassword{};
        hstring m_recoveryTokenStatus{};
        hstring m_accountPassword{};
        hstring m_registrationUsername{};
        hstring m_registrationCode{};
        hstring m_loginKey{};
        hstring m_twoFaCode{};
        Microsoft::UI::Xaml::Visibility m_twoFaCodeVisibility{Microsoft::UI::Xaml::Visibility::Collapsed};
        hstring m_twoFaPassword{};
        hstring m_twoFaSetupCode{};
        hstring m_twoFaSetupInfo{};
        hstring m_loginKeyConfirmEmail{};
        hstring m_loginKeyCreateCode{};
        hstring m_loginKeyCreateName{};
        hstring m_newLoginKeyValue{};
        hstring m_accountStatus{};
        bool m_isSignedIn{};
        hstring m_qrStatus{};
        Microsoft::UI::Xaml::Media::ImageSource m_qrImageSource{nullptr};
        Microsoft::UI::Xaml::Visibility m_qrImageVisibility{Microsoft::UI::Xaml::Visibility::Collapsed};
        hstring m_accountUsername{};
        hstring m_blacklistStatus{};
        hstring m_accountHistoryStatus{};
        int32_t m_oauthProviderIndex{};
        Microsoft::UI::Xaml::Visibility m_oAuthGoogleVisibility{Microsoft::UI::Xaml::Visibility::Collapsed};
        Microsoft::UI::Xaml::Visibility m_oAuthQqVisibility{Microsoft::UI::Xaml::Visibility::Collapsed};
        Microsoft::UI::Xaml::Visibility m_oAuthWechatVisibility{Microsoft::UI::Xaml::Visibility::Collapsed};
        winrt::Osmium::ViewModels::PageActionViewModel m_actions;
        Entries m_loginKeys{single_threaded_observable_vector<Entry>()};
        Entry m_selectedLoginKeys{nullptr};
        Entries m_blacklist{single_threaded_observable_vector<Entry>()};
        Entry m_selectedBlacklist{nullptr};
        Strings m_loginHistory{single_threaded_observable_vector<hstring>()};
        Strings m_remoteHistory{single_threaded_observable_vector<hstring>()};
        DeviceEntries m_managedDevices{single_threaded_observable_vector<DeviceEntry>()};
        DeviceEntry m_selectedManagedDevice{nullptr};
        hstring m_managedDeviceCountText{}, m_managedDeviceStatus{};
        int32_t m_managedDevicePageOffset{}, m_managedDeviceNextOffset{-1};
        bool m_isManagedDevicePageLoading{};
        event<Windows::Foundation::EventHandler<int32_t>> m_managedDevicePageRequested;
        event<Windows::Foundation::TypedEventHandler<DeviceEntry, hstring>> m_managedDeviceActionRequested;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct AccountViewModel : AccountViewModelT<AccountViewModel, implementation::AccountViewModel> {};
}
