export module Osmium.Core.AccountService;

import std;
import winrt.Windows.Data.Json;
import Osmium.Core.AccountHttpClient;
import Osmium.Core.AccountModels;
import Osmium.Core.SettingsService;

export namespace Osmium::Core
{
    class AccountService final
    {
    public:
        explicit AccountService(SettingsService const& settings);
        AccountApiResult Login(std::wstring_view email, std::wstring_view password);
        AccountApiResult GetRegistrationConfig();
        AccountApiResult SendRegistrationCode(std::wstring_view email);
        AccountApiResult ConfirmRegistration(std::wstring_view email, std::wstring_view username,
            std::wstring_view password, std::wstring_view code);
        AccountApiResult LookupAccountRecovery(std::wstring_view email);
        AccountApiResult SendPasswordResetCode(std::wstring_view recoveryToken, std::wstring_view channel,
            std::wstring_view confirmEmail);
        AccountApiResult ConfirmPasswordReset(std::wstring_view recoveryToken, std::wstring_view channel,
            std::wstring_view confirmEmail, std::wstring_view code, std::wstring_view newPassword);
        AccountApiResult SendRecoveryLoginCode(std::wstring_view recoveryToken, std::wstring_view confirmEmail);
        AccountApiResult ConfirmRecoveryLogin(std::wstring_view recoveryToken, std::wstring_view confirmEmail,
            std::wstring_view code);
        std::wstring ResolveServiceUrl(std::wstring_view url) const;
        AccountApiResult PollChallenge(std::wstring_view pollUrl, std::wstring_view challengeSecret);
        bool ApplyChallengeLoginSession(AccountApiResult const& result);
        AccountApiResult CreateQrLogin();
        AccountApiResult PollQrLoginStatus(std::wstring_view pollPath, std::wstring_view pollSecret);
        AccountApiResult CancelQrLogin(std::wstring_view qrId, std::wstring_view pollSecret);
        bool ApplyQrLoginSession(winrt::Windows::Data::Json::JsonObject const& statusData);
        AccountApiResult GetOAuthProviders();
        AccountApiResult GetOAuthBindings();
        AccountApiResult StartOAuthLogin(std::wstring_view provider);
        AccountApiResult CancelOAuthLogin(std::wstring_view state, std::wstring_view pollSecret);
        AccountApiResult CompleteOAuthLogin(std::wstring_view provider);
        AccountApiResult CompleteOAuthBinding(std::wstring_view provider);
        AccountApiResult UnbindOAuthProvider(std::wstring_view provider);
        AccountApiResult PollOAuthStatus(std::wstring_view pollPath, std::wstring_view pollSecret);
        AccountApiResult LoginWithKey(std::wstring_view loginKey);
        AccountApiResult VerifyTwoFaLogin(std::wstring_view token, std::wstring_view code);
        AccountApiResult RefreshLtoken();
        AccountApiResult RefreshDevices();
        AccountApiResult RefreshAccountStatus();
        AccountApiResult LogoutRemote(bool revokeAll = false);
        void StageServiceSessionForElevation();
        AccountApiResult SendEmailChangeCode(std::wstring_view currentPassword,
            std::wstring_view currentEmail, std::wstring_view newEmail);
        AccountApiResult ConfirmEmailChange(std::wstring_view currentPassword,
            std::wstring_view newEmail, std::wstring_view code);
        AccountApiResult SendSetPasswordCode(std::wstring_view confirmEmail);
        AccountApiResult ConfirmSetPassword(std::wstring_view code, std::wstring_view newPassword);
        AccountApiResult SendRecoveryEmailCode(std::wstring_view password, std::wstring_view currentEmail,
            std::wstring_view recoveryEmail);
        AccountApiResult ConfirmRecoveryEmail(std::wstring_view password, std::wstring_view recoveryEmail,
            std::wstring_view code);
        AccountApiResult SendRemoveRecoveryEmailCode(std::wstring_view password, std::wstring_view confirmEmail);
        AccountApiResult RemoveRecoveryEmail(std::wstring_view password, std::wstring_view code);
        AccountApiResult SendLockCode(std::wstring_view confirmEmail);
        AccountApiResult ConfirmLock(std::wstring_view code);
        AccountApiResult SendUnlockCode(std::wstring_view confirmEmail, std::wstring_view channel);
        AccountApiResult ConfirmUnlock(std::wstring_view code, std::wstring_view channel);
        AccountApiResult RenameDevice(std::wstring_view deviceId, std::wstring_view customName);
        AccountApiResult RemoveDevice(std::wstring_view deviceId);
        AccountApiResult RequestDeviceUpdate(std::wstring_view deviceId);
        AccountApiResult UpdateUsername(std::wstring_view username);
        AccountApiResult UpdateProfile(std::optional<std::wstring_view> username, std::optional<std::wstring_view> avatarData);
        AccountApiResult DeleteAccount(std::wstring_view password);
        AccountApiResult GetDevicesPage(int offset = 0);
        AccountApiResult GetLoginHistory(std::optional<std::wstring_view> cursor = std::nullopt);
        AccountApiResult GetRemoteHistory(std::optional<std::wstring_view> cursor = std::nullopt);
        AccountApiResult GetQuickLaunchApps();
        AccountApiResult AddQuickLaunchApp(std::wstring_view deviceId, std::wstring_view name,
            std::wstring_view executablePath, std::optional<std::wstring_view> iconData = std::nullopt);
        AccountApiResult DeleteQuickLaunchApp(std::wstring_view appId);
        AccountApiResult GetBlacklist();
        AccountApiResult RemoveBlacklistUser(std::wstring_view blockedUserId);
        AccountApiResult StartTwoFaSetup(std::wstring_view password);
        AccountApiResult ConfirmTwoFaSetup(std::wstring_view setupToken, std::wstring_view code);
        AccountApiResult RemoveTwoFa(std::wstring_view password);
        AccountApiResult GetLoginKeys();
        AccountApiResult StartCreateLoginKeySendCode(std::wstring_view confirmEmail);
        AccountApiResult CreateLoginKey(std::wstring_view code, std::wstring_view name);
        AccountApiResult DeleteLoginKey(std::wstring_view id);
        AccountApiResult GetTouchLayouts(std::optional<std::wstring_view> cursor = std::nullopt);
        AccountApiResult ChangeTouchLayout(std::int64_t revision, std::optional<winrt::Windows::Data::Json::JsonObject> layout,
            std::optional<std::wstring_view> removed);
        AccountApiResult GetLayoutExchange(std::wstring_view view, std::optional<std::wstring_view> cursor,
            std::optional<std::wstring_view> search, std::optional<std::wstring_view> game);
        AccountApiResult GetSharedTouchLayout(std::wstring_view view, std::wstring_view id);
        AccountApiResult GetTouchLayoutGames(std::optional<std::wstring_view> cursor, std::wstring_view search);
        AccountApiResult ImportTouchLayout(std::wstring_view view, std::wstring_view id);
        std::vector<AccountDevice> Devices() const;
        bool ApplyDeviceSync(winrt::Windows::Data::Json::JsonObject const& message);
        RemotePowerResult SendRemotePower(std::wstring_view deviceId, std::wstring_view action);
        void Logout();
        bool IsLoggedIn() const noexcept;
        bool IsLocked() const noexcept;
        bool IsProfileComplete() const noexcept;
        std::wstring const& Email() const noexcept;
        std::wstring const& Username() const noexcept;
        std::wstring const& UserId() const noexcept;
        std::wstring const& CurrentLtoken() const noexcept;
        bool HasEmail() const noexcept;
        bool HasPassword() const noexcept;
        bool TwoFaEnabled() const noexcept;
        std::wstring const& RecoveryEmail() const noexcept;

    private:
        AccountApiResult SendAuthenticatedRequest(std::wstring_view method, std::wstring_view path,
            std::optional<winrt::Windows::Data::Json::JsonObject> body = std::nullopt);
        void LoadPersistedSession();
        bool ApplyLoginSession(winrt::Windows::Data::Json::JsonObject const& loginData);
        void PersistSession();

        std::filesystem::path dataDirectory_;
        bool serviceHostMode_{};
        LocalProfile profile_;
        AccountHttpClient http_;
        std::wstring userId_;
        std::wstring email_;
        std::wstring username_;
        mutable std::mutex devicesMutex_;
        std::vector<AccountDevice> devices_;
        std::uint64_t devicesRevision_{};
        std::wstring stoken_;
        std::wstring ltoken_;
        std::wstring recoveryEmail_;
        std::wstring avatarData_;
        bool hasEmail_{true};
        bool hasRecoveryEmail_{};
        bool hasPassword_{true};
        bool twoFaEnabled_{};
        std::wstring accountStatus_{L"unknown"};
        bool locked_{};
        std::wstring lockedAt_;
        long long stokenExpiresAtUnix_{};
        long long ltokenExpiresAtUnix_{};
    };
}
