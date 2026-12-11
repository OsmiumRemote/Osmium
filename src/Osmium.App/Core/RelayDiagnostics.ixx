export module Osmium.Core.RelayDiagnostics;

import std;

export namespace Osmium::Core
{
    using RelayResponseHeaders = std::map<std::wstring, std::vector<std::wstring>, std::less<>>;
    std::wstring SanitizeRelayErrorText(std::wstring_view text);
    std::wstring FormatRelayFailure(std::wstring_view relayUri, int localRole, std::wstring_view stage,
        int statusCode, RelayResponseHeaders const* responseHeaders, std::wstring_view errorMessage = {},
        std::wstring_view websocketError = {}, std::wstring_view socketError = {});
}
