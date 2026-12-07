module Osmium.Core.RelayDiagnostics;

import std;

namespace Osmium::Core
{
    namespace
    {
        bool EqualsInsensitive(std::wstring_view left, std::wstring_view right) noexcept
        {
            if (left.size() != right.size()) return false;
            for (std::size_t i = 0; i < left.size(); ++i)
                if (std::towlower(left[i]) != std::towlower(right[i])) return false;
            return true;
        }

        std::wstring DecodeQuery(std::wstring_view value)
        {
            std::wstring result;
            result.reserve(value.size());
            auto hex = [](wchar_t ch) -> int
            {
                if (ch >= L'0' && ch <= L'9') return ch - L'0';
                if (ch >= L'a' && ch <= L'f') return ch - L'a' + 10;
                if (ch >= L'A' && ch <= L'F') return ch - L'A' + 10;
                return -1;
            };
            for (std::size_t i = 0; i < value.size(); ++i)
            {
                if (value[i] == L'%' && i + 2 < value.size())
                {
                    const int a = hex(value[i + 1]), b = hex(value[i + 2]);
                    if (a >= 0 && b >= 0) { result.push_back(static_cast<wchar_t>((a << 4) | b)); i += 2; continue; }
                }
                result.push_back(value[i] == L'+' ? L' ' : value[i]);
            }
            return result;
        }

        std::wstring FindQueryValue(std::wstring_view query, std::wstring_view key)
        {
            if (!query.empty() && query.front() == L'?') query.remove_prefix(1);
            while (!query.empty())
            {
                const auto amp = query.find(L'&');
                const auto part = query.substr(0, amp);
                const auto eq = part.find(L'=');
                if (eq != std::wstring_view::npos && EqualsInsensitive(part.substr(0, eq), key))
                    return DecodeQuery(part.substr(eq + 1));
                if (amp == std::wstring_view::npos) break;
                query.remove_prefix(amp + 1);
            }
            return {};
        }

        std::wstring CorrelationId(RelayResponseHeaders const* headers)
        {
            if (!headers) return {};
            constexpr std::array<std::wstring_view, 6> names{
                L"x-request-id", L"x-correlation-id", L"cf-ray", L"x-trace-id", L"request-id", L"traceparent"};
            for (auto const wanted : names)
                for (auto const& [key, values] : *headers)
                    if (EqualsInsensitive(key, wanted))
                        for (auto const& value : values)
                        {
                            const auto first = value.find_first_not_of(L" \t\r\n");
                            if (first != std::wstring::npos)
                            {
                                const auto last = value.find_last_not_of(L" \t\r\n");
                                return key + L"=" + value.substr(first, last - first + 1);
                            }
                        }
            return {};
        }
    }

    std::wstring SanitizeRelayErrorText(std::wstring_view text)
    {
        std::wstring result(text);
        std::size_t search = 0;
        while (search < result.size())
        {
            std::size_t marker = std::wstring::npos;
            for (std::size_t i = search; i + 6 <= result.size(); ++i)
                if (EqualsInsensitive(std::wstring_view(result).substr(i, 6), L"token=")) { marker = i; break; }
            if (marker == std::wstring::npos) break;
            if (marker == 0 || (result[marker - 1] != L'?' && result[marker - 1] != L'&'))
            {
                search = marker + 6;
                continue;
            }
            const auto valueStart = marker + 6;
            auto valueEnd = valueStart;
            while (valueEnd < result.size() && result[valueEnd] != L'&' && !std::iswspace(result[valueEnd]) &&
                result[valueEnd] != L'"' && result[valueEnd] != L'\'') ++valueEnd;
            result.replace(valueStart, valueEnd - valueStart, L"<redacted>");
            search = valueStart + 10;
        }
        return result;
    }

    std::wstring FormatRelayFailure(std::wstring_view relayUri, int localRole, std::wstring_view stage,
        int statusCode, RelayResponseHeaders const* responseHeaders, std::wstring_view errorMessage,
        std::wstring_view websocketError, std::wstring_view socketError)
    {
        const auto schemeEnd = relayUri.find(L"://");
        const auto queryStart = relayUri.find(L'?');
        const auto fragmentStart = relayUri.find(L'#');
        const auto pathEnd = std::min(queryStart == std::wstring_view::npos ? relayUri.size() : queryStart,
            fragmentStart == std::wstring_view::npos ? relayUri.size() : fragmentStart);
        const auto node = relayUri.substr(0, pathEnd);
        const auto query = queryStart == std::wstring_view::npos ? std::wstring_view{} :
            relayUri.substr(queryStart, fragmentStart == std::wstring_view::npos ? std::wstring_view::npos : fragmentStart - queryStart);
        const auto sessionId = FindQueryValue(query, L"sessionId");
        const auto requestId = CorrelationId(responseHeaders);
        std::wstring result = L"CloudRelayTransport " + std::wstring(stage) + L" failed (role=" +
            (localRole == 2 ? L"host" : L"client") + L", node=" + std::wstring(node);
        if (!sessionId.empty()) result += L", session=" + sessionId;
        if (statusCode > 0) result += L", http=" + std::to_wstring(statusCode);
        if (!requestId.empty()) result += L", reqId=" + requestId;
        if (!websocketError.empty()) result += L", wsErr=" + std::wstring(websocketError);
        if (!socketError.empty()) result += L", sockErr=" + std::wstring(socketError);
        result += L")";
        if (!errorMessage.empty()) result += L": " + SanitizeRelayErrorText(errorMessage);
        return result;
    }
}
