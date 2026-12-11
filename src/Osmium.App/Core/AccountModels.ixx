export module Osmium.Core.AccountModels;

import std;
import winrt.Windows.Data.Json;

namespace
{
    // Account devices report their OS as free text; keep the legacy mobile-platform exclusions
    // in one place so account management and remote-control eligibility use the same rule.
    bool IsComputerOperatingSystem(std::wstring_view version)
    {
        std::wstring normalized(version);
        for (auto& ch : normalized)
            if (ch >= L'A' && ch <= L'Z') ch += L'a' - L'A';
        return normalized.find(L"android") == std::wstring::npos &&
            normalized.find(L"ios") == std::wstring::npos && normalized.find(L"iphone") == std::wstring::npos &&
            normalized.find(L"ipad") == std::wstring::npos && normalized.find(L"harmonyos") == std::wstring::npos;
    }
}

export namespace Osmium::Core
{
    struct OsmiumErrorCode final
    {
        static constexpr int NetworkError = -1;
        static constexpr int InvalidResponse = -2;
        static constexpr int ParseError = -3;
        static constexpr int UpstreamError = -4;
        static constexpr int ClientCancelled = -5;
        static constexpr int Ok = 0;
        static constexpr int CaptchaRequired = 100;
        static constexpr int ChallengePending = 101;
        static constexpr int TwoFaRequired = 102;
        static constexpr int InvalidInput = 1001;
        static constexpr int UnsupportedMediaType = 1002;
        static constexpr int PayloadTooLarge = 1003;
        static constexpr int InvalidEmail = 1004;
        static constexpr int InvalidPassword = 1005;
        static constexpr int InvalidOtpFormat = 1006;
        static constexpr int InvalidUsername = 1007;
        static constexpr int InvalidAvatar = 1008;
        static constexpr int InvalidDeviceId = 1009;
        static constexpr int InvalidIdentifier = 1010;
        static constexpr int AccountDeleteNotConfirmed = 1011;
        static constexpr int InvalidEmailHeader = 1012;
        static constexpr int NotFound = 1013;
        static constexpr int OAuthProviderInvalid = 1014;
        static constexpr int PasswordMatchesAccount = 1015;
        static constexpr int Forbidden = 2001;
        static constexpr int InvalidCredentials = 2002;
        static constexpr int EmailAlreadyRegistered = 2003;
        static constexpr int AccountNotFound = 2004;
        static constexpr int AccountLocked = 2005;
        static constexpr int AccountAlreadyLocked = 2006;
        static constexpr int AccountNotLocked = 2007;
        static constexpr int EmailMismatch = 2008;
        static constexpr int DeviceLimitExceeded = 2009;
        static constexpr int AccountAuthRequired = 2010;
        static constexpr int BlacklistedByHost = 2011;
        static constexpr int AccountProfileIncomplete = 2012;
        static constexpr int AccountEmailRequired = 2013;
        static constexpr int PasswordAlreadySet = 2014;
        static constexpr int OAuthAlreadyBound = 2015;
        static constexpr int OAuthProviderAlreadyBound = 2016;
        static constexpr int TwoFaAlreadyEnabled = 2017;
        static constexpr int TwoFaNotEnabled = 2018;
        static constexpr int LoginKeyInvalid = 2019;
        static constexpr int RecoveryEmailNotSet = 2020;
        static constexpr int RecoveryEmailAlreadyUsed = 2021;
        static constexpr int RecoveryEmailSameAsPrimary = 2022;
        static constexpr int ChallengeExpired = 3001;
        static constexpr int ChallengeNotFound = 3002;
        static constexpr int CsrfInvalid = 3003;
        static constexpr int CaptchaFailed = 3004;
        static constexpr int CaptchaUpstreamError = 3005;
        static constexpr int TicketExpired = 3006;
        static constexpr int OtpExpired = 3007;
        static constexpr int OtpInvalid = 3008;
        static constexpr int OtpTooManyAttempts = 3009;
        static constexpr int OtpCooldown = 3010;
        static constexpr int QrExpired = 3011;
        static constexpr int QrNotFound = 3012;
        static constexpr int QrInvalidSignature = 3013;
        static constexpr int QrStateInvalid = 3014;
        static constexpr int QrConfirmCooldown = 3015;
        static constexpr int QrCancelled = 3016;
        static constexpr int OAuthExpired = 3017;
        static constexpr int OAuthFailed = 3018;
        static constexpr int TwoFaInvalid = 3019;
        static constexpr int TwoFaExpired = 3020;
        static constexpr int RecoverySessionExpired = 3021;
        static constexpr int EmailConfirmTooManyAttempts = 3022;
        static constexpr int RateLimited = 4001;
        static constexpr int UserDailyOpsExceeded = 4002;
        static constexpr int ConcurrentOperation = 4003;
        static constexpr int ServiceQuotaExceeded = 4004;
        static constexpr int ConnectCooldown = 4005;
        static constexpr int DeviceOffline = 4006;
        static constexpr int RemoteDisabled = 4007;
        static constexpr int SelfConnect = 4008;
        static constexpr int DuplicateSession = 4009;
        static constexpr int SignalingProtocolError = 4010;
        static constexpr int PowerDisabled = 4011;
        static constexpr int PowerUnsupported = 4012;
        static constexpr int PowerCooldown = 4013;
        static constexpr int UsernameChangeCooldown = 4014;
        static constexpr int AvatarChangeCooldown = 4015;
        static constexpr int EmailChangeCooldown = 4016;
        static constexpr int PasswordResetCooldown = 4017;
        static constexpr int QuickLaunchDisabled = 4018;
        static constexpr int QuickLaunchNotFound = 4019;
        static constexpr int QuickLaunchLimitExceeded = 4020;
        static constexpr int QuickLaunchUnsupported = 4021;
        static constexpr int LoginKeyLimitExceeded = 4022;
        static constexpr int VersionUnsupported = 4023;
        static constexpr int DeviceIdConflict = 4024;
        static constexpr int RecoveryEmailChangeCooldown = 4025;
        static constexpr int RegistrationDailyLimit = 4026;
        static constexpr int ReverseSession = 4028;
        static constexpr int InternalError = 5001;
        static constexpr int ServerMisconfigured = 5002;
        static constexpr int GeetestNotConfigured = 5003;
        static constexpr int SmtpNotConfigured = 5004;
        static constexpr int SmtpSendFailed = 5005;
        static constexpr int SmtpTimeout = 5006;
        static constexpr int OAuthNotConfigured = 5007;
    };

