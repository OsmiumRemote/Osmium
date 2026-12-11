module;
#include <windows.h>

#undef GetObject

module Osmium.Core.AccountService;

import std;
import winrt.Windows.Data.Json;
import Osmium.Core.DeviceIdentity;

namespace Osmium::Core
{
    namespace
    {
        using winrt::Windows::Data::Json::JsonObject;
        using winrt::Windows::Data::Json::JsonValue;

        void PutString(JsonObject& object, wchar_t const* name, std::wstring_view value)
        {
            object.Insert(name, JsonValue::CreateStringValue(value));
        }

        std::wstring Trim(std::wstring_view value)
        {
            std::size_t begin{}, end = value.size();
            while (begin < end && iswspace(value[begin])) ++begin;
            while (end > begin && iswspace(value[end - 1])) --end;
            return std::wstring(value.substr(begin, end - begin));
        }

        std::wstring HistoryPath(std::wstring_view path, std::optional<std::wstring_view> cursor)
        {
            if (!cursor || cursor->empty()) return std::wstring(path);
            constexpr wchar_t Hex[] = L"0123456789ABCDEF";
            const int byteCount = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, cursor->data(),
                static_cast<int>(cursor->size()), nullptr, 0, nullptr, nullptr);
            if (byteCount <= 0) throw std::invalid_argument("Invalid history cursor");
            std::string utf8(static_cast<std::size_t>(byteCount), '\0');
            if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, cursor->data(), static_cast<int>(cursor->size()),
                utf8.data(), byteCount, nullptr, nullptr)) throw std::invalid_argument("Invalid history cursor");
            std::wstring escaped;
            for (unsigned char ch : utf8)
            {
                if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
                    ch == '-' || ch == '_' || ch == '.' || ch == '~') escaped.push_back(static_cast<wchar_t>(ch));
                else
                {
                    escaped.push_back(L'%');
                    escaped.push_back(Hex[ch >> 4]);
                    escaped.push_back(Hex[ch & 0xf]);
                }
            }
            return std::wstring(path) + L"?cursor=" + escaped;
        }
    }

    AccountApiResult AccountService::SendAuthenticatedRequest(std::wstring_view method, std::wstring_view path,
        std::optional<JsonObject> body)
    {
        if (!EnsureLtoken().ok) return {false, 403, std::nullopt, OsmiumErrorCode::InvalidResponse};
        const auto response = http_.SendAuthenticated(method, path, CurrentLtoken(), body ? body->Stringify().c_str() : L"", false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::GetRegistrationConfig()
    {
        const auto response = http_.SendAnonymous(L"GET", L"/api/auth/registration-config");
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::CancelOAuthLogin(std::wstring_view state, std::wstring_view pollSecret)
    {
        JsonObject body;
        PutString(body, L"state", Trim(state));
        const auto response = http_.SendWithHeader(L"POST", L"/api/auth/oauth/cancel", L"X-OAuth-Secret",
            pollSecret, body.Stringify().c_str(), false);
        return ParseAccountResponse(response.statusCode, response.body, response.retryAfterSeconds);
    }

    AccountApiResult AccountService::UpdateProfile(std::optional<std::wstring_view> username,
        std::optional<std::wstring_view> avatarData)
    {
        JsonObject body;
        body.Insert(L"username", username ? JsonValue::CreateStringValue(Trim(*username)) : JsonValue::CreateNullValue());
        body.Insert(L"avatar_data", avatarData ? JsonValue::CreateStringValue(*avatarData) : JsonValue::CreateNullValue());
        auto result = SendAuthenticatedRequest(L"POST", L"/api/account/profile", body);
        if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
        {
            auto data = result.data.GetObject();
            std::optional<std::wstring> username;
            std::optional<std::wstring> avatarData;
            if (data.HasKey(L"username") && data.GetNamedValue(L"username").ValueType() == winrt::Windows::Data::Json::JsonValueType::String)
                username = data.GetNamedString(L"username");
            if (data.HasKey(L"avatar_data") && data.GetNamedValue(L"avatar_data").ValueType() == winrt::Windows::Data::Json::JsonValueType::String)
                avatarData = data.GetNamedString(L"avatar_data");
            {
                std::lock_guard lock(tokenMutex_);
                if (username) username_ = std::move(*username);
                if (avatarData) avatarData_ = std::move(*avatarData);
            }
            PersistSession();
        }
        return result;
    }

    AccountApiResult AccountService::DeleteAccount(std::wstring_view password)
    {
        JsonObject body;
        PutString(body, L"password", password);
        auto result = SendAuthenticatedRequest(L"POST", L"/api/account/delete", body);
        if (result.ok) ClearSessionState(true);
        return result;
    }

    AccountApiResult AccountService::RequestDeviceUpdate(std::wstring_view deviceId)
    {
        const auto id = DeviceIdentity::NormalizeDeviceId(deviceId);
        if (id.size() < 6 || id.size() > 12) return {false, 400, std::nullopt, OsmiumErrorCode::InvalidDeviceId, nullptr};
        winrt::Windows::Data::Json::JsonObject body;
        body.Insert(L"device_id", winrt::Windows::Data::Json::JsonValue::CreateStringValue(id));
        return SendAuthenticatedRequest(L"POST", L"/api/account/devices/update", body);
    }

    AccountApiResult AccountService::GetDevicesPage(int offset)
    {
        if (offset < 0) return {false, 0, std::nullopt, OsmiumErrorCode::InvalidResponse};
        return SendAuthenticatedRequest(L"GET", L"/api/account/devices?offset=" + std::to_wstring(offset));
    }

    AccountApiResult AccountService::GetLoginHistory(std::optional<std::wstring_view> cursor)
    {
        return SendAuthenticatedRequest(L"GET", HistoryPath(L"/api/account/login-history", cursor));
    }

    AccountApiResult AccountService::GetRemoteHistory(std::optional<std::wstring_view> cursor)
    {
        return SendAuthenticatedRequest(L"GET", HistoryPath(L"/api/account/remote-history", cursor));
    }

    AccountApiResult AccountService::GetQuickLaunchApps()
    {
        return SendAuthenticatedRequest(L"GET", L"/api/account/quick-launch/apps");
    }

    AccountApiResult AccountService::AddQuickLaunchApp(std::wstring_view deviceId, std::wstring_view name,
        std::wstring_view executablePath, std::optional<std::wstring_view> iconData)
    {
        JsonObject body;
        PutString(body, L"device_id", DeviceIdentity::NormalizeDeviceId(deviceId));
        PutString(body, L"name", Trim(name));
        PutString(body, L"exe_path", Trim(executablePath));
        body.Insert(L"icon_data", iconData && !Trim(*iconData).empty() ? JsonValue::CreateStringValue(Trim(*iconData)) : JsonValue::CreateNullValue());
        return SendAuthenticatedRequest(L"POST", L"/api/account/quick-launch/apps", body);
    }

    AccountApiResult AccountService::DeleteQuickLaunchApp(std::wstring_view appId)
    {
        JsonObject body;
        PutString(body, L"id", Trim(appId));
        return SendAuthenticatedRequest(L"POST", L"/api/account/quick-launch/apps/delete", body);
    }

    AccountApiResult AccountService::GetBlacklist()
    {
        return SendAuthenticatedRequest(L"GET", L"/api/account/blacklist");
    }

    AccountApiResult AccountService::RemoveBlacklistUser(std::wstring_view blockedUserId)
    {
        JsonObject body;
        PutString(body, L"blocked_user_id", blockedUserId);
        return SendAuthenticatedRequest(L"POST", L"/api/account/blacklist/remove", body);
    }

    AccountApiResult AccountService::StartTwoFaSetup(std::wstring_view password)
    {
        JsonObject body;
        PutString(body, L"password", password);
        return SendAuthenticatedRequest(L"POST", L"/api/account/2fa/setup/start", body);
    }

    AccountApiResult AccountService::ConfirmTwoFaSetup(std::wstring_view setupToken, std::wstring_view code)
    {
        JsonObject body;
        PutString(body, L"setup_token", Trim(setupToken));
        PutString(body, L"code", Trim(code));
        auto result = SendAuthenticatedRequest(L"POST", L"/api/account/2fa/setup/confirm", body);
        if (result.ok)
        {
            {
                std::lock_guard lock(tokenMutex_);
                twoFaEnabled_ = true;
            }
            PersistSession();
        }
        return result;
    }

    AccountApiResult AccountService::RemoveTwoFa(std::wstring_view password)
    {
        JsonObject body;
        PutString(body, L"password", password);
        auto result = SendAuthenticatedRequest(L"POST", L"/api/account/2fa/remove", body);
        if (result.ok)
        {
            {
                std::lock_guard lock(tokenMutex_);
                twoFaEnabled_ = false;
            }
            PersistSession();
        }
        return result;
    }

    AccountApiResult AccountService::GetLoginKeys()
    {
        return SendAuthenticatedRequest(L"GET", L"/api/account/login-keys");
    }

    AccountApiResult AccountService::StartCreateLoginKeySendCode(std::wstring_view confirmEmail)
    {
        JsonObject body;
        PutString(body, L"confirm_email", Trim(confirmEmail));
        return SendAuthenticatedRequest(L"POST", L"/api/account/login-keys/send-code", body);
    }

    AccountApiResult AccountService::CreateLoginKey(std::wstring_view code, std::wstring_view name)
    {
        JsonObject body;
        PutString(body, L"code", Trim(code));
        PutString(body, L"name", Trim(name));
        return SendAuthenticatedRequest(L"POST", L"/api/account/login-keys/create", body);
    }

    AccountApiResult AccountService::DeleteLoginKey(std::wstring_view id)
    {
        JsonObject body;
        PutString(body, L"id", Trim(id));
        return SendAuthenticatedRequest(L"POST", L"/api/account/login-keys/delete", body);
    }
}
