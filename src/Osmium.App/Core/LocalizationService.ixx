export module Osmium.Core.LocalizationService;

import std;
import winrt.Microsoft.UI.Xaml.Controls;

export namespace Osmium::Core
{
    class LocalizationService final
    {
    public:
        static void Initialize(std::wstring_view preferredLanguage) noexcept;
        static void ApplyLanguage(std::wstring_view preferredLanguage) noexcept;
        static std::wstring ActiveLanguage();
        static std::wstring ResolveLanguage(std::wstring_view preferredLanguage);
        static std::wstring GetString(std::wstring_view key) noexcept;
        static std::wstring Format(std::wstring_view key, std::span<std::wstring const> arguments) noexcept;
        static void SetComboItems(winrt::Microsoft::UI::Xaml::Controls::ComboBox const& combo,
            std::span<std::pair<std::wstring, std::wstring> const> items);
    };
}