    struct AccountApiEnvelope
    {
        bool ok{};
        int code{OsmiumErrorCode::InvalidResponse};
        winrt::Windows::Data::Json::IJsonValue data{nullptr};
    };

    struct AccountApiResult
    {
        bool ok{};
        unsigned httpStatusCode{};
        std::optional<unsigned long long> retryAfterSeconds;
        int code{OsmiumErrorCode::InvalidResponse};
        winrt::Windows::Data::Json::IJsonValue data{nullptr};
        winrt::Windows::Data::Json::IJsonValue challenge{nullptr};
        winrt::Windows::Data::Json::IJsonValue twoFaChallenge{nullptr};
        std::wstring twoFaToken;
        bool RequiresCaptcha() const noexcept { return code == OsmiumErrorCode::CaptchaRequired && challenge != nullptr; }
        bool RequiresTwoFa() const noexcept { return code == OsmiumErrorCode::TwoFaRequired && twoFaChallenge != nullptr; }
        bool IsPending() const noexcept { return code == OsmiumErrorCode::ChallengePending; }
        bool IsAccountLocked() const noexcept { return httpStatusCode == 423 || code == OsmiumErrorCode::AccountLocked; }
    };

    struct AccountRegistrationConfig final { bool Enabled{}; bool VerifyEmail{true}; };
    struct AccountChallengeInfo final
    {
        std::wstring ChallengeId, ChallengeSecret, CaptchaUrl, PollUrl;
        int ExpiresIn{};
    };
    struct AccountLoginSessionData final
    {
        std::wstring UserId, Email, RecoveryEmail, Username, Stoken, Ltoken, AccountStatus;
        std::optional<std::wstring> AvatarData, LockedAt, DeviceId;
        bool HasRecoveryEmail{}, Locked{}, HasEmail{true}, HasPassword{true}, TwoFaEnabled{}, DeviceIdReassigned{};
        std::int64_t StokenExpiresIn{}, LtokenExpiresIn{};
    };
    struct AccountLtokenIssueData final
    {
        std::wstring UserId, Email, RecoveryEmail, Username, Ltoken, AccountStatus;
        std::optional<std::wstring> AvatarData, LockedAt, DeviceId;
        bool HasRecoveryEmail{}, Locked{}, HasEmail{true}, HasPassword{true}, TwoFaEnabled{};
        std::int64_t ExpiresIn{};
    };
    struct AccountStatusData final
    {
        std::wstring UserId, Email, RecoveryEmail, Username, AccountStatus;
        std::optional<std::wstring> AvatarData, LockedAt;
        bool HasRecoveryEmail{}, Locked{}, HasEmail{true}, HasPassword{true}, TwoFaEnabled{};
        int DeviceCount{}, MaxDevices{};
    };
    struct AccountProfileUpdateData final { std::wstring Username; std::optional<std::wstring> AvatarData; };
    struct AccountEmailUpdateData final { std::wstring Email; bool HasEmail{}, HasPassword{}; };
    struct AccountPasswordSetData final { bool HasEmail{}, HasPassword{}, ProfileComplete{}; };
    struct AccountOtpSentData final { int ExpiresIn{}; };

