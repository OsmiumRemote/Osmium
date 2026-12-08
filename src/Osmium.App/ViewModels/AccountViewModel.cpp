#include "XamlWorkaround.h"
#include "ViewModels/AccountViewModel.h"
#if __has_include("ViewModels/AccountViewModel.g.cpp")
#include "ViewModels/AccountViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    void AccountViewModel::AccountSecurityStatus(hstring const& value)
    {
        if (accountSecurityStatus_ == value) return;
        accountSecurityStatus_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountSecurityStatus"});
    }

    void AccountViewModel::NewAccountEmail(hstring const& value)
    {
        if (newAccountEmail_ == value) return;
        newAccountEmail_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"NewAccountEmail"});
    }

    void AccountViewModel::CurrentAccountPassword(hstring const& value)
    {
        if (currentAccountPassword_ == value) return;
        currentAccountPassword_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"CurrentAccountPassword"});
    }

    void AccountViewModel::EmailChangeCode(hstring const& value)
    {
        if (emailChangeCode_ == value) return;
        emailChangeCode_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"EmailChangeCode"});
    }

    void AccountViewModel::PasswordConfirmEmail(hstring const& value)
    {
        if (passwordConfirmEmail_ == value) return;
        passwordConfirmEmail_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"PasswordConfirmEmail"});
    }

    void AccountViewModel::PasswordSetCode(hstring const& value)
    {
        if (passwordSetCode_ == value) return;
        passwordSetCode_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"PasswordSetCode"});
    }

    void AccountViewModel::NewAccountPassword(hstring const& value)
    {
        if (newAccountPassword_ == value) return;
        newAccountPassword_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"NewAccountPassword"});
    }

    void AccountViewModel::RecoveryEmail(hstring const& value)
    {
        if (recoveryEmail_ == value) return;
        recoveryEmail_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RecoveryEmail"});
    }

    void AccountViewModel::RecoveryEmailCode(hstring const& value)
    {
        if (recoveryEmailCode_ == value) return;
        recoveryEmailCode_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RecoveryEmailCode"});
    }

    void AccountViewModel::AccountLockCode(hstring const& value)
    {
        if (accountLockCode_ == value) return;
        accountLockCode_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountLockCode"});
    }

    void AccountViewModel::AccountEmail(hstring const& value)
    {
        if (accountEmail_ == value) return;
        accountEmail_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountEmail"});
    }

    void AccountViewModel::RecoveryChannelIndex(int32_t value)
    {
        if (recoveryChannelIndex_ == value) return;
        recoveryChannelIndex_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RecoveryChannelIndex"});
    }

    void AccountViewModel::ConfirmEmail(hstring const& value)
    {
        if (confirmEmail_ == value) return;
        confirmEmail_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"ConfirmEmail"});
    }

    void AccountViewModel::RecoveryCode(hstring const& value)
    {
        if (recoveryCode_ == value) return;
        recoveryCode_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RecoveryCode"});
    }

    void AccountViewModel::NewPassword(hstring const& value)
    {
        if (newPassword_ == value) return;
        newPassword_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"NewPassword"});
    }

    void AccountViewModel::RecoveryTokenStatus(hstring const& value)
    {
        if (recoveryTokenStatus_ == value) return;
        recoveryTokenStatus_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RecoveryTokenStatus"});
    }

    void AccountViewModel::AccountPassword(hstring const& value)
    {
        if (accountPassword_ == value) return;
        accountPassword_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountPassword"});
    }

    void AccountViewModel::RegistrationUsername(hstring const& value)
    {
        if (registrationUsername_ == value) return;
        registrationUsername_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RegistrationUsername"});
    }

    void AccountViewModel::RegistrationCode(hstring const& value)
    {
        if (registrationCode_ == value) return;
        registrationCode_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RegistrationCode"});
    }

    void AccountViewModel::LoginKey(hstring const& value)
    {
        if (loginKey_ == value) return;
        loginKey_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"LoginKey"});
    }

    void AccountViewModel::TwoFaCode(hstring const& value)
    {
        if (twoFaCode_ == value) return;
        twoFaCode_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TwoFaCode"});
    }

    void AccountViewModel::TwoFaCodeVisibility(Microsoft::UI::Xaml::Visibility value)
    {
        if (twoFaCodeVisibility_ == value) return;
        twoFaCodeVisibility_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TwoFaCodeVisibility"});
    }

    void AccountViewModel::TwoFaPassword(hstring const& value)
    {
        if (twoFaPassword_ == value) return;
        twoFaPassword_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TwoFaPassword"});
    }

    void AccountViewModel::TwoFaSetupCode(hstring const& value)
    {
        if (twoFaSetupCode_ == value) return;
        twoFaSetupCode_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TwoFaSetupCode"});
    }

    void AccountViewModel::TwoFaSetupInfo(hstring const& value)
    {
        if (twoFaSetupInfo_ == value) return;
        twoFaSetupInfo_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TwoFaSetupInfo"});
    }

    void AccountViewModel::LoginKeyConfirmEmail(hstring const& value)
    {
        if (loginKeyConfirmEmail_ == value) return;
        loginKeyConfirmEmail_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"LoginKeyConfirmEmail"});
    }

    void AccountViewModel::LoginKeyCreateCode(hstring const& value)
    {
        if (loginKeyCreateCode_ == value) return;
        loginKeyCreateCode_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"LoginKeyCreateCode"});
    }

    void AccountViewModel::LoginKeyCreateName(hstring const& value)
    {
        if (loginKeyCreateName_ == value) return;
        loginKeyCreateName_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"LoginKeyCreateName"});
    }

    void AccountViewModel::NewLoginKeyValue(hstring const& value)
    {
        if (newLoginKeyValue_ == value) return;
        newLoginKeyValue_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"NewLoginKeyValue"});
    }

    void AccountViewModel::AccountStatus(hstring const& value)
    {
        if (accountStatus_ == value) return;
        accountStatus_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountStatus"});
    }

    void AccountViewModel::QrStatus(hstring const& value)
    {
        if (qrStatus_ == value) return;
        qrStatus_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"QrStatus"});
    }

    void AccountViewModel::QrImageSource(Microsoft::UI::Xaml::Media::ImageSource const& value)
    {
        if (qrImageSource_ == value) return;
        qrImageSource_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"QrImageSource"});
    }

    void AccountViewModel::QrImageVisibility(Microsoft::UI::Xaml::Visibility value)
    {
        if (qrImageVisibility_ == value) return;
        qrImageVisibility_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"QrImageVisibility"});
    }

    void AccountViewModel::AccountUsername(hstring const& value)
    {
        if (accountUsername_ == value) return;
        accountUsername_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountUsername"});
    }

    void AccountViewModel::BlacklistStatus(hstring const& value)
    {
        if (blacklistStatus_ == value) return;
        blacklistStatus_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"BlacklistStatus"});
    }

    void AccountViewModel::AccountHistoryStatus(hstring const& value)
    {
        if (accountHistoryStatus_ == value) return;
        accountHistoryStatus_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountHistoryStatus"});
    }

    void AccountViewModel::OauthProviderIndex(int32_t value)
    {
        if (oauthProviderIndex_ == value) return;
        oauthProviderIndex_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"OauthProviderIndex"});
    }

    void AccountViewModel::OAuthGoogleVisibility(Microsoft::UI::Xaml::Visibility value)
    {
        if (oAuthGoogleVisibility_ == value) return;
        oAuthGoogleVisibility_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"OAuthGoogleVisibility"});
    }

    void AccountViewModel::OAuthQqVisibility(Microsoft::UI::Xaml::Visibility value)
    {
        if (oAuthQqVisibility_ == value) return;
        oAuthQqVisibility_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"OAuthQqVisibility"});
    }

    void AccountViewModel::OAuthWechatVisibility(Microsoft::UI::Xaml::Visibility value)
    {
        if (oAuthWechatVisibility_ == value) return;
        oAuthWechatVisibility_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"OAuthWechatVisibility"});
    }

    void AccountViewModel::SelectedLoginKeys(Entry const& value)
    {
        if (selectedLoginKeys_ == value) return;
        selectedLoginKeys_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SelectedLoginKeys"});
    }

    void AccountViewModel::SelectedBlacklist(Entry const& value)
    {
        if (selectedBlacklist_ == value) return;
        selectedBlacklist_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SelectedBlacklist"});
    }
}
