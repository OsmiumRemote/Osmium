module;
#include <windows.h>
module Osmium.Core.LocalizationService;

import std;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.Windows.ApplicationModel.Resources;
import winrt.Microsoft.Windows.Globalization;

namespace Osmium::Core
{
    namespace
    {
        std::wstring SystemResourceLanguage()
        {
            const auto languages = winrt::Microsoft::Windows::Globalization::ApplicationLanguages::Languages();
            // The embedded shell shares the app's two locales; this reports its best supported system choice without
            // setting a process override or changing MRT's own qualifier fallback.
            // 内嵌终端只带中英文；这里只给它选匹配语言，不改 MRT 的自动资源选择。
            for (auto const& language : languages)
            {
                if (language.size() < 2) continue;
                const auto first = language[0] | 0x20;
                const auto second = language[1] | 0x20;
                if (first == L'z' && second == L'h') return L"zh-CN";
                if (first == L'e' && second == L'n') return L"en-US";
            }
            return L"en-US";
        }
    }

    void LocalizationService::InitializeUiLanguage(std::wstring_view preferredLanguage)
    {
        if (preferredLanguage != L"en-US" && preferredLanguage != L"zh-CN") return;

        // The override is process-local in an unpackaged app, so explicit choices are restored before XAML starts.
        // `auto` is represented by leaving the fresh process override unset; the SDK setter rejects an empty tag.
        // 非打包应用每次启动都是新进程；`auto` 保持默认空 override，让 MRT 按系统语言顺序选择资源。
        winrt::Microsoft::Windows::Globalization::ApplicationLanguages::PrimaryLanguageOverride(winrt::hstring(preferredLanguage));
    }

    std::wstring LocalizationService::ActiveLanguage()
    {
        const auto language = winrt::Microsoft::Windows::Globalization::ApplicationLanguages::PrimaryLanguageOverride();
        return language.empty() ? SystemResourceLanguage() : std::wstring(language);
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

}
