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

        AccountViewModel() = default;
        hstring AccountSecurityStatus() const { return accountSecurityStatus_; }
        void AccountSecurityStatus(hstring const& value);
        hstring NewAccountEmail() const { return newAccountEmail_; }
        void NewAccountEmail(hstring const& value);
        hstring CurrentAccountPassword() const { return currentAccountPassword_; }
        void CurrentAccountPassword(hstring const& value);
        hstring EmailChangeCode() const { return emailChangeCode_; }
        void EmailChangeCode(hstring const& value);
        hstring PasswordConfirmEmail() const { return passwordConfirmEmail_; }
        void PasswordConfirmEmail(hstring const& value);
        hstring PasswordSetCode() const { return passwordSetCode_; }
        void PasswordSetCode(hstring const& value);
        hstring NewAccountPassword() const { return newAccountPassword_; }
        void NewAccountPassword(hstring const& value);
        hstring RecoveryEmail() const { return recoveryEmail_; }
        void RecoveryEmail(hstring const& value);
        hstring RecoveryEmailCode() const { return recoveryEmailCode_; }
        void RecoveryEmailCode(hstring const& value);
        hstring AccountLockCode() const { return accountLockCode_; }
        void AccountLockCode(hstring const& value);
        hstring AccountEmail() const { return accountEmail_; }
        void AccountEmail(hstring const& value);
        int32_t RecoveryChannelIndex() const { return recoveryChannelIndex_; }
        void RecoveryChannelIndex(int32_t value);
        hstring ConfirmEmail() const { return confirmEmail_; }
        void ConfirmEmail(hstring const& value);
        hstring RecoveryCode() const { return recoveryCode_; }
        void RecoveryCode(hstring const& value);
        hstring NewPassword() const { return newPassword_; }
        void NewPassword(hstring const& value);
        hstring RecoveryTokenStatus() const { return recoveryTokenStatus_; }
        void RecoveryTokenStatus(hstring const& value);
        hstring AccountPassword() const { return accountPassword_; }
        void AccountPassword(hstring const& value);
        hstring RegistrationUsername() const { return registrationUsername_; }
        void RegistrationUsername(hstring const& value);
        hstring RegistrationCode() const { return registrationCode_; }
        void RegistrationCode(hstring const& value);
        hstring LoginKey() const { return loginKey_; }
        void LoginKey(hstring const& value);
        hstring TwoFaCode() const { return twoFaCode_; }
        void TwoFaCode(hstring const& value);
        Microsoft::UI::Xaml::Visibility TwoFaCodeVisibility() const { return twoFaCodeVisibility_; }
        void TwoFaCodeVisibility(Microsoft::UI::Xaml::Visibility value);
        hstring TwoFaPassword() const { return twoFaPassword_; }
        void TwoFaPassword(hstring const& value);
        hstring TwoFaSetupCode() const { return twoFaSetupCode_; }
        void TwoFaSetupCode(hstring const& value);
        hstring TwoFaSetupInfo() const { return twoFaSetupInfo_; }
        void TwoFaSetupInfo(hstring const& value);
        hstring LoginKeyConfirmEmail() const { return loginKeyConfirmEmail_; }
        void LoginKeyConfirmEmail(hstring const& value);
        hstring LoginKeyCreateCode() const { return loginKeyCreateCode_; }
        void LoginKeyCreateCode(hstring const& value);
        hstring LoginKeyCreateName() const { return loginKeyCreateName_; }
        void LoginKeyCreateName(hstring const& value);
        hstring NewLoginKeyValue() const { return newLoginKeyValue_; }
        void NewLoginKeyValue(hstring const& value);
        hstring AccountStatus() const { return accountStatus_; }
        void AccountStatus(hstring const& value);
        hstring QrStatus() const { return qrStatus_; }
        void QrStatus(hstring const& value);
        Microsoft::UI::Xaml::Media::ImageSource QrImageSource() const { return qrImageSource_; }
        void QrImageSource(Microsoft::UI::Xaml::Media::ImageSource const& value);
        Microsoft::UI::Xaml::Visibility QrImageVisibility() const { return qrImageVisibility_; }
        void QrImageVisibility(Microsoft::UI::Xaml::Visibility value);
        hstring AccountUsername() const { return accountUsername_; }
        void AccountUsername(hstring const& value);
        hstring BlacklistStatus() const { return blacklistStatus_; }
        void BlacklistStatus(hstring const& value);
        hstring AccountHistoryStatus() const { return accountHistoryStatus_; }
        void AccountHistoryStatus(hstring const& value);
        int32_t OauthProviderIndex() const { return oauthProviderIndex_; }
        void OauthProviderIndex(int32_t value);
        Microsoft::UI::Xaml::Visibility OAuthGoogleVisibility() const { return oAuthGoogleVisibility_; }
        void OAuthGoogleVisibility(Microsoft::UI::Xaml::Visibility value);
        Microsoft::UI::Xaml::Visibility OAuthQqVisibility() const { return oAuthQqVisibility_; }
        void OAuthQqVisibility(Microsoft::UI::Xaml::Visibility value);
        Microsoft::UI::Xaml::Visibility OAuthWechatVisibility() const { return oAuthWechatVisibility_; }
        void OAuthWechatVisibility(Microsoft::UI::Xaml::Visibility value);
        Entries LoginKeys() const { return loginKeys_; }
        Entry SelectedLoginKeys() const { return selectedLoginKeys_; }
        void SelectedLoginKeys(Entry const& value);
        Entries Blacklist() const { return blacklist_; }
        Entry SelectedBlacklist() const { return selectedBlacklist_; }
        void SelectedBlacklist(Entry const& value);
        Strings LoginHistory() const { return loginHistory_; }
        Strings RemoteHistory() const { return remoteHistory_; }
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
        hstring accountSecurityStatus_{};
        hstring newAccountEmail_{};
        hstring currentAccountPassword_{};
        hstring emailChangeCode_{};
        hstring passwordConfirmEmail_{};
        hstring passwordSetCode_{};
        hstring newAccountPassword_{};
        hstring recoveryEmail_{};
        hstring recoveryEmailCode_{};
        hstring accountLockCode_{};
        hstring accountEmail_{};
        int32_t recoveryChannelIndex_{};
        hstring confirmEmail_{};
        hstring recoveryCode_{};
        hstring newPassword_{};
        hstring recoveryTokenStatus_{};
        hstring accountPassword_{};
        hstring registrationUsername_{};
        hstring registrationCode_{};
        hstring loginKey_{};
        hstring twoFaCode_{};
        Microsoft::UI::Xaml::Visibility twoFaCodeVisibility_{Microsoft::UI::Xaml::Visibility::Collapsed};
        hstring twoFaPassword_{};
        hstring twoFaSetupCode_{};
        hstring twoFaSetupInfo_{};
        hstring loginKeyConfirmEmail_{};
        hstring loginKeyCreateCode_{};
        hstring loginKeyCreateName_{};
        hstring newLoginKeyValue_{};
        hstring accountStatus_{};
        hstring qrStatus_{};
        Microsoft::UI::Xaml::Media::ImageSource qrImageSource_{nullptr};
        Microsoft::UI::Xaml::Visibility qrImageVisibility_{Microsoft::UI::Xaml::Visibility::Collapsed};
        hstring accountUsername_{};
        hstring blacklistStatus_{};
        hstring accountHistoryStatus_{};
        int32_t oauthProviderIndex_{};
        Microsoft::UI::Xaml::Visibility oAuthGoogleVisibility_{Microsoft::UI::Xaml::Visibility::Collapsed};
        Microsoft::UI::Xaml::Visibility oAuthQqVisibility_{Microsoft::UI::Xaml::Visibility::Collapsed};
        Microsoft::UI::Xaml::Visibility oAuthWechatVisibility_{Microsoft::UI::Xaml::Visibility::Collapsed};
        winrt::Osmium::ViewModels::PageActionViewModel actions_;
        Entries loginKeys_{single_threaded_observable_vector<Entry>()};
        Entry selectedLoginKeys_{nullptr};
        Entries blacklist_{single_threaded_observable_vector<Entry>()};
        Entry selectedBlacklist_{nullptr};
        Strings loginHistory_{single_threaded_observable_vector<hstring>()};
        Strings remoteHistory_{single_threaded_observable_vector<hstring>()};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct AccountViewModel : AccountViewModelT<AccountViewModel, implementation::AccountViewModel> {};
}
