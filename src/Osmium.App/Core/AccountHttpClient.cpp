module;

#include <windows.h>
#include <winhttp.h>

module Osmium.Core.AccountHttpClient;
import std;

namespace Osmium::Core
{
    namespace
    {
        class WinHttpHandle final
        {
        public:
            explicit WinHttpHandle(HINTERNET handle = nullptr) noexcept : handle_(handle) {}
            ~WinHttpHandle() { if (handle_) WinHttpCloseHandle(handle_); }
            WinHttpHandle(WinHttpHandle const&) = delete;
            WinHttpHandle& operator=(WinHttpHandle const&) = delete;
            HINTERNET get() const noexcept { return handle_; }
        private:
            HINTERNET handle_{};
        };

        std::string ToUtf8(std::wstring_view text)
        {
            if (text.empty()) return {};
            const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
            if (!size) throw std::system_error(GetLastError(), std::system_category());
            std::string output(static_cast<std::size_t>(size), '\0');
            if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                output.data(), size, nullptr, nullptr)) throw std::system_error(GetLastError(), std::system_category());
            return output;
        }

        std::wstring FromUtf8(std::string_view text)
        {
            if (text.empty()) return {};
            const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                static_cast<int>(text.size()), nullptr, 0);
            if (!size) throw std::system_error(GetLastError(), std::system_category());
            std::wstring output(static_cast<std::size_t>(size), L'\0');
            if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                output.data(), size)) throw std::system_error(GetLastError(), std::system_category());
            return output;
        }

        unsigned long long RetryAfter(HINTERNET request)
        {
            wchar_t value[64]{};
            DWORD length = sizeof(value);
            if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_RETRY_AFTER, WINHTTP_HEADER_NAME_BY_INDEX,
                value, &length, WINHTTP_NO_HEADER_INDEX)) return 0;
            wchar_t* end = nullptr;
            const auto seconds = std::wcstoull(value, &end, 10);
            return end != value && *end == L'\0' ? seconds : 0;
        }

        std::pair<std::wstring, INTERNET_PORT> BuildBase(std::wstring_view server)
        {
            std::wstring value(server);
            while (!value.empty() && iswspace(value.front())) value.erase(value.begin());
            while (!value.empty() && iswspace(value.back())) value.pop_back();
            if (value.starts_with(L"ws://")) value.replace(0, 5, L"http://");
            else if (value.starts_with(L"wss://")) value.replace(0, 6, L"https://");
            URL_COMPONENTS parts{};
            parts.dwStructSize = sizeof(parts);
            parts.dwSchemeLength = static_cast<DWORD>(-1);
            std::wstring host(256, L'\0');
            parts.lpszHostName = host.data();
            parts.dwHostNameLength = static_cast<DWORD>(host.size());
            if (!WinHttpCrackUrl(value.c_str(), static_cast<DWORD>(value.size()), 0, &parts) ||
                parts.nScheme != INTERNET_SCHEME_HTTPS || parts.dwHostNameLength == 0)
                throw std::invalid_argument("Account service URL must use HTTPS");
            host.resize(parts.dwHostNameLength);
            return {std::move(host), parts.nPort};
        }
    }

    AccountHttpClient::AccountHttpClient(std::wstring_view signalingServerUrl, std::wstring_view version, bool bypassProxy)
        : m_version(version), m_bypassProxy(bypassProxy)
    {
        auto [host, port] = BuildBase(signalingServerUrl);
        m_host = std::move(host);
        m_port = port;
        m_baseUrl = L"https://" + m_host;
        if (m_port != INTERNET_DEFAULT_HTTPS_PORT) m_baseUrl += L":" + std::to_wstring(m_port);
    }

    AccountHttpResponse AccountHttpClient::SendAnonymous(std::wstring_view method, std::wstring_view path,
        std::wstring_view jsonBody, bool retryTransient) const
    {
        return Send(method, path, nullptr, {}, jsonBody, retryTransient);
    }

    AccountHttpResponse AccountHttpClient::SendAuthenticated(std::wstring_view method, std::wstring_view path,
        std::wstring_view ltoken, std::wstring_view jsonBody, bool retryTransient) const
    {
        if (ltoken.empty()) return {403, {}, std::nullopt, false};
        return Send(method, path, L"X-LToken", ltoken, jsonBody, retryTransient);
    }

    AccountHttpResponse AccountHttpClient::SendWithSessionToken(std::wstring_view method, std::wstring_view path,
        std::wstring_view stoken, std::wstring_view jsonBody, bool retryTransient) const
    {
        if (stoken.empty()) return {403, {}, std::nullopt, false};
        return Send(method, path, L"X-SToken", stoken, jsonBody, retryTransient);
    }

    AccountHttpResponse AccountHttpClient::SendWithHeader(std::wstring_view method, std::wstring_view path,
        std::wstring_view headerName, std::wstring_view headerValue, std::wstring_view jsonBody,
        bool retryTransient, int receiveTimeoutMs) const
    {
        if (headerName.empty() || headerName.find_first_of(L"\r\n:") != std::wstring_view::npos ||
            headerValue.find_first_of(L"\r\n") != std::wstring_view::npos) return {0, {}, std::nullopt, true};
        return Send(method, path, std::wstring(headerName).c_str(), headerValue, jsonBody, retryTransient, receiveTimeoutMs);
    }

    std::wstring AccountHttpClient::ResolveUrl(std::wstring_view relativeOrAbsoluteUrl) const
    {
        return m_baseUrl + ResolvePath(relativeOrAbsoluteUrl);
    }

    std::wstring AccountHttpClient::ResolvePath(std::wstring_view relativeOrAbsoluteUrl) const
    {
        while (!relativeOrAbsoluteUrl.empty() && iswspace(relativeOrAbsoluteUrl.front())) relativeOrAbsoluteUrl.remove_prefix(1);
        while (!relativeOrAbsoluteUrl.empty() && iswspace(relativeOrAbsoluteUrl.back())) relativeOrAbsoluteUrl.remove_suffix(1);
        if (relativeOrAbsoluteUrl.empty() || relativeOrAbsoluteUrl.starts_with(L"//"))
            throw std::invalid_argument("Invalid account service URL");
        if (relativeOrAbsoluteUrl.starts_with(L"https://"))
        {
            std::wstring url(relativeOrAbsoluteUrl);
            URL_COMPONENTS parts{};
            parts.dwStructSize = sizeof(parts);
            parts.dwSchemeLength = static_cast<DWORD>(-1);
            parts.dwHostNameLength = static_cast<DWORD>(-1);
            parts.dwUrlPathLength = static_cast<DWORD>(-1);
            parts.dwExtraInfoLength = static_cast<DWORD>(-1);
            std::wstring host(512, L'\0'), path(4096, L'\0'), extra(2048, L'\0');
            parts.lpszHostName = host.data(); parts.dwHostNameLength = static_cast<DWORD>(host.size());
            parts.lpszUrlPath = path.data(); parts.dwUrlPathLength = static_cast<DWORD>(path.size());
            parts.lpszExtraInfo = extra.data(); parts.dwExtraInfoLength = static_cast<DWORD>(extra.size());
            if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts) ||
                parts.nScheme != INTERNET_SCHEME_HTTPS || parts.dwUserNameLength || parts.dwPasswordLength ||
                parts.dwHostNameLength != m_host.size() || parts.nPort != m_port ||
                _wcsnicmp(parts.lpszHostName, m_host.c_str(), parts.dwHostNameLength) != 0)
                throw std::invalid_argument("Account service URL points to a different host");
            path.resize(parts.dwUrlPathLength);
            extra.resize(parts.dwExtraInfoLength);
            if (extra.find(L'#') != std::wstring::npos) throw std::invalid_argument("Account service URLs may not include fragments");
            return path + extra;
        }
        if (relativeOrAbsoluteUrl.find(L"://") != std::wstring_view::npos)
            throw std::invalid_argument("Account service URL must use HTTPS");
        if (relativeOrAbsoluteUrl.find(L'#') != std::wstring_view::npos)
            throw std::invalid_argument("Account service paths may not include fragments");
        std::wstring path(relativeOrAbsoluteUrl);
        if (path.front() != L'/') path.insert(path.begin(), L'/');
        return path;
    }

    AccountHttpResponse AccountHttpClient::Send(std::wstring_view method, std::wstring_view path,
        wchar_t const* tokenHeader, std::wstring_view token, std::wstring_view jsonBody, bool retryTransient, int receiveTimeoutMs) const
    {
        constexpr std::array<int, 2> retryDelayMs{350, 900};
        const std::size_t retries = retryTransient ? retryDelayMs.size() : 0;
        for (std::size_t attempt = 0; attempt <= retries; ++attempt)
        {
            try
            {
                WinHttpHandle session(WinHttpOpen((L"Osmium-AccountSecurity/" + m_version).c_str(),
                    m_bypassProxy ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
                if (!session.get()) throw std::system_error(GetLastError(), std::system_category());
                if (receiveTimeoutMs > 0 && !WinHttpSetTimeouts(session.get(), 5000, 5000, 10000, receiveTimeoutMs))
                    throw std::system_error(GetLastError(), std::system_category());
                DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
                WinHttpSetOption(session.get(), WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof(decompression));
                WinHttpHandle connection(WinHttpConnect(session.get(), m_host.c_str(), m_port, 0));
                if (!connection.get()) throw std::system_error(GetLastError(), std::system_category());
                std::wstring relative(path);
                if (relative.empty() || relative.front() != L'/') relative.insert(relative.begin(), L'/');
                WinHttpHandle request(WinHttpOpenRequest(connection.get(), std::wstring(method).c_str(), relative.c_str(),
                    nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
                if (!request.get()) throw std::system_error(GetLastError(), std::system_category());

                DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
                WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));
                const auto headers = L"X-Client-Version: " + m_version + L"\r\n" +
                    (!tokenHeader || token.empty() ? std::wstring{} : std::wstring(tokenHeader) + L": " + std::wstring(token) + L"\r\n") +
                    (jsonBody.empty() ? std::wstring{} : L"Content-Type: application/json; charset=utf-8\r\n");
                if (!WinHttpAddRequestHeaders(request.get(), headers.c_str(), static_cast<DWORD>(headers.size()), WINHTTP_ADDREQ_FLAG_ADD))
                    throw std::system_error(GetLastError(), std::system_category());

                const auto body = ToUtf8(jsonBody);
                if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                    body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()),
                    static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0) || !WinHttpReceiveResponse(request.get(), nullptr))
                    throw std::system_error(GetLastError(), std::system_category());

                DWORD status = 0;
                DWORD statusSize = sizeof(status);
                WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
                std::string response;
                for (;;)
                {
                    DWORD available = 0;
                    if (!WinHttpQueryDataAvailable(request.get(), &available)) throw std::system_error(GetLastError(), std::system_category());
                    if (!available) break;
                    if (response.size() + available > 4 * 1024 * 1024) throw std::length_error("Account response is too large");
                    const auto offset = response.size();
                    response.resize(offset + available);
                    DWORD read = 0;
                    if (!WinHttpReadData(request.get(), response.data() + offset, available, &read))
                        throw std::system_error(GetLastError(), std::system_category());
                    response.resize(offset + read);
                }
                const auto retryAfter = RetryAfter(request.get());
                const bool structuredJson = !response.empty() && response.find_first_not_of(" \t\r\n") != std::string::npos &&
                    response[response.find_first_not_of(" \t\r\n")] == '{';
                if (attempt < retries && !structuredJson && (status == 502 || status == 503 || status == 504))
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(retryDelayMs[attempt]));
                    continue;
                }
                return {status, FromUtf8(response), retryAfter ? std::optional<unsigned long long>(retryAfter) : std::nullopt, false};
            }
            catch (...)
            {
                if (attempt < retries)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(retryDelayMs[attempt]));
                    continue;
                }
                return {0, {}, std::nullopt, true};
            }
        }
        return {0, {}, std::nullopt, true};
    }
}