    struct AccountDeviceDto final
    {
        std::wstring DeviceId, DeviceName, OsVersion{L"Windows"}, LastIp;
        std::optional<std::wstring> RawDeviceName, CustomName, ActiveSessionId, ControllerUserId,
            ControllerUserName, ControllerDeviceId, ControllerDeviceName, HostDisplayName;
        bool IsOnline{}, AllowRemote{}, AllowRemotePower{}, AllowQuickLaunch{}, WolReady{}, IsBeingControlled{}, SupportsRemoteUpdate{};
        std::vector<std::wstring> WolMacs, WolBroadcasts;
        std::int64_t SessionStartedAt{}, LastActiveAt{};

        bool IsComputerDevice() const { return IsComputerOperatingSystem(OsVersion); }
    };
    struct AccountDevicesListData final { std::vector<AccountDeviceDto> Devices; int MaxDevices{}; std::optional<int> NextOffset; std::optional<int> TotalDevices; };
    struct AccountDevicePowerResultData final
    {
        std::wstring Action, TargetDeviceId;
        bool Delivered{}, AlreadyOnline{}, TargetOnline{};
        int DelaySeconds{}, RelayedCount{}, SameSubnetRelayedCount{};
        std::vector<std::wstring> WolMacs, WolBroadcasts;
    };
    struct AccountLoginHistoryRecordDto final
    {
        std::wstring Id, DeviceId, DeviceName, OsVersion, Ip, EventType, CreatedAt;
    };
    struct AccountLoginHistoryData final
    {
        std::vector<AccountLoginHistoryRecordDto> Records;
        std::optional<std::wstring> NextCursor;
    };
    struct AccountRemoteHistoryRecordDto final
    {
        std::wstring Id, SessionId, Role, LocalDeviceId, LocalDeviceName, PeerDeviceId, PeerDeviceName, PeerUserName, StartedAt;
        std::optional<std::wstring> EndedAt;
        bool SameAccount{}, ViewOnly{}, InProgress{};
        std::int64_t DurationSec{};
    };
    struct AccountRemoteHistoryData final
    {
        std::vector<AccountRemoteHistoryRecordDto> Records;
        std::optional<std::wstring> NextCursor;
    };
    struct AccountBlacklistItemDto final { std::wstring BlockedUserId, BlockedUsername, CreatedAt; };
    struct AccountBlacklistData final { std::vector<AccountBlacklistItemDto> Items; };
    struct AccountPersistedSession final
    {
        std::wstring UserId, Email, RecoveryEmail, Username, Stoken;
        std::optional<std::wstring> AvatarData;
        std::optional<bool> HasRecoveryEmail, HasEmail, HasPassword, TwoFaEnabled;
        std::int64_t StokenExpiresAtUnix{};
    };
    struct QrLoginCreateData final
    {
        std::wstring QrId, PollSecret, QrUrl, PollUrl;
        int ExpiresIn{}, PollIntervalMs{};
        std::int64_t ExpiresAt{};
    };
    struct QrLoginStatusData final
    {
        std::wstring QrId, State;
        std::optional<std::wstring> Channel, Username, AvatarData;
        int ExpiresIn{};
        std::optional<AccountLoginSessionData> Session;
    };
    struct OAuthProvidersData final
    {
        bool Google{}, Qq{}, Wechat{};
        std::vector<std::wstring> Providers;
    };
    struct OAuthStartData final
    {
        std::wstring Provider, State, PollSecret, AuthorizeUrl, PollUrl;
        int ExpiresIn{}, PollIntervalMs{};
    };
    struct OAuthStatusData final
    {
        std::wstring State, Intent;
        std::optional<std::wstring> Provider, TwoFaToken;
        bool Bound{};
        int ExpiresIn{};
        std::optional<AccountLoginSessionData> Session;
    };
    struct OAuthBindingsData final { OAuthProvidersData Available, Bound; };
    struct QuickLaunchAppDto final
    {
        std::wstring Id, DeviceId, DeviceName, Name, ExePath, CreatedAt;
        std::optional<std::wstring> IconData;
        bool DeviceCached{}, DeviceOnline{}, AllowRemote{}, AllowQuickLaunch{};
    };
    struct QuickLaunchAppsListData final { std::vector<QuickLaunchAppDto> Apps; int MaxApps{}; };
    struct QuickLaunchAddResultData final { std::optional<QuickLaunchAppDto> App; };
    struct QuickLaunchBrowseEntry final { std::wstring Name, Path; };
    struct QuickLaunchBrowseResult final
    {
        std::wstring RequestId, HostDeviceId, Reason, CurrentPath, ParentPath;
        bool Ok{};
        int Code{OsmiumErrorCode::InternalError};
        std::vector<QuickLaunchBrowseEntry> Directories, Executables;
    };
    struct QuickLaunchValidateResult final
    {
        std::wstring RequestId, HostDeviceId, Reason, DirectoryPath, ResolvedExePath, SuggestedName;
        std::optional<std::wstring> IconData;
        bool Ok{}, NeedsExeSelection{};
        int Code{OsmiumErrorCode::InternalError};
        std::vector<QuickLaunchBrowseEntry> Candidates;
    };
    struct QuickLaunchStartResponse final
    {
        std::wstring RequestId, HostDeviceId, Status, Reason;
        bool Ok{};
        int Code{OsmiumErrorCode::InternalError};
        std::uint32_t ProcessId{};
    };
    struct TwoFaRequiredData final { std::wstring TwoFaToken; int ExpiresIn{}; };
    struct TwoFaSetupStartData final { std::wstring SetupToken, Secret, OtpAuthUri; int ExpiresIn{}; };
    struct TwoFaToggleResultData final { bool TwoFaEnabled{}; };
    struct LoginKeyItemDto final
    {
        std::wstring Id, Name, KeyPrefix;
        std::int64_t CreatedAt{}, LastUsedAt{};
    };
    struct LoginKeysListData final { std::vector<LoginKeyItemDto> Keys; int MaxKeys{}; };
    struct LoginKeyCreateData final
    {
        std::wstring Id, Name, KeyPrefix, LoginKey;
        std::int64_t CreatedAt{};
    };
    struct RecoveryChannelDto final { std::wstring Channel, Masked; };
    struct RecoveryLookupData final
    {
        std::wstring RecoveryToken;
        int ExpiresIn{};
        std::vector<RecoveryChannelDto> Channels;
    };
    struct AccountRecoveryEmailUpdateData final { std::wstring RecoveryEmail; bool HasRecoveryEmail{}; };

