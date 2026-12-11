module;

#include <windows.h>
#include <shellapi.h>

#undef GetObject

module Osmium.Core.AccountService;
import std;
import winrt.Windows.Data.Json;
import Osmium.Core.LocalizationService;
import Osmium.Core.AccountHttpClient;
import Osmium.Core.AccountModels;
import Osmium.Core.SettingsService;
import Osmium.Core.DeviceIdentity;
import Osmium.Core.AppVersionInfo;
import Osmium.Core.WakeOnLan;
import Osmium.AppRuntime;
import Osmium.Core.DpapiStorage;
import Osmium.Core.ServiceAutoStart;

namespace Osmium::Core
{
    namespace
    {
        constexpr char SessionEntropy[] = "Osmium.Account.Session.v1";
        constexpr char ServiceSessionEntropy[] = "Osmium.Account.ServiceSession.v1";

        std::wstring ReadString(winrt::Windows::Data::Json::JsonObject const& object, wchar_t const* name)
        {
            if (!object.HasKey(name)) return {};
            const auto value = object.GetNamedValue(name);
            return value.ValueType() == winrt::Windows::Data::Json::JsonValueType::String
                ? std::wstring(value.GetString()) : std::wstring{};
        }

        bool ReadBool(winrt::Windows::Data::Json::JsonObject const& object, wchar_t const* name)
        {
            if (!object.HasKey(name)) return false;
            const auto value = object.GetNamedValue(name);
            return value.ValueType() == winrt::Windows::Data::Json::JsonValueType::Boolean && value.GetBoolean();
        }

        std::vector<std::wstring> ReadStringArray(winrt::Windows::Data::Json::JsonObject const& object,
            wchar_t const* name)
        {
            std::vector<std::wstring> values;
            if (!object.HasKey(name)) return values;
            const auto arrayValue = object.GetNamedValue(name);
            if (arrayValue.ValueType() != winrt::Windows::Data::Json::JsonValueType::Array) return values;
            for (auto const& item : arrayValue.GetArray())
                if (item.ValueType() == winrt::Windows::Data::Json::JsonValueType::String)
                    values.emplace_back(item.GetString());
            return values;
        }

        long long ReadInteger(winrt::Windows::Data::Json::JsonObject const& object, wchar_t const* name)
        {
            if (!object.HasKey(name)) return 0;
            const auto value = object.GetNamedValue(name);
            if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Number) return 0;
            const double number = value.GetNumber();
            if (!std::isfinite(number) || number < 0 || number > 9007199254740991.0) return 0;
            return static_cast<long long>(number);
        }

