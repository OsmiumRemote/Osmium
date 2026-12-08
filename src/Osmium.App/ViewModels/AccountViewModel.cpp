#include "XamlWorkaround.h"
#include "ViewModels/AccountViewModel.h"
#if __has_include("ViewModels/AccountViewModel.g.cpp")
#include "ViewModels/AccountViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    void AccountViewModel::AccountSecurityStatus(hstring const& value)
    {
        if (m_accountSecurityStatus == value) return;
        m_accountSecurityStatus = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountSecurityStatus"});
    }

    void AccountViewModel::NewAccountEmail(hstring const& value)
    {
        if (m_newAccountEmail == value) return;
        m_newAccountEmail = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"NewAccountEmail"});
    }

    void AccountViewModel::CurrentAccountPassword(hstring const& value)
    {
        if (m_currentAccountPassword == value) return;
        m_currentAccountPassword = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"CurrentAccountPassword"});
    }

    void AccountViewModel::EmailChangeCode(hstring const& value)
    {
        if (m_emailChangeCode == value) return;
        m_emailChangeCode = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"EmailChangeCode"});
    }

    void AccountViewModel::PasswordConfirmEmail(hstring const& value)
    {
        if (m_passwordConfirmEmail == value) return;
        m_passwordConfirmEmail = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"PasswordConfirmEmail"});
    }

    void AccountViewModel::PasswordSetCode(hstring const& value)
    {
        if (m_passwordSetCode == value) return;
        m_passwordSetCode = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"PasswordSetCode"});
    }

    void AccountViewModel::NewAccountPassword(hstring const& value)
    {
        if (m_newAccountPassword == value) return;
        m_newAccountPassword = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"NewAccountPassword"});
    }

    void AccountViewModel::RecoveryEmail(hstring const& value)
    {
        if (m_recoveryEmail == value) return;
        m_recoveryEmail = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RecoveryEmail"});
    }

    void AccountViewModel::RecoveryEmailCode(hstring const& value)
    {
        if (m_recoveryEmailCode == value) return;
        m_recoveryEmailCode = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RecoveryEmailCode"});
    }

    void AccountViewModel::AccountLockCode(hstring const& value)
    {
        if (m_accountLockCode == value) return;
        m_accountLockCode = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountLockCode"});
    }

    void AccountViewModel::AccountEmail(hstring const& value)
    {
        if (m_accountEmail == value) return;
        m_accountEmail = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountEmail"});
    }

    void AccountViewModel::RecoveryChannelIndex(int32_t value)
    {
        if (m_recoveryChannelIndex == value) return;
        m_recoveryChannelIndex = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RecoveryChannelIndex"});
    }

    void AccountViewModel::ConfirmEmail(hstring const& value)
    {
        if (m_confirmEmail == value) return;
        m_confirmEmail = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"ConfirmEmail"});
    }

    void AccountViewModel::RecoveryCode(hstring const& value)
    {
        if (m_recoveryCode == value) return;
        m_recoveryCode = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RecoveryCode"});
    }

    void AccountViewModel::NewPassword(hstring const& value)
    {
        if (m_newPassword == value) return;
        m_newPassword = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"NewPassword"});
    }

    void AccountViewModel::RecoveryTokenStatus(hstring const& value)
    {
        if (m_recoveryTokenStatus == value) return;
        m_recoveryTokenStatus = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RecoveryTokenStatus"});
    }

    void AccountViewModel::AccountPassword(hstring const& value)
    {
        if (m_accountPassword == value) return;
        m_accountPassword = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountPassword"});
    }

    void AccountViewModel::RegistrationUsername(hstring const& value)
    {
        if (m_registrationUsername == value) return;
        m_registrationUsername = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RegistrationUsername"});
    }

    void AccountViewModel::RegistrationCode(hstring const& value)
    {
        if (m_registrationCode == value) return;
        m_registrationCode = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"RegistrationCode"});
    }

    void AccountViewModel::LoginKey(hstring const& value)
    {
        if (m_loginKey == value) return;
        m_loginKey = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"LoginKey"});
    }

    void AccountViewModel::TwoFaCode(hstring const& value)
    {
        if (m_twoFaCode == value) return;
        m_twoFaCode = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TwoFaCode"});
    }

    void AccountViewModel::TwoFaCodeVisibility(Microsoft::UI::Xaml::Visibility value)
    {
        if (m_twoFaCodeVisibility == value) return;
        m_twoFaCodeVisibility = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TwoFaCodeVisibility"});
    }

    void AccountViewModel::TwoFaPassword(hstring const& value)
    {
        if (m_twoFaPassword == value) return;
        m_twoFaPassword = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TwoFaPassword"});
    }

    void AccountViewModel::TwoFaSetupCode(hstring const& value)
    {
        if (m_twoFaSetupCode == value) return;
        m_twoFaSetupCode = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TwoFaSetupCode"});
    }

    void AccountViewModel::TwoFaSetupInfo(hstring const& value)
    {
        if (m_twoFaSetupInfo == value) return;
        m_twoFaSetupInfo = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TwoFaSetupInfo"});
    }

    void AccountViewModel::LoginKeyConfirmEmail(hstring const& value)
    {
        if (m_loginKeyConfirmEmail == value) return;
        m_loginKeyConfirmEmail = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"LoginKeyConfirmEmail"});
    }

    void AccountViewModel::LoginKeyCreateCode(hstring const& value)
    {
        if (m_loginKeyCreateCode == value) return;
        m_loginKeyCreateCode = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"LoginKeyCreateCode"});
    }

    void AccountViewModel::LoginKeyCreateName(hstring const& value)
    {
        if (m_loginKeyCreateName == value) return;
        m_loginKeyCreateName = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"LoginKeyCreateName"});
    }

    void AccountViewModel::NewLoginKeyValue(hstring const& value)
    {
        if (m_newLoginKeyValue == value) return;
        m_newLoginKeyValue = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"NewLoginKeyValue"});
    }

    void AccountViewModel::AccountStatus(hstring const& value)
    {
        if (m_accountStatus == value) return;
        m_accountStatus = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountStatus"});
    }

    void AccountViewModel::IsSignedIn(bool value)
    {
        if (m_isSignedIn == value) return;
        m_isSignedIn = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{ L"IsSignedIn" });
    }

    void AccountViewModel::QrStatus(hstring const& value)
    {
        if (m_qrStatus == value) return;
        m_qrStatus = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"QrStatus"});
    }

    void AccountViewModel::QrImageSource(Microsoft::UI::Xaml::Media::ImageSource const& value)
    {
        if (m_qrImageSource == value) return;
        m_qrImageSource = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"QrImageSource"});
    }

    void AccountViewModel::QrImageVisibility(Microsoft::UI::Xaml::Visibility value)
    {
        if (m_qrImageVisibility == value) return;
        m_qrImageVisibility = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"QrImageVisibility"});
    }

    void AccountViewModel::AccountUsername(hstring const& value)
    {
        if (m_accountUsername == value) return;
        m_accountUsername = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountUsername"});
    }

    void AccountViewModel::BlacklistStatus(hstring const& value)
    {
        if (m_blacklistStatus == value) return;
        m_blacklistStatus = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"BlacklistStatus"});
    }

    void AccountViewModel::AccountHistoryStatus(hstring const& value)
    {
        if (m_accountHistoryStatus == value) return;
        m_accountHistoryStatus = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"AccountHistoryStatus"});
    }

    void AccountViewModel::OauthProviderIndex(int32_t value)
    {
        if (m_oauthProviderIndex == value) return;
        m_oauthProviderIndex = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"OauthProviderIndex"});
    }

    void AccountViewModel::OAuthGoogleVisibility(Microsoft::UI::Xaml::Visibility value)
    {
        if (m_oAuthGoogleVisibility == value) return;
        m_oAuthGoogleVisibility = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"OAuthGoogleVisibility"});
    }

    void AccountViewModel::OAuthQqVisibility(Microsoft::UI::Xaml::Visibility value)
    {
        if (m_oAuthQqVisibility == value) return;
        m_oAuthQqVisibility = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"OAuthQqVisibility"});
    }

    void AccountViewModel::OAuthWechatVisibility(Microsoft::UI::Xaml::Visibility value)
    {
        if (m_oAuthWechatVisibility == value) return;
        m_oAuthWechatVisibility = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"OAuthWechatVisibility"});
    }

    void AccountViewModel::SelectedLoginKeys(Entry const& value)
    {
        if (m_selectedLoginKeys == value) return;
        m_selectedLoginKeys = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SelectedLoginKeys"});
    }

    void AccountViewModel::SelectedBlacklist(Entry const& value)
    {
        if (m_selectedBlacklist == value) return;
        m_selectedBlacklist = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SelectedBlacklist"});
    }
}