    struct CloudTouchLayout final
    {
        std::wstring Id, Name;
        winrt::Windows::Data::Json::IJsonValue Buttons{nullptr};
        bool BuiltIn{};
    };

    struct CloudTouchLayouts final
    {
        std::int64_t Revision{};
        std::vector<CloudTouchLayout> Presets;
        std::optional<std::wstring> Next;
    };

    struct SharedTouchLayout final
    {
        std::wstring Id, Name;
        std::optional<std::wstring> Game, Description;
        int Uses{}, Shares{};
        std::optional<CloudTouchLayout> Layout;
    };

    struct TouchLayoutGame final
    {
        std::wstring Id, Name;
    };

    template<typename T>
    struct TouchLayoutFeed final
    {
        std::vector<T> Items;
        std::optional<std::wstring> Next;
    };

    struct AccountDevice
    {
        std::wstring deviceId;
        std::wstring deviceName;
        std::wstring osVersion;
        std::wstring lastIp;
        bool online{};
        bool allowRemote{};
        bool allowRemotePower{};
        std::vector<std::wstring> wolMacs;
        std::vector<std::wstring> wolBroadcasts;
        std::wstring rawDeviceName;
        std::wstring customName;
        std::wstring activeSessionId;
        std::wstring controllerUserId;
        std::wstring controllerUserName;
        std::wstring controllerDeviceId;
        std::wstring controllerDeviceName;
        std::wstring hostDisplayName;
        bool allowQuickLaunch{};
        bool supportsRemoteUpdate{};
        bool wolReady{};
        bool isBeingControlled{};
        std::int64_t sessionStartedAt{};
        std::int64_t lastActiveAt{};

        bool IsComputerDevice() const
        {
            return IsComputerOperatingSystem(osVersion);
        }

        bool SupportsRemoteHost() const
        {
            auto os = osVersion;
            for (auto& ch : os)
                if (ch >= L'A' && ch <= L'Z') ch += L'a' - L'A';
            return IsComputerDevice() && os.find(L"web") == std::wstring::npos;
        }
    };

    struct RemotePowerResult
    {
        bool ok{};
        int errorCode{};
        std::wstring action;
        bool alreadyOnline{};
        int delaySeconds{};
        int relayedCount{};
        int sameSubnetRelayedCount{};
        int localPacketsSent{};
    };

    std::optional<std::wstring> FlexibleTimestampString(std::wstring_view jsonValue);
    AccountApiResult ParseAccountResponse(unsigned statusCode, std::wstring_view jsonBody,
        std::optional<unsigned long long> retryAfterSeconds = std::nullopt);
}
