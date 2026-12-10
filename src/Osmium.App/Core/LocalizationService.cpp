module;
#include <windows.h>
module Osmium.Core.LocalizationService;

import std;
import winrt.Microsoft.Windows.ApplicationModel.Resources;
import winrt.Microsoft.Windows.Globalization;
import winrt.Microsoft.UI.Xaml.Controls;

namespace Osmium::Core
{
    namespace
    {
        std::wstring SystemLanguage()
        {
            return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE ? L"zh-CN" : L"en-US";
        }
    }

    std::wstring LocalizationService::ResolveLanguage(std::wstring_view preferredLanguage)
    {
        if (preferredLanguage == L"en-US") return L"en-US";
        if (preferredLanguage == L"zh-CN") return L"zh-CN";
        return SystemLanguage();
    }

    void LocalizationService::InitializeUiLanguage(std::wstring_view preferredLanguage)
    {
        auto language = ResolveLanguage(preferredLanguage);
        // The unpackaged override is process-local. Restore it from settings on
        // every UI launch, before Application::Start. Resolve auto to a supported
        // nonempty tag; older MRT Core releases reject an empty override.
        winrt::Microsoft::Windows::Globalization::ApplicationLanguages::PrimaryLanguageOverride(winrt::hstring(language));
    }

    std::wstring LocalizationService::ActiveLanguage()
    {
        const auto language = winrt::Microsoft::Windows::Globalization::ApplicationLanguages::PrimaryLanguageOverride();
        return language.empty() ? SystemLanguage() : std::wstring(language);
    }

    std::wstring LocalizationService::GetString(std::wstring_view key) noexcept
    {
        try
        {
            using winrt::Microsoft::Windows::ApplicationModel::Resources::ResourceLoader;
            // Use MRT Core's default resource context, matching the language and PRI selection used by XAML x:Uid.
            // 默认 ResourceLoader 与 XAML 的 x:Uid 共享资源选择规则，避免代码字符串和控件语言分叉。
            ResourceLoader loader;
            return std::wstring(loader.GetString(winrt::hstring(key)));
        }
        catch (winrt::hresult_error const& error)
        {
            OutputDebugStringW(std::format(L"Osmium resource lookup failed for '{}': 0x{:08X} {}\r\n",
                                           key, static_cast<std::uint32_t>(error.code().value), error.message().c_str()).c_str());
        }
        catch (...)
        {
            OutputDebugStringW(std::format(L"Osmium resource lookup failed for '{}': unexpected exception\r\n", key).c_str());
        }
        return std::wstring(key);
    }

    std::wstring LocalizationService::Format(std::wstring_view key, std::span<std::wstring const> arguments) noexcept
    {
        try
        {
            auto value = GetString(key);
            for (std::size_t index = 0; index < arguments.size(); ++index)
            {
                const auto token = L"{" + std::to_wstring(index) + L"}";
                std::size_t position = 0;
                while ((position = value.find(token, position)) != std::wstring::npos)
                {
                    value.replace(position, token.size(), arguments[index]);
                    position += arguments[index].size();
                }
            }
            return value;
        }
        catch (...)
        {
            return std::wstring(key);
        }
    }

    void LocalizationService::SetComboItems(winrt::Microsoft::UI::Xaml::Controls::ComboBox const& combo,
                                            std::span<std::pair<std::wstring, std::wstring> const> items)
    {
        std::wstring selectedTag;
        if (combo.SelectedItem())
        {
            try
            {
                selectedTag = std::wstring(winrt::unbox_value<winrt::hstring>(combo.SelectedItem().as<winrt::Microsoft::UI::Xaml::Controls::ComboBoxItem>().Tag()));
            }
            catch (...)
            {
            }
        }
        combo.Items().Clear();
        int match = 0;
        for (std::size_t index = 0; index < items.size(); ++index)
        {
            winrt::Microsoft::UI::Xaml::Controls::ComboBoxItem item;
            item.Content(winrt::box_value(GetString(items[index].first)));
            item.Tag(winrt::box_value(items[index].second));
            combo.Items().Append(item);
            if (items[index].second == selectedTag) match = static_cast<int>(index);
        }
        if (!items.empty()) combo.SelectedIndex(match);
    }
}
