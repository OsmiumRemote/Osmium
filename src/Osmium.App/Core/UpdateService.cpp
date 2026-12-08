module;

#include <windows.h>
#include <winhttp.h>

module Osmium.Update.UpdateService;

import std;
import winrt_base;
import winrt.Windows.Data.Json;
import Osmium.Core.AppVersionInfo;

namespace Osmium::Update
{
    namespace
    {
        constexpr std::size_t MaximumManifestBytes = 128 * 1024;

        class WinHttpHandle final
        {
        public:
            explicit WinHttpHandle(HINTERNET value = nullptr) noexcept : value_(value) {}
            ~WinHttpHandle() { if (value_) WinHttpCloseHandle(value_); }
            WinHttpHandle(WinHttpHandle const&) = delete;
            WinHttpHandle& operator=(WinHttpHandle const&) = delete;
            HINTERNET Get() const noexcept { return value_; }

        private:
            HINTERNET value_{};
        };

        [[noreturn]] void ThrowWinHttpError()
        {
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        }

        std::wstring FromUtf8(std::string_view value)
        {
            if (value.empty()) return {};
            const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                static_cast<int>(value.size()), nullptr, 0);
            if (!length) ThrowWinHttpError();
            std::wstring result(static_cast<std::size_t>(length), L'\0');
            if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                static_cast<int>(value.size()), result.data(), length)) ThrowWinHttpError();
            return result;
        }

        std::string SendGet(std::wstring_view endpoint, std::wstring_view currentVersion)
        {
            std::wstring url(endpoint);
            URL_COMPONENTS parts{};
            parts.dwStructSize = sizeof(parts);
            parts.dwSchemeLength = static_cast<DWORD>(-1);
            parts.dwHostNameLength = static_cast<DWORD>(-1);
            parts.dwUrlPathLength = static_cast<DWORD>(-1);
            parts.dwExtraInfoLength = static_cast<DWORD>(-1);
            if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts)) ThrowWinHttpError();
            if (parts.nScheme != INTERNET_SCHEME_HTTPS || parts.dwUserNameLength || parts.dwPasswordLength ||
                !parts.dwHostNameLength) throw std::invalid_argument("Update endpoint must be an HTTPS URL.");

            std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
            std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
            if (parts.dwExtraInfoLength) path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
            if (path.empty()) path = L"/";

            WinHttpHandle session(WinHttpOpen(L"Osmium Update Client", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
            if (!session.Get()) ThrowWinHttpError();
            if (!WinHttpSetTimeouts(session.Get(), 8000, 8000, 8000, 8000)) ThrowWinHttpError();

            WinHttpHandle connection(WinHttpConnect(session.Get(), host.c_str(), parts.nPort, 0));
            if (!connection.Get()) ThrowWinHttpError();
            WinHttpHandle request(WinHttpOpenRequest(connection.Get(), L"GET", path.c_str(), nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
            if (!request.Get()) ThrowWinHttpError();

            DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            if (!WinHttpSetOption(request.Get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy)))
                ThrowWinHttpError();
            std::wstring headers;
            if (!currentVersion.empty()) headers = L"X-Client-Version: " + std::wstring(currentVersion) + L"\r\n";
            if (!WinHttpSendRequest(request.Get(), headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                headers.empty() ? 0 : static_cast<DWORD>(headers.size()), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
                !WinHttpReceiveResponse(request.Get(), nullptr)) ThrowWinHttpError();

            DWORD status{};
            DWORD statusSize = sizeof(status);
            if (!WinHttpQueryHeaders(request.Get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) ThrowWinHttpError();
            if (status < 200 || status >= 300) throw std::runtime_error("Update request failed with HTTP " + std::to_string(status));

            std::string body;
            for (;;)
            {
                DWORD available{};
                if (!WinHttpQueryDataAvailable(request.Get(), &available)) ThrowWinHttpError();
                if (!available) break;
                if (body.size() + available > MaximumManifestBytes) throw std::length_error("Update manifest is too large.");
                const auto offset = body.size();
                body.resize(offset + available);
                DWORD received{};
                if (!WinHttpReadData(request.Get(), body.data() + offset, available, &received)) ThrowWinHttpError();
                body.resize(offset + received);
            }
            return body;
        }

        std::wstring RequiredString(winrt::Windows::Data::Json::JsonObject const& object, std::wstring_view name)
        {
            const auto key = winrt::hstring(name);
            if (!object.HasKey(key)) throw winrt::hresult_invalid_argument(L"Update manifest is missing a required field.");
            return object.GetNamedString(key).c_str();
        }
    }

    std::optional<std::wstring> UpdateRelease::GetDownloadUri(std::wstring_view kind) const
    {
        const auto found = Downloads.find(kind);
        if (found == Downloads.end()) return std::nullopt;
        URL_COMPONENTS parts{};
        parts.dwStructSize = sizeof(parts);
        parts.dwSchemeLength = static_cast<DWORD>(-1);
        parts.dwHostNameLength = static_cast<DWORD>(-1);
        if (!WinHttpCrackUrl(found->second.c_str(), static_cast<DWORD>(found->second.size()), 0, &parts) ||
            parts.nScheme != INTERNET_SCHEME_HTTPS || parts.dwUserNameLength || parts.dwPasswordLength || !parts.dwHostNameLength)
            return std::nullopt;
        return found->second;
    }

    std::optional<UpdateRelease> CheckForUpdate(std::wstring_view endpoint, std::wstring_view currentVersion)
    {
        const auto body = SendGet(endpoint, currentVersion);
        const auto manifest = winrt::Windows::Data::Json::JsonObject::Parse(winrt::hstring(FromUtf8(body)));
        if (!manifest.GetNamedBoolean(L"ok", false))
            throw winrt::hresult_invalid_argument(L"The update service did not return a successful result.");
        if (!manifest.HasKey(L"data") || manifest.GetNamedValue(L"data").ValueType() ==
            winrt::Windows::Data::Json::JsonValueType::Null) return std::nullopt;

        const auto data = manifest.GetNamedObject(L"data");
        UpdateRelease release;
        release.Version = RequiredString(data, L"version");
        if (data.HasKey(L"notes") && data.GetNamedValue(L"notes").ValueType() ==
            winrt::Windows::Data::Json::JsonValueType::String) release.Notes = data.GetNamedString(L"notes").c_str();
        if (data.HasKey(L"downloads") && data.GetNamedValue(L"downloads").ValueType() ==
            winrt::Windows::Data::Json::JsonValueType::Object)
        {
            const auto downloads = data.GetNamedObject(L"downloads");
            for (auto const& item : downloads)
                if (item.Value().ValueType() == winrt::Windows::Data::Json::JsonValueType::String)
                    release.Downloads.emplace(item.Key().c_str(), item.Value().GetString().c_str());
        }

        const auto latest = Osmium::Core::AppVersionInfo::ParseFourPart(release.Version);
        const auto current = Osmium::Core::AppVersionInfo::ParseFourPart(currentVersion);
        if (!latest || !current) throw winrt::hresult_invalid_argument(L"The update version could not be read.");
        return *latest > *current ? std::optional<UpdateRelease>(std::move(release)) : std::nullopt;
    }
}
