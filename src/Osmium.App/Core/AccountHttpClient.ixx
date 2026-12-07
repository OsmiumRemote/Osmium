export module Osmium.Core.AccountHttpClient;

import std;

export namespace Osmium::Core
{
    struct AccountHttpResponse
    {
        unsigned statusCode{};
        std::wstring body;
        std::optional<unsigned long long> retryAfterSeconds;
        bool networkError{};
    };

    class AccountHttpClient final
    {
    public:
        AccountHttpClient(std::wstring_view signalingServerUrl, std::wstring_view version, bool bypassProxy = true);
        AccountHttpResponse SendAnonymous(std::wstring_view method, std::wstring_view path,
            std::wstring_view jsonBody = {}, bool retryTransient = false) const;
        AccountHttpResponse SendAuthenticated(std::wstring_view method, std::wstring_view path,
            std::wstring_view ltoken, std::wstring_view jsonBody = {}, bool retryTransient = false) const;
        AccountHttpResponse SendWithSessionToken(std::wstring_view method, std::wstring_view path,
            std::wstring_view stoken, std::wstring_view jsonBody = {}, bool retryTransient = false) const;
        AccountHttpResponse SendWithHeader(std::wstring_view method, std::wstring_view path,
            std::wstring_view headerName, std::wstring_view headerValue, std::wstring_view jsonBody = {},
            bool retryTransient = false, int receiveTimeoutMs = 0) const;
        std::wstring ResolveUrl(std::wstring_view relativeOrAbsoluteUrl) const;
        std::wstring ResolvePath(std::wstring_view relativeOrAbsoluteUrl) const;

    private:
        AccountHttpResponse Send(std::wstring_view method, std::wstring_view path, wchar_t const* tokenHeader,
            std::wstring_view token, std::wstring_view jsonBody, bool retryTransient, int receiveTimeoutMs = 0) const;
        std::wstring baseUrl_;
        std::wstring host_;
        std::uint16_t port_{};
        std::wstring version_;
        bool bypassProxy_{};
    };
}
