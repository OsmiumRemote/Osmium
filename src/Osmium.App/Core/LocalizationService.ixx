export module Osmium.Core.LocalizationService;

import std;

export namespace Osmium::Core
{
    class LocalizationService final
    {
    public:
        static void InitializeUiLanguage(std::wstring_view preferredLanguage);
        static std::wstring ActiveLanguage();
        static std::wstring ResolveLanguage(std::wstring_view preferredLanguage);
        static std::wstring GetString(std::wstring_view key) noexcept;
        static std::wstring Format(std::wstring_view key, std::span<std::wstring const> arguments) noexcept;
    };
}