        std::optional<int> ReadOptionalInt(winrt::Windows::Data::Json::JsonObject const& object, wchar_t const* name)
        {
            if (!object.HasKey(name)) return std::nullopt;
            const auto value = object.GetNamedValue(name);
            if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Number) return std::nullopt;
            const double number = value.GetNumber();
            if (!std::isfinite(number) || number < 0 || number > std::numeric_limits<int>::max() || std::floor(number) != number)
                return std::nullopt;
            return static_cast<int>(number);
        }

        std::optional<std::wstring> ReadOptionalString(
            winrt::Windows::Data::Json::JsonObject const& object, wchar_t const* name)
        {
            if (!object.HasKey(name)) return std::nullopt;
            const auto value = object.GetNamedValue(name);
            if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::String) return std::nullopt;
            return std::wstring(value.GetString());
        }

        void AppendAccountDevices(winrt::Windows::Data::Json::JsonArray const& array, std::vector<AccountDevice>& devices)
        {
            for (auto const& item : array)
            {
                if (item.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) continue;
                const auto device = item.GetObject();
                AccountDevice entry;
                entry.deviceId = ReadString(device, L"device_id");
                entry.deviceName = ReadString(device, L"custom_name");
                if (entry.deviceName.empty()) entry.deviceName = ReadString(device, L"device_name");
                entry.osVersion = ReadString(device, L"os_version");
                entry.lastIp = ReadString(device, L"last_ip");
                entry.online = ReadBool(device, L"is_online");
                entry.allowRemote = ReadBool(device, L"allow_remote");
                entry.allowRemotePower = ReadBool(device, L"allow_remote_power");
                entry.wolMacs = ReadStringArray(device, L"wol_macs");
                entry.wolBroadcasts = ReadStringArray(device, L"wol_broadcasts");
                entry.rawDeviceName = ReadString(device, L"raw_device_name");
                entry.customName = ReadString(device, L"custom_name");
                entry.activeSessionId = ReadString(device, L"active_session_id");
                entry.controllerUserId = ReadString(device, L"controller_user_id");
                entry.controllerUserName = ReadString(device, L"controller_user_name");
                entry.controllerDeviceId = ReadString(device, L"controller_device_id");
                entry.controllerDeviceName = ReadString(device, L"controller_device_name");
                entry.hostDisplayName = ReadString(device, L"host_display_name");
                entry.allowQuickLaunch = ReadBool(device, L"allow_quick_launch");
                entry.supportsRemoteUpdate = ReadBool(device, L"supports_remote_update");
                entry.wolReady = ReadBool(device, L"wol_ready");
                entry.isBeingControlled = ReadBool(device, L"is_being_controlled");
                entry.sessionStartedAt = ReadInteger(device, L"session_started_at");
                entry.lastActiveAt = ReadInteger(device, L"last_active_at");
                devices.emplace_back(std::move(entry));
            }
        }

        void AppendAccountDeviceDtos(
            winrt::Windows::Data::Json::JsonArray const& array, std::vector<AccountDeviceDto>& devices)
        {
            for (auto const& item : array)
            {
                if (item.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) continue;
                const auto source = item.GetObject();
                AccountDeviceDto device;
                device.DeviceId = ReadString(source, L"device_id");
                device.RawDeviceName = ReadOptionalString(source, L"raw_device_name");
                device.CustomName = ReadOptionalString(source, L"custom_name");
                device.DeviceName = device.CustomName && !device.CustomName->empty()
                    ? *device.CustomName : ReadString(source, L"device_name");
                if (const auto osVersion = ReadOptionalString(source, L"os_version")) device.OsVersion = *osVersion;
                device.LastIp = ReadString(source, L"last_ip");
                device.ActiveSessionId = ReadOptionalString(source, L"active_session_id");
                device.ControllerUserId = ReadOptionalString(source, L"controller_user_id");
                device.ControllerUserName = ReadOptionalString(source, L"controller_user_name");
                device.ControllerDeviceId = ReadOptionalString(source, L"controller_device_id");
                device.ControllerDeviceName = ReadOptionalString(source, L"controller_device_name");
                device.HostDisplayName = ReadOptionalString(source, L"host_display_name");
                device.IsOnline = ReadBool(source, L"is_online");
                device.AllowRemote = ReadBool(source, L"allow_remote");
                device.AllowRemotePower = ReadBool(source, L"allow_remote_power");
                device.AllowQuickLaunch = ReadBool(source, L"allow_quick_launch");
                device.WolReady = ReadBool(source, L"wol_ready");
                device.IsBeingControlled = ReadBool(source, L"is_being_controlled");
                device.SupportsRemoteUpdate = ReadBool(source, L"supports_remote_update");
                device.WolMacs = ReadStringArray(source, L"wol_macs");
                device.WolBroadcasts = ReadStringArray(source, L"wol_broadcasts");
                device.SessionStartedAt = ReadInteger(source, L"session_started_at");
                device.LastActiveAt = ReadInteger(source, L"last_active_at");
                devices.emplace_back(std::move(device));
            }
        }

        std::string ToUtf8(std::wstring_view value)
        {
            if (value.empty()) return {};
            const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
            if (!size) winrt::throw_last_error();
            std::string result(static_cast<std::size_t>(size), '\0');
            if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                result.data(), size, nullptr, nullptr)) winrt::throw_last_error();
            return result;
        }

        std::wstring EscapeQueryComponent(std::wstring_view value)
        {
            const auto utf8 = ToUtf8(value);
            constexpr wchar_t Hex[] = L"0123456789ABCDEF";
            std::wstring escaped;
            for (unsigned char byte : utf8)
            {
                if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
                    (byte >= '0' && byte <= '9') || byte == '-' || byte == '_' || byte == '.' || byte == '~')
                    escaped.push_back(static_cast<wchar_t>(byte));
                else
                {
                    escaped.push_back(L'%');
                    escaped.push_back(Hex[byte >> 4]);
                    escaped.push_back(Hex[byte & 0x0f]);
                }
            }
            return escaped;
        }

        std::wstring LayoutQuery(std::wstring_view path,
            std::initializer_list<std::pair<std::wstring_view, std::optional<std::wstring_view>>> values)
        {
            std::wstring result(path);
            bool first = true;
            for (auto const& [key, value] : values)
            {
                if (!value || value->empty()) continue;
                result.push_back(first ? L'?' : L'&');
                first = false;
                result.append(key);
                result.push_back(L'=');
                result.append(EscapeQueryComponent(*value));
            }
            return result;
        }

        std::wstring FromUtf8(std::string_view value)
        {
            if (value.empty()) return {};
            const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                static_cast<int>(value.size()), nullptr, 0);
            if (!size) winrt::throw_last_error();
            std::wstring result(static_cast<std::size_t>(size), L'\0');
            if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                result.data(), size)) winrt::throw_last_error();
            return result;
        }

        std::vector<std::uint8_t> Protect(std::string_view plain, bool serviceHostMode)
        {
            const std::string_view entropy = serviceHostMode ? ServiceSessionEntropy : SessionEntropy;
            auto protectedBytes = DpapiStorage::Protect(std::as_bytes(std::span(plain.data(), plain.size())),
                std::as_bytes(std::span(entropy.data(), entropy.size())), L"Osmium account session", serviceHostMode);
            if (!protectedBytes) winrt::throw_last_error();
            std::vector<std::uint8_t> result(protectedBytes->size());
            std::transform(protectedBytes->begin(), protectedBytes->end(), result.begin(),
                [](std::byte value) { return std::to_integer<std::uint8_t>(value); });
            return result;
        }

        std::string Unprotect(std::vector<std::uint8_t> const& cipher, bool serviceHostMode)
        {
            const std::string_view entropy = serviceHostMode ? ServiceSessionEntropy : SessionEntropy;
            std::vector<std::byte> cipherBytes(cipher.size());
            std::transform(cipher.begin(), cipher.end(), cipherBytes.begin(),
                [](std::uint8_t value) { return static_cast<std::byte>(value); });
            auto decrypted = DpapiStorage::Unprotect(cipherBytes, std::as_bytes(std::span(entropy.data(), entropy.size())));
            if (!decrypted) winrt::throw_last_error();
            std::string result(reinterpret_cast<char const*>(decrypted->data()), decrypted->size());
            if (!decrypted->empty()) SecureZeroMemory(decrypted->data(), decrypted->size());
            return result;
        }
    }

    AccountService::AccountService(SettingsService const& settings)
        : dataDirectory_(settings.DataDirectory()), serviceHostMode_(settings.IsServiceHostMode()),
          profile_(settings.ReadLocalProfile()),
          http_(profile_.signalingServerOverride.empty() ? Osmium::AppRuntime::DefaultSignalingServer :
              std::wstring_view(profile_.signalingServerOverride), AppVersionInfo::Current(), profile_.bypassLocalProxy)
    {
        LoadPersistedSession();
    }

    LocalProfile AccountService::ProfileSnapshot() const
    {
        std::lock_guard lock(tokenMutex_);
        return profile_;
    }

    AccountApiResult AccountService::Login(std::wstring_view email, std::wstring_view password)
    {
        while (!email.empty() && iswspace(email.front())) email.remove_prefix(1);
        while (!email.empty() && iswspace(email.back())) email.remove_suffix(1);
        const auto profile = ProfileSnapshot();
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(email));
        request.Insert(L"password", winrt::Windows::Data::Json::JsonValue::CreateStringValue(password));
        request.Insert(L"device_id", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceId));
        request.Insert(L"device_name", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceName));
        request.Insert(L"os_version", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"Windows"));
        request.Insert(L"device_secret", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceSecret));
        const auto response = http_.SendAnonymous(L"POST", L"/api/auth/login", request.Stringify().c_str(), true);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok && (!result.data || result.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object))
        {
            result.ok = false;
            result.code = OsmiumErrorCode::InvalidResponse;
        }
        if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
        {
            try
            {
                if (!ApplyLoginSession(result.data.GetObject()))
                {
                    result.ok = false;
                    result.code = OsmiumErrorCode::InvalidResponse;
                    Logout();
                    return result;
                }
            }
            catch (winrt::hresult_error const&)
            {
                result.ok = false;
                result.code = OsmiumErrorCode::InvalidResponse;
            }
        }
        return result;
    }

    AccountApiResult AccountService::SendRegistrationCode(std::wstring_view email)
    {
        while (!email.empty() && iswspace(email.front())) email.remove_prefix(1);
        while (!email.empty() && iswspace(email.back())) email.remove_suffix(1);
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(email));
        const auto response = http_.SendAnonymous(L"POST", L"/api/auth/register/send-code",
            request.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::ConfirmRegistration(std::wstring_view email, std::wstring_view username,
        std::wstring_view password, std::wstring_view code)
    {
        while (!email.empty() && iswspace(email.front())) email.remove_prefix(1);
        while (!email.empty() && iswspace(email.back())) email.remove_suffix(1);
        while (!username.empty() && iswspace(username.front())) username.remove_prefix(1);
        while (!username.empty() && iswspace(username.back())) username.remove_suffix(1);
        while (!code.empty() && iswspace(code.front())) code.remove_prefix(1);
        while (!code.empty() && iswspace(code.back())) code.remove_suffix(1);
        auto lower = [](std::wstring_view value)
        {
            std::wstring result(value);
            std::transform(result.begin(), result.end(), result.begin(), [](wchar_t value)
                { return static_cast<wchar_t>(std::towlower(value)); });
            return result;
        };
        if (!password.empty() && (lower(password) == lower(email) || lower(password) == lower(username)))
            return {false, 400, std::nullopt, OsmiumErrorCode::PasswordMatchesAccount, nullptr};

        const auto profile = ProfileSnapshot();
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(email));
        request.Insert(L"username", winrt::Windows::Data::Json::JsonValue::CreateStringValue(username));
        request.Insert(L"password", winrt::Windows::Data::Json::JsonValue::CreateStringValue(password));
        request.Insert(L"code", winrt::Windows::Data::Json::JsonValue::CreateStringValue(code));
        request.Insert(L"device_id", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceId));
        request.Insert(L"device_name", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceName));
        request.Insert(L"os_version", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"Windows"));
        request.Insert(L"device_secret", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceSecret));
        const auto response = http_.SendAnonymous(L"POST", L"/api/auth/register/confirm",
            request.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok && (!result.data || result.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object))
        {
            result.ok = false;
            result.code = OsmiumErrorCode::InvalidResponse;
        }
        if (result.ok && !ApplyLoginSession(result.data.GetObject()))
        {
            result.ok = false;
            result.code = OsmiumErrorCode::InvalidResponse;
        }
        return result;
    }

    AccountApiResult AccountService::LookupAccountRecovery(std::wstring_view email)
    {
        while (!email.empty() && iswspace(email.front())) email.remove_prefix(1);
        while (!email.empty() && iswspace(email.back())) email.remove_suffix(1);
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(email));
        const auto response = http_.SendAnonymous(L"POST", L"/api/auth/recovery/lookup", body.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::SendPasswordResetCode(std::wstring_view recoveryToken,
        std::wstring_view channel, std::wstring_view confirmEmail)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"recovery_token", winrt::Windows::Data::Json::JsonValue::CreateStringValue(recoveryToken));
        body.Insert(L"channel", winrt::Windows::Data::Json::JsonValue::CreateStringValue(channel));
        body.Insert(L"confirm_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(confirmEmail));
        const auto response = http_.SendAnonymous(L"POST", L"/api/auth/reset-password/send-code", body.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::ConfirmPasswordReset(std::wstring_view recoveryToken,
        std::wstring_view channel, std::wstring_view confirmEmail, std::wstring_view code,
        std::wstring_view newPassword)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"recovery_token", winrt::Windows::Data::Json::JsonValue::CreateStringValue(recoveryToken));
        body.Insert(L"channel", winrt::Windows::Data::Json::JsonValue::CreateStringValue(channel));
        body.Insert(L"confirm_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(confirmEmail));
        body.Insert(L"code", winrt::Windows::Data::Json::JsonValue::CreateStringValue(code));
        body.Insert(L"new_password", winrt::Windows::Data::Json::JsonValue::CreateStringValue(newPassword));
        const auto response = http_.SendAnonymous(L"POST", L"/api/auth/reset-password/confirm", body.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::SendRecoveryLoginCode(std::wstring_view recoveryToken,
        std::wstring_view confirmEmail)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"recovery_token", winrt::Windows::Data::Json::JsonValue::CreateStringValue(recoveryToken));
        body.Insert(L"confirm_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(confirmEmail));
        const auto response = http_.SendAnonymous(L"POST", L"/api/auth/recovery-login/send-code", body.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::ConfirmRecoveryLogin(std::wstring_view recoveryToken,
        std::wstring_view confirmEmail, std::wstring_view code)
    {
        const auto profile = ProfileSnapshot();
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"recovery_token", winrt::Windows::Data::Json::JsonValue::CreateStringValue(recoveryToken));
        body.Insert(L"confirm_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(confirmEmail));
        body.Insert(L"code", winrt::Windows::Data::Json::JsonValue::CreateStringValue(code));
        body.Insert(L"device_id", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceId));
        body.Insert(L"device_name", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceName));
        body.Insert(L"os_version", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"Windows"));
        body.Insert(L"device_secret", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceSecret));
        const auto response = http_.SendAnonymous(L"POST", L"/api/auth/recovery-login/confirm", body.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object &&
            !ApplyLoginSession(result.data.GetObject()))
        {
            result.ok = false;
            result.code = OsmiumErrorCode::InvalidResponse;
        }
        return result;
    }

    std::wstring AccountService::ResolveServiceUrl(std::wstring_view url) const
    {
        return http_.ResolveUrl(url);
    }

    AccountApiResult AccountService::PollChallenge(std::wstring_view pollUrl, std::wstring_view challengeSecret)
    {
        auto path = http_.ResolvePath(pollUrl);
        path += path.find(L'?') == std::wstring::npos ? L"?wait=1" : L"&wait=1";
        const auto response = http_.SendWithHeader(L"GET", path, L"X-Challenge-Secret", challengeSecret, {}, false, 20000);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    bool AccountService::ApplyChallengeLoginSession(AccountApiResult const& result)
    {
        if (!result.ok || !result.data || result.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) return false;
        const auto data = result.data.GetObject();
        if (ReadString(data, L"stoken").empty()) return false;
        return ApplyLoginSession(data);
    }

    AccountApiResult AccountService::CreateQrLogin()
    {
        const auto profile = ProfileSnapshot();
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"device_id", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceId));
        request.Insert(L"device_name", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceName));
        request.Insert(L"os_version", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"Windows"));
        request.Insert(L"device_secret", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceSecret));
        const auto response = http_.SendAnonymous(L"POST", L"/api/auth/qr/create", request.Stringify().c_str(), true);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::PollQrLoginStatus(std::wstring_view pollPath, std::wstring_view pollSecret)
    {
        const auto path = http_.ResolvePath(pollPath);
        const auto response = http_.SendWithHeader(L"GET", path, L"X-QR-Poll-Secret", pollSecret, {}, false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::CancelQrLogin(std::wstring_view qrId, std::wstring_view pollSecret)
    {
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"qid", winrt::Windows::Data::Json::JsonValue::CreateStringValue(qrId));
        const auto response = http_.SendWithHeader(L"POST", L"/api/auth/qr/cancel", L"X-QR-Poll-Secret",
            pollSecret, request.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    bool AccountService::ApplyQrLoginSession(winrt::Windows::Data::Json::JsonObject const& statusData)
    {
        if (!statusData || !statusData.HasKey(L"session")) return false;
        const auto value = statusData.GetNamedValue(L"session");
        return value.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object && ApplyLoginSession(value.GetObject());
    }

    AccountApiResult AccountService::GetOAuthProviders()
    {
        const auto response = http_.SendAnonymous(L"GET", L"/api/auth/oauth/providers?platform=windows", {}, true);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::GetOAuthBindings()
    {
        if (!EnsureLtoken().ok)
            return {false, 403, std::nullopt, OsmiumErrorCode::AccountAuthRequired, nullptr};
        const auto response = http_.SendAuthenticated(L"GET", L"/api/account/oauth/bindings?platform=windows",
            CurrentLtoken(), {}, true);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::StartOAuthLogin(std::wstring_view provider)
    {
        const auto profile = ProfileSnapshot();
        std::wstring normalized(provider);
        std::transform(normalized.begin(), normalized.end(), normalized.begin(),
            [](wchar_t value) { return static_cast<wchar_t>(std::towlower(value)); });
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"provider", winrt::Windows::Data::Json::JsonValue::CreateStringValue(normalized));
        request.Insert(L"platform", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"windows"));
        request.Insert(L"device_id", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceId));
        request.Insert(L"device_name", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceName));
        request.Insert(L"os_version", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"Windows"));
        request.Insert(L"device_secret", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceSecret));
        const auto response = http_.SendAnonymous(L"POST", L"/api/auth/oauth/start", request.Stringify().c_str(), true);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::CompleteOAuthLogin(std::wstring_view provider)
    {
        auto started = StartOAuthLogin(provider);
        if (!started.ok || !started.data || started.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
            return started;
        const auto data = started.data.GetObject();
        const auto authorizeUrl = ReadString(data, L"authorize_url");
        const auto pollUrl = ReadString(data, L"poll_url");
        const auto secret = ReadString(data, L"poll_secret");
        const int interval = static_cast<int>(std::clamp<long long>(ReadInteger(data, L"poll_interval_ms"), 1000, 3000));
        const int expires = static_cast<int>(std::clamp<long long>(ReadInteger(data, L"expires_in"), 10, 600));
        if (authorizeUrl.empty() || pollUrl.empty() || secret.empty())
        {
            started.ok = false;
            started.code = OsmiumErrorCode::InvalidResponse;
            return started;
        }
        const auto opened = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", authorizeUrl.c_str(),
            nullptr, nullptr, SW_SHOWNORMAL));
        if (opened <= 32)
        {
            started.ok = false;
            started.code = OsmiumErrorCode::NetworkError;
            return started;
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(expires);
        int networkErrors = 0;
        while (std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(interval));
            auto poll = PollOAuthStatus(pollUrl, secret);
            if (poll.code == OsmiumErrorCode::NetworkError)
            {
                if (++networkErrors >= 10) return poll;
                continue;
            }
            networkErrors = 0;
            if (!poll.ok || !poll.data || poll.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
                return poll;
            const auto status = poll.data.GetObject();
            const auto state = ReadString(status, L"state");
            if (state == L"pending") continue;
            if (state == L"two_fa_required")
            {
                started.twoFaToken = ReadString(status, L"two_fa_token");
                started.code = OsmiumErrorCode::TwoFaRequired;
                started.ok = false;
                return started;
            }
            if (state == L"completed" && status.HasKey(L"session") &&
                status.GetNamedValue(L"session").ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
            {
                const auto session = status.GetNamedValue(L"session").GetObject();
                if (!ApplyLoginSession(session))
                {
                    poll.ok = false;
                    poll.code = OsmiumErrorCode::InvalidResponse;
                    return poll;
                }
                started.data = status.GetNamedValue(L"session");
                return started;
            }
            if (state == L"cancelled")
            {
                started.ok = false;
                started.code = OsmiumErrorCode::QrCancelled;
                return started;
            }
            return poll;
        }
        started.ok = false;
        started.code = OsmiumErrorCode::OAuthExpired;
        return started;
    }

    AccountApiResult AccountService::CompleteOAuthBinding(std::wstring_view provider)
    {
        if (!EnsureLtoken().ok)
            return {false, 403, std::nullopt, OsmiumErrorCode::AccountAuthRequired, nullptr};
        std::wstring normalized(provider);
        std::transform(normalized.begin(), normalized.end(), normalized.begin(),
            [](wchar_t value) { return static_cast<wchar_t>(std::towlower(value)); });
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"provider", winrt::Windows::Data::Json::JsonValue::CreateStringValue(normalized));
        request.Insert(L"platform", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"windows"));
        const auto start = http_.SendAuthenticated(L"POST", L"/api/account/oauth/bind/start", CurrentLtoken(),
            request.Stringify().c_str(), true);
        auto result = ParseAccountResponse(start.statusCode, start.body, start.retryAfterSeconds);
        if (!result.ok || !result.data || result.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
            return result;
        const auto startData = result.data.GetObject();
        const auto url = ReadString(startData, L"authorize_url");
        const auto pollUrl = ReadString(startData, L"poll_url");
        const auto secret = ReadString(startData, L"poll_secret");
        if (url.empty() || pollUrl.empty() || secret.empty())
        {
            result.ok = false;
            result.code = OsmiumErrorCode::InvalidResponse;
            return result;
        }
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
        {
            result.ok = false;
            result.code = OsmiumErrorCode::NetworkError;
            return result;
        }
        const int interval = static_cast<int>(std::clamp<long long>(ReadInteger(startData, L"poll_interval_ms"), 1000, 3000));
        const int lifetime = static_cast<int>(std::clamp<long long>(ReadInteger(startData, L"expires_in"), 10, 600));
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(lifetime);
        int networkErrors = 0;
        while (std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(interval));
            auto poll = PollOAuthStatus(pollUrl, secret);
            if (poll.code == OsmiumErrorCode::NetworkError)
            {
                if (++networkErrors >= 10) return poll;
                continue;
            }
            networkErrors = 0;
            if (!poll.ok || !poll.data || poll.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
                return poll;
            const auto status = poll.data.GetObject();
            if (ReadString(status, L"state") == L"completed" && ReadBool(status, L"bound")) return poll;
            if (ReadString(status, L"state") != L"pending") return poll;
        }
        result.ok = false;
        result.code = OsmiumErrorCode::OAuthExpired;
        return result;
    }

    AccountApiResult AccountService::UnbindOAuthProvider(std::wstring_view provider)
    {
        std::wstring normalized(provider);
        std::transform(normalized.begin(), normalized.end(), normalized.begin(),
            [](wchar_t value) { return static_cast<wchar_t>(std::towlower(value)); });
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"provider", winrt::Windows::Data::Json::JsonValue::CreateStringValue(normalized));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/oauth/unbind", CurrentLtoken(),
            request.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::PollOAuthStatus(std::wstring_view pollPath, std::wstring_view pollSecret)
    {
        std::wstring path;
        try { path = http_.ResolvePath(pollPath); }
        catch (...) { return {false, 400, std::nullopt, OsmiumErrorCode::InvalidInput, nullptr}; }
        const auto response = http_.SendWithHeader(L"GET", path, L"X-OAuth-Secret", pollSecret, {}, false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::LoginWithKey(std::wstring_view loginKey)
    {
        while (!loginKey.empty() && iswspace(loginKey.front())) loginKey.remove_prefix(1);
        while (!loginKey.empty() && iswspace(loginKey.back())) loginKey.remove_suffix(1);
        const auto profile = ProfileSnapshot();
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"login_key", winrt::Windows::Data::Json::JsonValue::CreateStringValue(loginKey));
        request.Insert(L"device_id", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceId));
        request.Insert(L"device_name", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceName));
        request.Insert(L"os_version", winrt::Windows::Data::Json::JsonValue::CreateStringValue(L"Windows"));
        request.Insert(L"device_secret", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceSecret));
        const auto response = http_.SendAnonymous(L"POST", L"/api/auth/login/key", request.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok && (!result.data || result.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object))
        {
            result.ok = false;
            result.code = OsmiumErrorCode::InvalidResponse;
        }
        if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object &&
            !ApplyLoginSession(result.data.GetObject()))
        {
            result.ok = false;
            result.code = OsmiumErrorCode::InvalidResponse;
            Logout();
        }
        return result;
    }

    bool AccountService::ApplyLoginSession(winrt::Windows::Data::Json::JsonObject const& loginData)
    {
        const auto nextUser = ReadString(loginData, L"user_id");
        auto nextStoken = ReadString(loginData, L"stoken");
        auto nextLtoken = ReadString(loginData, L"ltoken");
        if (nextStoken.empty()) return false;
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        const auto stokenLifetime = ReadInteger(loginData, L"stoken_expires_in");
        const auto ltokenLifetime = ReadInteger(loginData, L"ltoken_expires_in");
        bool userChanged{};
        {
            std::lock_guard lock(tokenMutex_);
            userChanged = nextUser != userId_;
            userId_ = nextUser;
            email_ = ReadString(loginData, L"email");
            username_ = ReadString(loginData, L"username");
            stoken_ = std::move(nextStoken);
            ltoken_ = std::move(nextLtoken);
            stokenExpiresAtUnix_ = stokenLifetime > 0 ? now + stokenLifetime : 0;
            ltokenExpiresAtUnix_ = ltokenLifetime > 0 ? now + ltokenLifetime : 0;
            recoveryEmail_ = ReadString(loginData, L"recovery_email");
            avatarData_ = ReadString(loginData, L"avatar_data");
            hasEmail_ = !loginData.HasKey(L"has_email") || ReadBool(loginData, L"has_email");
            hasRecoveryEmail_ = ReadBool(loginData, L"has_recovery_email");
            hasPassword_ = !loginData.HasKey(L"has_password") || ReadBool(loginData, L"has_password");
            twoFaEnabled_ = ReadBool(loginData, L"two_fa_enabled");
            accountStatus_ = ReadString(loginData, L"account_status");
            if (accountStatus_.empty()) accountStatus_ = ReadBool(loginData, L"locked") ? L"locked" : L"active";
            locked_ = ReadBool(loginData, L"locked") || accountStatus_ == L"locked";
            lockedAt_ = ReadString(loginData, L"locked_at");
            ++authSessionRevision_;
        }
        if (userChanged)
        {
            std::lock_guard lock(devicesMutex_);
            devices_.clear();
            ++devicesRevision_;
        }
        PersistSession();
        NotifyLtokenChanged();
        return true;
    }

    AccountApiResult AccountService::VerifyTwoFaLogin(std::wstring_view token, std::wstring_view code)
    {
        while (!code.empty() && iswspace(code.front())) code.remove_prefix(1);
        while (!code.empty() && iswspace(code.back())) code.remove_suffix(1);
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"two_fa_token", winrt::Windows::Data::Json::JsonValue::CreateStringValue(token));
        request.Insert(L"code", winrt::Windows::Data::Json::JsonValue::CreateStringValue(code));
        auto response = http_.SendAnonymous(L"POST", L"/api/auth/login/2fa/verify", request.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (!result.ok || !result.data || result.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
            return result;
        const auto data = result.data.GetObject();
        if (!ApplyLoginSession(data))
        {
            result.ok = false;
            result.code = OsmiumErrorCode::InvalidResponse;
            return result;
        }
        return result;
    }

    AccountApiResult AccountService::RefreshLtoken()
    {
        // Serialize explicit rotations so parallel account requests cannot race and invalidate each other's token.
        // 旋转（token rotation）期间等待的普通请求会在 EnsureLtoken 中复查当前令牌，避免重复轮换。
        AccountApiResult result;
        {
            std::lock_guard refreshLock(ltokenRefreshMutex_);
            result = RefreshLtokenCore();
        }
        if (result.ok) NotifyLtokenChanged();
        return result;
    }

    AccountApiResult AccountService::EnsureLtoken()
    {
        if (!CurrentLtoken().empty()) return {true, 200, std::nullopt, OsmiumErrorCode::Ok, nullptr};
        AccountApiResult result;
        {
            std::lock_guard refreshLock(ltokenRefreshMutex_);
            if (!CurrentLtoken().empty()) return {true, 200, std::nullopt, OsmiumErrorCode::Ok, nullptr};
            result = RefreshLtokenCore();
        }
        if (result.ok) NotifyLtokenChanged();
        return result;
    }

    void AccountService::SetLtokenChangedHandler(LtokenChangedHandler handler)
    {
        std::lock_guard lock(ltokenChangedMutex_);
        ltokenChangedHandler_ = std::move(handler);
    }

    void AccountService::NotifyLtokenChanged()
    {
        std::wstring token;
        {
            std::lock_guard lock(tokenMutex_);
            token = ltoken_;
        }
        LtokenChangedHandler handler;
        {
            std::lock_guard lock(ltokenChangedMutex_);
            handler = ltokenChangedHandler_;
        }
        // Invoke outside both service locks: the observer may enqueue signaling work on another thread.
        if (handler) handler(token);
    }

    AccountApiResult AccountService::RefreshLtokenCore()
    {
        std::wstring sessionToken;
        std::wstring profileDeviceId;
        std::uint64_t sessionRevision{};
        {
            std::lock_guard lock(tokenMutex_);
            if (stoken_.empty()) return {false, 403, std::nullopt, OsmiumErrorCode::Forbidden, nullptr};
            sessionToken = stoken_;
            profileDeviceId = profile_.deviceId;
            sessionRevision = authSessionRevision_;
        }
        const auto response = http_.SendWithSessionToken(L"POST", L"/api/auth/ltoken", sessionToken, L"{}", true);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        const auto sessionIsCurrent = [&]
            {
                std::lock_guard lock(tokenMutex_);
                return authSessionRevision_ == sessionRevision && stoken_ == sessionToken;
            };
        if (!result.ok || !result.data || result.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
        {
            if (result.httpStatusCode == 403 && sessionIsCurrent()) Logout();
            return result;
        }
        if (!sessionIsCurrent()) return {false, 403, std::nullopt, OsmiumErrorCode::Forbidden, nullptr};
        const auto data = result.data.GetObject();
        const auto boundDevice = DeviceIdentity::NormalizeDeviceId(ReadString(data, L"device_id"));
        if (!boundDevice.empty() && boundDevice != profileDeviceId)
        {
            Logout();
            result.ok = false;
            result.code = OsmiumErrorCode::Forbidden;
            return result;
        }
        auto nextUser = ReadString(data, L"user_id");
        const bool hasEmail = !data.HasKey(L"has_email") || ReadBool(data, L"has_email");
        const bool hasRecoveryEmail = ReadBool(data, L"has_recovery_email");
        const bool hasPassword = !data.HasKey(L"has_password") || ReadBool(data, L"has_password");
        const bool twoFaEnabled = ReadBool(data, L"two_fa_enabled");
        auto nextEmail = ReadString(data, L"email");
        auto nextRecoveryEmail = hasRecoveryEmail ? ReadString(data, L"recovery_email") : std::wstring{};
        auto nextUsername = ReadString(data, L"username");
        auto nextAvatarData = ReadString(data, L"avatar_data");
        auto nextAccountStatus = ReadString(data, L"account_status");
        if (nextAccountStatus.empty()) nextAccountStatus = ReadBool(data, L"locked") ? L"locked" : L"active";
        const bool locked = ReadBool(data, L"locked") || nextAccountStatus == L"locked";
        auto nextLockedAt = ReadString(data, L"locked_at");
        auto nextLtoken = ReadString(data, L"ltoken");
        if (nextLtoken.empty())
        {
            result.ok = false;
            result.code = OsmiumErrorCode::InvalidResponse;
            return result;
        }
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        const auto expires = ReadInteger(data, L"expires_in");
        {
            std::lock_guard lock(tokenMutex_);
            if (authSessionRevision_ != sessionRevision || stoken_ != sessionToken)
                return {false, 403, std::nullopt, OsmiumErrorCode::Forbidden, nullptr};
            if (!nextUser.empty()) userId_ = std::move(nextUser);
            hasEmail_ = hasEmail;
            hasRecoveryEmail_ = hasRecoveryEmail;
            hasPassword_ = hasPassword;
            twoFaEnabled_ = twoFaEnabled;
            if (hasEmail && !nextEmail.empty()) email_ = std::move(nextEmail);
            else if (!hasEmail) email_.clear();
            recoveryEmail_ = std::move(nextRecoveryEmail);
            if (!nextUsername.empty()) username_ = std::move(nextUsername);
            avatarData_ = std::move(nextAvatarData);
            accountStatus_ = std::move(nextAccountStatus);
            locked_ = locked;
            lockedAt_ = std::move(nextLockedAt);
            ltoken_ = std::move(nextLtoken);
            ltokenExpiresAtUnix_ = expires > 0 ? now + expires : 0;
        }
        PersistSession();
        return result;
    }

    bool AccountService::IsLtokenExpiringSoon() const
    {
        std::lock_guard lock(tokenMutex_);
        if (ltoken_.empty()) return true;
        if (ltokenExpiresAtUnix_ == 0) return false;
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        return now >= ltokenExpiresAtUnix_ - 180;
    }

    AccountApiResult AccountService::RefreshDevices()
    {
        if (const auto refreshed = EnsureLtoken(); !refreshed.ok) return refreshed;
        std::uint64_t revision;
        { std::lock_guard lock(devicesMutex_); revision = devicesRevision_; }
        std::vector<AccountDevice> devices;
        AccountApiResult result{};
        int offset = 0;
        while (offset < 1000)
        {
            const auto path = L"/api/account/devices?offset=" + std::to_wstring(offset);
            const auto response = http_.SendAuthenticated(L"GET", path, CurrentLtoken(), {}, true);
            result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
            if (!result.ok || !result.data || result.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
                return result;
            const auto data = result.data.GetObject();
            if (!data.HasKey(L"devices") || data.GetNamedValue(L"devices").ValueType() !=
                winrt::Windows::Data::Json::JsonValueType::Array)
            {
                result.ok = false;
                result.code = OsmiumErrorCode::InvalidResponse;
                return result;
            }
            AppendAccountDevices(data.GetNamedArray(L"devices"), devices);
            if (!data.HasKey(L"next_offset") ||
                data.GetNamedValue(L"next_offset").ValueType() != winrt::Windows::Data::Json::JsonValueType::Number) break;
            const auto next = static_cast<int>(data.GetNamedNumber(L"next_offset"));
            if (next <= offset) break;
            offset = next;
        }
        {
            std::lock_guard lock(devicesMutex_);
            if (devicesRevision_ == revision)
            {
                devices_ = std::move(devices);
                ++devicesRevision_;
            }
        }
        return result;
    }

    AccountApiResult AccountService::GetDevicesPage(int offset, AccountDevicesListData& page)
    {
        page = {};
        std::uint64_t devicesRevision;
        { std::lock_guard lock(devicesMutex_); devicesRevision = devicesRevision_; }
        auto result = GetDevicesPage(offset);
        if (!result.ok) return result;
        if (!result.data || result.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
        {
            result.ok = false;
            result.code = OsmiumErrorCode::InvalidResponse;
            return result;
        }

        const auto data = result.data.GetObject();
        if (!data.HasKey(L"devices") || data.GetNamedValue(L"devices").ValueType() !=
            winrt::Windows::Data::Json::JsonValueType::Array)
        {
            result.ok = false;
            result.code = OsmiumErrorCode::InvalidResponse;
            return result;
        }

        const auto devices = data.GetNamedArray(L"devices");
        AppendAccountDeviceDtos(devices, page.Devices);
        page.MaxDevices = ReadOptionalInt(data, L"max_devices").value_or(0);
        page.TotalDevices = ReadOptionalInt(data, L"total_devices");
        page.NextOffset = ReadOptionalInt(data, L"next_offset");

        // The C# refresh path updates the shared device roster from offset zero so the
        // sidebar and remote-connect selector see the same presence data as this page.
        if (offset == 0)
        {
            std::vector<AccountDevice> refreshedDevices;
            AppendAccountDevices(devices, refreshedDevices);
            std::lock_guard lock(devicesMutex_);
            if (devicesRevision_ == devicesRevision)
            {
                devices_ = std::move(refreshedDevices);
                ++devicesRevision_;
            }
        }
        return result;
    }

    std::wstring AccountService::FormatFriendlyError(
        int code, unsigned statusCode, std::optional<unsigned long long> retryAfterSeconds) const
    {
        // The old account service localized protocol error codes before returning them to pages.
        // Keep that policy beside the API result so every migrated account flow gets the same text.
        const auto translate = [](std::wstring_view key)
            { return LocalizationService::GetString(key); };
        std::wstring waitText;
        const auto formatCooldown = [&](std::wstring_view generalKey, std::wstring_view timedKey)
            {
                if (waitText.empty()) return translate(generalKey);
                const std::array arguments{ waitText };
                return LocalizationService::Format(timedKey, arguments);
            };
        if (retryAfterSeconds && *retryAfterSeconds > 0)
        {
            // The server sends Retry-After as seconds; preserve the legacy hour/minute/second
            // presentation without narrowing a potentially large value.
            const auto total = std::min(*retryAfterSeconds,
                static_cast<unsigned long long>(std::numeric_limits<std::int64_t>::max()));
            const auto hours = total / 3600;
            const auto minutes = total % 3600 / 60;
            const auto seconds = total % 60;
            if (hours > 0 && minutes > 0)
            {
                const std::array arguments{ std::to_wstring(hours), std::to_wstring(minutes) };
                waitText = LocalizationService::Format(L"Acc_WaitHoursMinsFmt", arguments);
            }
            else if (hours > 0)
            {
                const std::array arguments{ std::to_wstring(hours) };
                waitText = LocalizationService::Format(L"Acc_WaitHoursFmt", arguments);
            }
            else if (minutes > 0)
            {
                const std::array arguments{ std::to_wstring(minutes) };
                waitText = LocalizationService::Format(L"Acc_WaitMinsFmt", arguments);
            }
            else
            {
                const std::array arguments{ std::to_wstring(seconds) };
                waitText = LocalizationService::Format(L"Acc_WaitSecsFmt", arguments);
            }
        }

        switch (code)
        {
        case OsmiumErrorCode::AccountLocked:
        case OsmiumErrorCode::AccountAlreadyLocked: return translate(L"Acc_ErrLocked");
        case OsmiumErrorCode::AccountNotLocked: return translate(L"Acc_StatusNormal");
        case OsmiumErrorCode::InvalidCredentials: return translate(L"Acc_ErrInvalidCredentials");
        case OsmiumErrorCode::EmailAlreadyRegistered: return translate(L"Acc_ErrEmailRegistered");
        case OsmiumErrorCode::RegistrationDailyLimit: return translate(L"Acc_ErrRegistrationDailyLimit");
        case OsmiumErrorCode::EmailMismatch: return translate(L"Acc_ErrEmailMismatch");
        case OsmiumErrorCode::InvalidEmail:
        case OsmiumErrorCode::InvalidEmailHeader: return translate(L"Acc_ErrInvalidEmail");
        case OsmiumErrorCode::RecoveryEmailNotSet: return translate(L"Acc_ErrRecoveryEmailNotSet");
        case OsmiumErrorCode::RecoveryEmailAlreadyUsed: return translate(L"Acc_ErrRecoveryEmailUsed");
        case OsmiumErrorCode::RecoveryEmailSameAsPrimary: return translate(L"Acc_ErrRecoveryEmailSameAsPrimary");
        case OsmiumErrorCode::RecoverySessionExpired: return translate(L"Acc_ErrRecoverySessionExpired");
        case OsmiumErrorCode::EmailConfirmTooManyAttempts: return translate(L"Acc_ErrEmailConfirmAttempts");
        case OsmiumErrorCode::InvalidPassword: return translate(L"Acc_ErrPasswordLength");
        case OsmiumErrorCode::PasswordMatchesAccount: return translate(L"Acc_ErrPasswordMatchesAccount");
        case OsmiumErrorCode::AccountNotFound: return translate(L"Acc_ErrAccountNotFound");
        case OsmiumErrorCode::OtpExpired: return translate(L"Acc_ErrOtpExpired");
        case OsmiumErrorCode::OtpInvalid:
        case OsmiumErrorCode::InvalidOtpFormat: return translate(L"Acc_ErrOtpInvalid");
        case OsmiumErrorCode::OtpTooManyAttempts: return translate(L"Acc_ErrOtpAttempts");
        case OsmiumErrorCode::OtpCooldown: return translate(L"Acc_ErrOtpCooldown");
        case OsmiumErrorCode::QrExpired: return translate(L"Acc_ErrQrExpired");
        case OsmiumErrorCode::QrNotFound:
        case OsmiumErrorCode::QrInvalidSignature:
        case OsmiumErrorCode::QrStateInvalid: return translate(L"Acc_ErrQrInvalid");
        case OsmiumErrorCode::QrConfirmCooldown: return translate(L"Acc_ErrQrCooldown");
        case OsmiumErrorCode::QrCancelled: return translate(L"Acc_ErrQrCancelled");
        case OsmiumErrorCode::ChallengeExpired:
        case OsmiumErrorCode::ChallengeNotFound:
        case OsmiumErrorCode::CsrfInvalid:
        case OsmiumErrorCode::CaptchaFailed:
        case OsmiumErrorCode::CaptchaUpstreamError:
        case OsmiumErrorCode::TicketExpired: return translate(L"Acc_ErrCaptchaFailed");
        case OsmiumErrorCode::GeetestNotConfigured: return translate(L"Acc_ErrGeetestNotConfigured");
        case OsmiumErrorCode::SmtpNotConfigured: return translate(L"Acc_ErrSmtpNotConfigured");
        case OsmiumErrorCode::SmtpSendFailed:
        case OsmiumErrorCode::SmtpTimeout: return translate(L"Acc_ErrSmtpSendFailed");
        case OsmiumErrorCode::DeviceLimitExceeded: return translate(L"Acc_ErrDeviceLimit");
        case OsmiumErrorCode::InvalidAvatar:
        case OsmiumErrorCode::PayloadTooLarge: return translate(L"Acc_ErrInvalidAvatar");
        case OsmiumErrorCode::InvalidUsername: return translate(L"Acc_ErrInvalidUsername");
        case OsmiumErrorCode::AccountAuthRequired:
        case OsmiumErrorCode::Forbidden: return translate(L"Acc_ErrAuthRequired");
        case OsmiumErrorCode::AccountProfileIncomplete: return translate(L"Acc_ErrProfileIncomplete");
        case OsmiumErrorCode::AccountEmailRequired: return translate(L"Acc_ErrEmailRequired");
        case OsmiumErrorCode::PasswordAlreadySet: return translate(L"Acc_ErrPasswordAlreadySet");
        case OsmiumErrorCode::OAuthAlreadyBound: return translate(L"Acc_ErrOAuthAlreadyBound");
        case OsmiumErrorCode::OAuthProviderAlreadyBound: return translate(L"Acc_ErrOAuthProviderAlreadyBound");
        case OsmiumErrorCode::OAuthProviderInvalid: return translate(L"Acc_ErrOAuthInvalidProvider");
        case OsmiumErrorCode::OAuthExpired: return translate(L"Acc_ErrOAuthExpired");
        case OsmiumErrorCode::OAuthFailed: return translate(L"Acc_ErrOAuthFailed");
        case OsmiumErrorCode::OAuthNotConfigured: return translate(L"Acc_ErrOAuthNotConfigured");
        case OsmiumErrorCode::TwoFaInvalid: return translate(L"Acc_ErrTwoFaInvalid");
        case OsmiumErrorCode::TwoFaExpired: return translate(L"Acc_ErrTwoFaExpired");
        case OsmiumErrorCode::TwoFaAlreadyEnabled: return translate(L"Acc_ErrTwoFaAlreadyEnabled");
        case OsmiumErrorCode::TwoFaNotEnabled: return translate(L"Acc_ErrTwoFaNotEnabled");
        case OsmiumErrorCode::LoginKeyInvalid: return translate(L"Acc_ErrLoginKeyInvalid");
        case OsmiumErrorCode::LoginKeyLimitExceeded: return translate(L"Acc_ErrLoginKeyLimit");
        case OsmiumErrorCode::VersionUnsupported: return translate(L"Acc_ErrVersionUnsupported");
        case OsmiumErrorCode::DeviceIdConflict: return translate(L"Acc_ErrDeviceIdConflict");
        case OsmiumErrorCode::RateLimited:
        case OsmiumErrorCode::UserDailyOpsExceeded:
        case OsmiumErrorCode::ConcurrentOperation: return translate(L"Acc_ErrRateLimited");
        case OsmiumErrorCode::DeviceOffline: return translate(L"Power_ErrDeviceOffline");
        case OsmiumErrorCode::SelfConnect: return translate(L"Power_ErrSelfTarget");
        case OsmiumErrorCode::PowerDisabled: return translate(L"Power_ErrDisabled");
        case OsmiumErrorCode::PowerUnsupported: return translate(L"Power_ErrUnsupported");
        case OsmiumErrorCode::PowerCooldown: return translate(L"Power_ErrCooldown");
        case OsmiumErrorCode::UsernameChangeCooldown:
            return formatCooldown(L"Acc_ErrUsernameCooldown", L"Acc_ErrUsernameCooldownFmt");
        case OsmiumErrorCode::AvatarChangeCooldown:
            return formatCooldown(L"Acc_ErrAvatarCooldown", L"Acc_ErrAvatarCooldownFmt");
        case OsmiumErrorCode::EmailChangeCooldown:
            return formatCooldown(L"Acc_ErrEmailCooldown", L"Acc_ErrEmailCooldownFmt");
        case OsmiumErrorCode::RecoveryEmailChangeCooldown:
            return formatCooldown(L"Acc_ErrRecoveryEmailCooldown", L"Acc_ErrRecoveryEmailCooldownFmt");
        case OsmiumErrorCode::PasswordResetCooldown:
            return formatCooldown(L"Acc_ErrPasswordResetCooldown", L"Acc_ErrPasswordResetCooldownFmt");
        case OsmiumErrorCode::ServiceQuotaExceeded:
        case OsmiumErrorCode::ServerMisconfigured:
        case OsmiumErrorCode::InternalError: return translate(L"Acc_ErrServiceBusy");
        case OsmiumErrorCode::NetworkError: return translate(L"Acc_ErrNetwork");
        default:
            if (statusCode == 423) return translate(L"Acc_ErrLocked");
            if (statusCode == 429) return translate(L"Acc_ErrRateLimited");
            if (code > 0) return translate(L"Acc_ErrGeneric") + L" - " + std::to_wstring(code);
            return translate(L"Acc_ErrGeneric");
        }
    }

    AccountApiResult AccountService::RefreshAccountStatus()
    {
        if (!EnsureLtoken().ok)
            return {false, 403, std::nullopt, OsmiumErrorCode::AccountAuthRequired, nullptr};
        const auto response = http_.SendAuthenticated(L"GET", L"/api/account/status", CurrentLtoken(), {}, true);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (!result.ok || !result.data || result.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
            return result;
        const auto data = result.data.GetObject();
        auto userId = ReadString(data, L"user_id");
        const bool hasEmail = !data.HasKey(L"has_email") || ReadBool(data, L"has_email");
        const bool hasRecoveryEmail = ReadBool(data, L"has_recovery_email");
        const bool hasPassword = !data.HasKey(L"has_password") || ReadBool(data, L"has_password");
        const bool twoFaEnabled = ReadBool(data, L"two_fa_enabled");
        auto email = hasEmail ? ReadString(data, L"email") : std::wstring{};
        auto recoveryEmail = hasRecoveryEmail ? ReadString(data, L"recovery_email") : std::wstring{};
        auto username = ReadString(data, L"username");
        auto avatarData = ReadString(data, L"avatar_data");
        auto accountStatus = ReadString(data, L"account_status");
        const bool locked = ReadBool(data, L"locked");
        auto lockedAt = ReadString(data, L"locked_at");
        {
            std::lock_guard lock(tokenMutex_);
            if (!userId.empty()) userId_ = std::move(userId);
            hasEmail_ = hasEmail;
            hasRecoveryEmail_ = hasRecoveryEmail;
            hasPassword_ = hasPassword;
            twoFaEnabled_ = twoFaEnabled;
            email_ = std::move(email);
            recoveryEmail_ = std::move(recoveryEmail);
            if (!username.empty()) username_ = std::move(username);
            avatarData_ = std::move(avatarData);
            accountStatus_ = std::move(accountStatus);
            locked_ = locked;
            lockedAt_ = std::move(lockedAt);
        }
        PersistSession();
        return result;
    }

    AccountApiResult AccountService::LogoutRemote(bool revokeAll)
    {
        AccountApiResult result{true, 200, std::nullopt, OsmiumErrorCode::Ok, nullptr};
        if (!CurrentLtoken().empty())
        {
            const auto profile = ProfileSnapshot();
            winrt::Windows::Data::Json::JsonObject body;
            body.Insert(L"revoke_stoken", winrt::Windows::Data::Json::JsonValue::CreateBooleanValue(revokeAll));
            body.Insert(L"device_id", winrt::Windows::Data::Json::JsonValue::CreateStringValue(profile.deviceId));
            const auto response = http_.SendAuthenticated(L"POST", L"/api/auth/logout", CurrentLtoken(),
                body.Stringify().c_str(), true);
            result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        }
        Logout();
        return result;
    }

    void AccountService::StageServiceSessionForElevation()
    {
        if (serviceHostMode_ || !IsLoggedIn()) return;
        PersistSession();
        const auto source = dataDirectory_ / L"osmium_account_session.dat";
        std::ifstream file(source, std::ios::binary | std::ios::ate);
        if (!file) return;
        const auto length = file.tellg();
        if (length <= 0 || length > 1024 * 1024) return;
        std::vector<std::uint8_t> cipher(static_cast<std::size_t>(length));
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(cipher.data()), static_cast<std::streamsize>(cipher.size()))) return;
        auto plaintext = Unprotect(cipher, false);
        std::vector<std::uint8_t> protectedBytes;
        try { protectedBytes = Protect(plaintext, true); }
        catch (...) { if (!plaintext.empty()) SecureZeroMemory(plaintext.data(), plaintext.size()); throw; }
        if (!plaintext.empty()) SecureZeroMemory(plaintext.data(), plaintext.size());
        const auto bytes = std::as_bytes(std::span(protectedBytes.data(), protectedBytes.size()));
        DpapiStorage::WriteBytesAtomic(dataDirectory_ / L"osmium_account_session.svc.dat", bytes);
        WriteServiceSessionBytes(bytes);
    }

    AccountApiResult AccountService::SendEmailChangeCode(std::wstring_view currentPassword,
        std::wstring_view currentEmail, std::wstring_view newEmail)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"new_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(newEmail));
        if (!currentPassword.empty()) body.Insert(L"password", winrt::Windows::Data::Json::JsonValue::CreateStringValue(currentPassword));
        if (!currentEmail.empty()) body.Insert(L"current_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(currentEmail));
        if (!EnsureLtoken().ok)
            return {false, 403, std::nullopt, OsmiumErrorCode::AccountAuthRequired, nullptr};
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/email/send-code", CurrentLtoken(),
            body.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::ConfirmEmailChange(std::wstring_view currentPassword,
        std::wstring_view newEmail, std::wstring_view code)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"new_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(newEmail));
        body.Insert(L"code", winrt::Windows::Data::Json::JsonValue::CreateStringValue(code));
        if (!currentPassword.empty()) body.Insert(L"password", winrt::Windows::Data::Json::JsonValue::CreateStringValue(currentPassword));
        if (!EnsureLtoken().ok)
            return {false, 403, std::nullopt, OsmiumErrorCode::AccountAuthRequired, nullptr};
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/email/confirm", CurrentLtoken(),
            body.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
        {
            const auto data = result.data.GetObject();
            auto email = ReadString(data, L"email");
            const bool hasEmail = !data.HasKey(L"has_email") || ReadBool(data, L"has_email");
            const bool hasPassword = !data.HasKey(L"has_password") || ReadBool(data, L"has_password");
            {
                std::lock_guard lock(tokenMutex_);
                email_ = std::move(email);
                hasEmail_ = hasEmail;
                hasPassword_ = hasPassword;
            }
            PersistSession();
        }
        return result;
    }

    AccountApiResult AccountService::SendSetPasswordCode(std::wstring_view confirmEmail)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"confirm_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(confirmEmail));
        if (!EnsureLtoken().ok)
            return {false, 403, std::nullopt, OsmiumErrorCode::AccountAuthRequired, nullptr};
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/password/send-code", CurrentLtoken(),
            body.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::ConfirmSetPassword(std::wstring_view code, std::wstring_view newPassword)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"code", winrt::Windows::Data::Json::JsonValue::CreateStringValue(code));
        body.Insert(L"new_password", winrt::Windows::Data::Json::JsonValue::CreateStringValue(newPassword));
        if (!EnsureLtoken().ok)
            return {false, 403, std::nullopt, OsmiumErrorCode::AccountAuthRequired, nullptr};
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/password/confirm", CurrentLtoken(),
            body.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
        {
            const auto data = result.data.GetObject();
            const bool hasEmail = !data.HasKey(L"has_email") || ReadBool(data, L"has_email");
            const bool hasPassword = !data.HasKey(L"has_password") || ReadBool(data, L"has_password");
            {
                std::lock_guard lock(tokenMutex_);
                hasEmail_ = hasEmail;
                hasPassword_ = hasPassword;
            }
            PersistSession();
        }
        return result;
    }

    AccountApiResult AccountService::SendRecoveryEmailCode(std::wstring_view password,
        std::wstring_view currentEmail, std::wstring_view recoveryEmail)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"password", winrt::Windows::Data::Json::JsonValue::CreateStringValue(password));
        body.Insert(L"current_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(currentEmail));
        body.Insert(L"recovery_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(recoveryEmail));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/recovery-email/send-code", CurrentLtoken(),
            body.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::ConfirmRecoveryEmail(std::wstring_view password,
        std::wstring_view recoveryEmail, std::wstring_view code)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"password", winrt::Windows::Data::Json::JsonValue::CreateStringValue(password));
        body.Insert(L"recovery_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(recoveryEmail));
        body.Insert(L"code", winrt::Windows::Data::Json::JsonValue::CreateStringValue(code));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/recovery-email/confirm", CurrentLtoken(),
            body.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
        {
            const auto data = result.data.GetObject();
            auto recoveryEmail = ReadString(data, L"recovery_email");
            const bool hasRecoveryEmail = ReadBool(data, L"has_recovery_email");
            {
                std::lock_guard lock(tokenMutex_);
                recoveryEmail_ = std::move(recoveryEmail);
                hasRecoveryEmail_ = hasRecoveryEmail;
            }
            PersistSession();
        }
        return result;
    }

    AccountApiResult AccountService::SendRemoveRecoveryEmailCode(std::wstring_view password,
        std::wstring_view confirmEmail)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"password", winrt::Windows::Data::Json::JsonValue::CreateStringValue(password));
        body.Insert(L"confirm_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(confirmEmail));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/recovery-email/remove/send-code", CurrentLtoken(),
            body.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::RemoveRecoveryEmail(std::wstring_view password, std::wstring_view code)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"password", winrt::Windows::Data::Json::JsonValue::CreateStringValue(password));
        body.Insert(L"code", winrt::Windows::Data::Json::JsonValue::CreateStringValue(code));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/recovery-email/remove/confirm", CurrentLtoken(),
            body.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
        {
            const auto data = result.data.GetObject();
            auto recoveryEmail = ReadString(data, L"recovery_email");
            const bool hasRecoveryEmail = ReadBool(data, L"has_recovery_email");
            {
                std::lock_guard lock(tokenMutex_);
                recoveryEmail_ = std::move(recoveryEmail);
                hasRecoveryEmail_ = hasRecoveryEmail;
            }
            PersistSession();
        }
        return result;
    }

    AccountApiResult AccountService::SendLockCode(std::wstring_view confirmEmail)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"confirm_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(confirmEmail));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/lock/send-code", CurrentLtoken(),
            body.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::ConfirmLock(std::wstring_view code)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"code", winrt::Windows::Data::Json::JsonValue::CreateStringValue(code));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/lock/confirm", CurrentLtoken(),
            body.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok)
        {
            std::lock_guard lock(tokenMutex_);
            accountStatus_ = L"locked";
            locked_ = true;
        }
        return result;
    }

    AccountApiResult AccountService::SendUnlockCode(std::wstring_view confirmEmail, std::wstring_view channel)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"confirm_email", winrt::Windows::Data::Json::JsonValue::CreateStringValue(confirmEmail));
        body.Insert(L"channel", winrt::Windows::Data::Json::JsonValue::CreateStringValue(channel));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/unlock/send-code", CurrentLtoken(),
            body.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::ConfirmUnlock(std::wstring_view code, std::wstring_view channel)
    {
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"code", winrt::Windows::Data::Json::JsonValue::CreateStringValue(code));
        body.Insert(L"channel", winrt::Windows::Data::Json::JsonValue::CreateStringValue(channel));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/unlock/confirm", CurrentLtoken(),
            body.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok)
        {
            std::lock_guard lock(tokenMutex_);
            accountStatus_ = L"active";
            locked_ = false;
            lockedAt_.clear();
        }
        return result;
    }

    std::vector<AccountDevice> AccountService::Devices() const
    {
        std::lock_guard lock(devicesMutex_);
        return devices_;
    }

    bool AccountService::ApplyDeviceSync(winrt::Windows::Data::Json::JsonObject const& message)
    {
        using namespace winrt::Windows::Data::Json;
        if (!message.HasKey(L"devices")) return false;
        const auto value = message.GetNamedValue(L"devices");
        if (value.ValueType() != JsonValueType::Array) return false;
        std::vector<AccountDevice> devices;
        AppendAccountDevices(value.GetArray(), devices);
        std::lock_guard lock(devicesMutex_);
        devices_ = std::move(devices);
        ++devicesRevision_;
        return true;
    }

    AccountApiResult AccountService::RenameDevice(std::wstring_view deviceId, std::wstring_view customName)
    {
        const auto id = DeviceIdentity::NormalizeDeviceId(deviceId);
        if (id.size() < 6 || id.size() > 12) return {false, 400, std::nullopt, OsmiumErrorCode::InvalidDeviceId, nullptr};
        while (!customName.empty() && iswspace(customName.front())) customName.remove_prefix(1);
        while (!customName.empty() && iswspace(customName.back())) customName.remove_suffix(1);
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"device_id", winrt::Windows::Data::Json::JsonValue::CreateStringValue(id));
        request.Insert(L"custom_name", winrt::Windows::Data::Json::JsonValue::CreateStringValue(customName));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/devices/rename", CurrentLtoken(),
            request.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok) (void)RefreshDevices();
        return result;
    }

    AccountApiResult AccountService::RemoveDevice(std::wstring_view deviceId)
    {
        const auto profile = ProfileSnapshot();
        const auto id = DeviceIdentity::NormalizeDeviceId(deviceId);
        if (id.size() < 6 || id.size() > 12) return {false, 400, std::nullopt, OsmiumErrorCode::InvalidDeviceId, nullptr};
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"device_id", winrt::Windows::Data::Json::JsonValue::CreateStringValue(id));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/devices/remove", CurrentLtoken(),
            request.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok)
        {
            {
                std::lock_guard lock(devicesMutex_);
                std::erase_if(devices_, [&](AccountDevice const& device)
                    { return DeviceIdentity::NormalizeDeviceId(device.deviceId) == id; });
                ++devicesRevision_;
            }
            if (id == DeviceIdentity::NormalizeDeviceId(profile.deviceId)) Logout();
        }
        return result;
    }

    AccountApiResult AccountService::UpdateUsername(std::wstring_view username)
    {
        std::wstring normalized(username);
        while (!normalized.empty() && iswspace(normalized.front())) normalized.erase(normalized.begin());
        while (!normalized.empty() && iswspace(normalized.back())) normalized.pop_back();
        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"username", winrt::Windows::Data::Json::JsonValue::CreateStringValue(normalized));
        request.Insert(L"avatar_data", winrt::Windows::Data::Json::JsonValue::CreateNullValue());
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/profile", CurrentLtoken(),
            request.Stringify().c_str(), false);
        auto result = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
        {
            const auto data = result.data.GetObject();
            const auto returnedName = ReadString(data, L"username");
            auto avatarData = ReadString(data, L"avatar_data");
            {
                std::lock_guard lock(tokenMutex_);
                if (!returnedName.empty()) username_ = returnedName;
                avatarData_ = std::move(avatarData);
            }
            PersistSession();
        }
        return result;
    }

    AccountApiResult AccountService::GetTouchLayouts(std::optional<std::wstring_view> cursor)
    {
        const auto path = LayoutQuery(L"/api/account/touch-layouts", {{L"version", L"2"}, {L"cursor", cursor}});
        const auto response = http_.SendAuthenticated(L"GET", path, CurrentLtoken());
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::ChangeTouchLayout(std::int64_t revision,
        std::optional<winrt::Windows::Data::Json::JsonObject> layout, std::optional<std::wstring_view> removed)
    {
        using namespace winrt::Windows::Data::Json;
        JsonArray upserts;
        JsonArray removes;
        if (layout) upserts.Append(*layout);
        if (removed && !removed->empty()) removes.Append(JsonValue::CreateStringValue(*removed));
        JsonObject body;
        body.Insert(L"revision", JsonValue::CreateNumberValue(static_cast<double>(revision)));
        body.Insert(L"upserts", upserts);
        body.Insert(L"removes", removes);
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/touch-layouts", CurrentLtoken(), body.Stringify().c_str());
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::GetLayoutExchange(std::wstring_view view, std::optional<std::wstring_view> cursor,
        std::optional<std::wstring_view> search, std::optional<std::wstring_view> game)
    {
        const auto path = LayoutQuery(L"/api/account/layout-exchange",
            {{L"view", view}, {L"cursor", cursor}, {L"q", search}, {L"game", game}});
        const auto response = http_.SendAuthenticated(L"GET", path, CurrentLtoken());
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::GetSharedTouchLayout(std::wstring_view view, std::wstring_view id)
    {
        const auto path = LayoutQuery(L"/api/account/layout-exchange", {{L"view", view}, {L"id", id}});
        const auto response = http_.SendAuthenticated(L"GET", path, CurrentLtoken());
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::GetTouchLayoutGames(std::optional<std::wstring_view> cursor, std::wstring_view search)
    {
        const auto path = LayoutQuery(L"/api/account/layout-exchange", {{L"view", L"games"}, {L"cursor", cursor}, {L"q", search}});
        const auto response = http_.SendAuthenticated(L"GET", path, CurrentLtoken());
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::ImportTouchLayout(std::wstring_view view, std::wstring_view id)
    {
        using namespace winrt::Windows::Data::Json;
        JsonObject body;
        body.Insert(L"view", JsonValue::CreateStringValue(view));
        body.Insert(L"id", JsonValue::CreateStringValue(id));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/layout-exchange/import", CurrentLtoken(), body.Stringify().c_str());
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    RemotePowerResult AccountService::SendRemotePower(std::wstring_view deviceId, std::wstring_view action)
    {
        if (!EnsureLtoken().ok)
            return {false, OsmiumErrorCode::AccountAuthRequired};
        const auto id = DeviceIdentity::NormalizeDeviceId(deviceId);
        if (id.size() < 6 || id.size() > 12) return {false, OsmiumErrorCode::InvalidDeviceId};
        std::wstring normalizedAction(action);
        std::transform(normalizedAction.begin(), normalizedAction.end(), normalizedAction.begin(),
            [](wchar_t value) { return static_cast<wchar_t>(std::towlower(value)); });
        if (normalizedAction != L"shutdown" && normalizedAction != L"restart" && normalizedAction != L"sleep" &&
            normalizedAction != L"lock" && normalizedAction != L"wake")
            return {false, OsmiumErrorCode::PowerUnsupported};

        winrt::Windows::Data::Json::JsonObject request;
        request.Insert(L"device_id", winrt::Windows::Data::Json::JsonValue::CreateStringValue(id));
        request.Insert(L"action", winrt::Windows::Data::Json::JsonValue::CreateStringValue(normalizedAction));
        const auto response = http_.SendAuthenticated(L"POST", L"/api/account/devices/power", CurrentLtoken(),
            request.Stringify().c_str(), false);
        auto parsed = ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
        if (!parsed.ok || !parsed.data || parsed.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
            return {false, parsed.code};
        const auto data = parsed.data.GetObject();
        RemotePowerResult result{true, parsed.code};
        result.action = normalizedAction;
        result.alreadyOnline = ReadBool(data, L"already_online");
        result.delaySeconds = static_cast<int>(ReadInteger(data, L"delay_seconds"));
        result.relayedCount = static_cast<int>(ReadInteger(data, L"relayed_count"));
        result.sameSubnetRelayedCount = static_cast<int>(ReadInteger(data, L"same_subnet_relayed_count"));
        if (normalizedAction == L"wake" && !result.alreadyOnline)
        {
            auto macs = ReadStringArray(data, L"wol_macs");
            auto broadcasts = ReadStringArray(data, L"wol_broadcasts");
            if (macs.empty())
            {
                const auto devices = Devices();
                const auto found = std::find_if(devices.begin(), devices.end(), [&](AccountDevice const& device)
                    { return DeviceIdentity::NormalizeDeviceId(device.deviceId) == id; });
                if (found != devices.end())
                {
                    macs = found->wolMacs;
                    broadcasts = found->wolBroadcasts;
                }
            }
            for (auto const& mac : macs)
            {
                for (auto const& broadcast : broadcasts)
                    result.localPacketsSent += SendMagicPackets(mac, broadcast).packetsSent;
                if (broadcasts.empty()) result.localPacketsSent += SendMagicPackets(mac).packetsSent;
            }
        }
        return result;
    }

    void AccountService::PersistSession()
    {
        using namespace winrt::Windows::Data::Json;
        JsonObject session;
        std::wstring savedUserId, savedEmail, savedRecoveryEmail, savedUsername, savedAvatarData, savedStoken;
        long long savedStokenExpiry{};
        bool savedHasRecoveryEmail{}, savedHasEmail{}, savedHasPassword{}, savedTwoFaEnabled{};
        {
            std::lock_guard lock(tokenMutex_);
            savedUserId = userId_;
            savedEmail = email_;
            savedRecoveryEmail = recoveryEmail_;
            savedUsername = username_;
            savedAvatarData = avatarData_;
            savedHasRecoveryEmail = hasRecoveryEmail_;
            savedHasEmail = hasEmail_;
            savedHasPassword = hasPassword_;
            savedTwoFaEnabled = twoFaEnabled_;
            savedStoken = stoken_;
            savedStokenExpiry = stokenExpiresAtUnix_;
        }
        session.Insert(L"UserId", JsonValue::CreateStringValue(savedUserId));
        session.Insert(L"Email", JsonValue::CreateStringValue(savedEmail));
        session.Insert(L"RecoveryEmail", JsonValue::CreateStringValue(savedRecoveryEmail));
        session.Insert(L"HasRecoveryEmail", JsonValue::CreateBooleanValue(savedHasRecoveryEmail));
        session.Insert(L"Username", JsonValue::CreateStringValue(savedUsername));
        if (savedAvatarData.empty()) session.Insert(L"AvatarData", JsonValue::CreateNullValue());
        else session.Insert(L"AvatarData", JsonValue::CreateStringValue(savedAvatarData));
        session.Insert(L"Stoken", JsonValue::CreateStringValue(savedStoken));
        session.Insert(L"StokenExpiresAtUnix", JsonValue::CreateNumberValue(static_cast<double>(savedStokenExpiry)));
        session.Insert(L"HasEmail", JsonValue::CreateBooleanValue(savedHasEmail));
        session.Insert(L"HasPassword", JsonValue::CreateBooleanValue(savedHasPassword));
        session.Insert(L"TwoFaEnabled", JsonValue::CreateBooleanValue(savedTwoFaEnabled));
        auto serialized = ToUtf8(session.Stringify().c_str());
        std::vector<std::uint8_t> encrypted;
        std::vector<std::uint8_t> serviceEncrypted;
        try
        {
            encrypted = Protect(serialized, serviceHostMode_);
            if (!serviceHostMode_ && IsServiceAutoStartEnabled())
                serviceEncrypted = Protect(serialized, true);
        }
        catch (...) { if (!serialized.empty()) SecureZeroMemory(serialized.data(), serialized.size()); throw; }
        if (!serialized.empty()) SecureZeroMemory(serialized.data(), serialized.size());
        std::filesystem::create_directories(dataDirectory_);
        auto path = dataDirectory_ / (serviceHostMode_ ? L"osmium_account_session.svc.dat" : L"osmium_account_session.dat");
        auto temporary = path;
        temporary += L".tmp";
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
            file.write(reinterpret_cast<char const*>(encrypted.data()), static_cast<std::streamsize>(encrypted.size()));
            file.flush();
            if (!file) throw std::runtime_error("Could not save the account session");
        }
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            DeleteFileW(temporary.c_str());
            winrt::throw_last_error();
        }
        if (!serviceEncrypted.empty())
        {
            const auto serviceBytes = std::as_bytes(std::span(serviceEncrypted.data(), serviceEncrypted.size()));
            DpapiStorage::WriteBytesAtomic(dataDirectory_ / L"osmium_account_session.svc.dat", serviceBytes);
            WriteServiceSessionBytes(serviceBytes);
        }
    }

    void AccountService::LoadPersistedSession()
    {
        const auto path = dataDirectory_ / (serviceHostMode_ ? L"osmium_account_session.svc.dat" : L"osmium_account_session.dat");
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) return;
        const auto size = file.tellg();
        if (size <= 0 || size > 1024 * 1024) return;
        std::vector<std::uint8_t> cipher(static_cast<std::size_t>(size));
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(cipher.data()), static_cast<std::streamsize>(cipher.size()))) return;
        auto plaintext = Unprotect(cipher, serviceHostMode_);
        auto session = winrt::Windows::Data::Json::JsonObject::Parse(winrt::to_hstring(plaintext));
        if (!plaintext.empty()) SecureZeroMemory(plaintext.data(), plaintext.size());
        auto savedStoken = ReadString(session, L"Stoken");
        const auto savedStokenExpiry = ReadInteger(session, L"StokenExpiresAtUnix");
        const auto savedUserId = ReadString(session, L"UserId");
        const auto savedEmail = ReadString(session, L"Email");
        const auto savedRecoveryEmail = ReadString(session, L"RecoveryEmail");
        const auto savedUsername = ReadString(session, L"Username");
        const auto savedAvatarData = ReadString(session, L"AvatarData");
        const bool savedHasEmail = !session.HasKey(L"HasEmail") || ReadBool(session, L"HasEmail");
        const bool savedHasRecoveryEmail = ReadBool(session, L"HasRecoveryEmail");
        const bool savedHasPassword = !session.HasKey(L"HasPassword") || ReadBool(session, L"HasPassword");
        const bool savedTwoFaEnabled = ReadBool(session, L"TwoFaEnabled");
        {
            std::lock_guard lock(tokenMutex_);
            userId_ = savedUserId;
            email_ = savedHasEmail ? savedEmail : std::wstring{};
            recoveryEmail_ = savedHasRecoveryEmail ? savedRecoveryEmail : std::wstring{};
            username_ = savedUsername;
            avatarData_ = savedAvatarData;
            hasEmail_ = savedHasEmail;
            hasRecoveryEmail_ = savedHasRecoveryEmail;
            hasPassword_ = savedHasPassword;
            twoFaEnabled_ = savedTwoFaEnabled;
            stoken_ = std::move(savedStoken);
            stokenExpiresAtUnix_ = savedStokenExpiry;
            ++authSessionRevision_;
        }
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        bool expired{};
        {
            std::lock_guard lock(tokenMutex_);
            expired = stokenExpiresAtUnix_ > 0 && stokenExpiresAtUnix_ <= now;
        }
        if (expired) Logout();
    }

    void AccountService::Logout()
    {
        ClearSessionState(false);
    }

    void AccountService::HandleRemoteRevoked()
    {
        ClearSessionState(false);
    }

    void AccountService::ClearSessionState(bool clearAccountDetails)
    {
        bool removePersistedSession{};
        {
            std::lock_guard lock(devicesMutex_);
            devices_.clear();
            ++devicesRevision_;
        }
        {
            std::lock_guard lock(tokenMutex_);
            SecureZeroMemory(stoken_.data(), stoken_.size() * sizeof(wchar_t));
            stoken_.clear();
            SecureZeroMemory(ltoken_.data(), ltoken_.size() * sizeof(wchar_t));
            ltoken_.clear();
            stokenExpiresAtUnix_ = 0;
            ltokenExpiresAtUnix_ = 0;
            userId_.clear();
            if (clearAccountDetails)
            {
                email_.clear();
                recoveryEmail_.clear();
                username_.clear();
                avatarData_.clear();
            }
            hasEmail_ = true;
            hasRecoveryEmail_ = false;
            hasPassword_ = true;
            twoFaEnabled_ = false;
            accountStatus_ = L"unknown";
            locked_ = false;
            lockedAt_.clear();
            ++authSessionRevision_;
            removePersistedSession = email_.empty();
        }

        try
        {
            if (removePersistedSession)
            {
                DeleteFileW((dataDirectory_ / (serviceHostMode_ ? L"osmium_account_session.svc.dat" : L"osmium_account_session.dat")).c_str());
                if (!serviceHostMode_)
                {
                    DpapiStorage::SecureDeleteFile(dataDirectory_ / L"osmium_account_session.svc.dat");
                    RemoveServiceSessionFile();
                }
            }
            else
            {
                // C# ClearSessionState(clearEmail: false) keeps the account identity visible after sign-out/revocation.
                // 远端撤销账号会清除令牌，但保留邮箱和用户名用于登录界面恢复。
                PersistSession();
                if (!serviceHostMode_ && !IsServiceAutoStartEnabled())
                {
                    DpapiStorage::SecureDeleteFile(dataDirectory_ / L"osmium_account_session.svc.dat");
                    RemoveServiceSessionFile();
                }
            }
        }
        catch (...)
        {
            NotifyLtokenChanged();
            DeleteFileW((dataDirectory_ / (serviceHostMode_ ? L"osmium_account_session.svc.dat" : L"osmium_account_session.dat")).c_str());
            if (!serviceHostMode_)
            {
                DpapiStorage::SecureDeleteFile(dataDirectory_ / L"osmium_account_session.svc.dat");
                RemoveServiceSessionFile();
            }
            throw;
        }
        NotifyLtokenChanged();
    }

    void AccountService::UpdateLocalIdentity(std::wstring deviceId, std::wstring deviceSecret)
    {
        std::lock_guard lock(tokenMutex_);
        if (profile_.deviceId == deviceId && profile_.deviceSecret == deviceSecret) return;
        profile_.deviceId = std::move(deviceId);
        profile_.deviceSecret = std::move(deviceSecret);
        ++authSessionRevision_;
    }

    bool AccountService::IsLoggedIn() const
    {
        std::lock_guard lock(tokenMutex_);
        if (stoken_.empty()) return false;
        if (stokenExpiresAtUnix_ == 0) return true;
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        return now < stokenExpiresAtUnix_ - 30;
    }

    bool AccountService::IsLocked() const
    {
        std::lock_guard lock(tokenMutex_);
        return locked_;
    }

    bool AccountService::IsProfileComplete() const
    {
        std::lock_guard lock(tokenMutex_);
        if (stoken_.empty() || !hasEmail_ || !hasPassword_ || locked_) return false;
        if (stokenExpiresAtUnix_ == 0) return true;
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        return now < stokenExpiresAtUnix_ - 30;
    }
    std::wstring AccountService::Email() const
    {
        std::lock_guard lock(tokenMutex_);
        return email_;
    }
    std::wstring AccountService::Username() const
    {
        std::lock_guard lock(tokenMutex_);
        return username_;
    }
    std::wstring AccountService::UserId() const
    {
        std::lock_guard lock(tokenMutex_);
        return userId_;
    }
    std::wstring AccountService::CurrentLtoken() const
    {
        std::lock_guard lock(tokenMutex_);
        if (ltoken_.empty() || (ltokenExpiresAtUnix_ > 0 &&
            std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count() >=
                ltokenExpiresAtUnix_ - 180)) return {};
        return ltoken_;
    }
    bool AccountService::HasEmail() const
    {
        std::lock_guard lock(tokenMutex_);
        return hasEmail_;
    }
    bool AccountService::HasPassword() const
    {
        std::lock_guard lock(tokenMutex_);
        return hasPassword_;
    }
    bool AccountService::TwoFaEnabled() const
    {
        std::lock_guard lock(tokenMutex_);
        return twoFaEnabled_;
    }
    std::wstring AccountService::RecoveryEmail() const
    {
        std::lock_guard lock(tokenMutex_);
        return recoveryEmail_;
    }
}
