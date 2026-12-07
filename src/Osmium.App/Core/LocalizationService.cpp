module;
#include <windows.h>
module Osmium.Core.LocalizationService;

import std;
import winrt.Microsoft.Windows.ApplicationModel.Resources;
import winrt.Microsoft.UI.Xaml.Controls;

namespace Osmium::Core
{
    namespace
    {
        std::mutex resourceMutex;
        winrt::Microsoft::Windows::ApplicationModel::Resources::ResourceManager resourceManager{nullptr};
        winrt::Microsoft::Windows::ApplicationModel::Resources::ResourceContext resourceContext{nullptr};
        std::wstring activeLanguage;

        std::wstring SystemLanguage()
        {
            std::array<wchar_t, LOCALE_NAME_MAX_LENGTH> locale{};
            if (!GetUserDefaultLocaleName(locale.data(), static_cast<int>(locale.size()))) return L"en-US";
            return std::wstring_view(locale.data()).starts_with(L"zh") ? L"zh-CN" : L"en-US";
        }
    }

    std::wstring LocalizationService::ResolveLanguage(std::wstring_view preferredLanguage)
    {
        if (preferredLanguage == L"en-US") return L"en-US";
        if (preferredLanguage == L"zh-CN") return L"zh-CN";
        return SystemLanguage();
    }

    void LocalizationService::Initialize(std::wstring_view preferredLanguage) noexcept
    {
        try
        {
            std::lock_guard lock(resourceMutex);
            if (!resourceManager) resourceManager = winrt::Microsoft::Windows::ApplicationModel::Resources::ResourceManager{};
            if (!resourceContext) resourceContext = resourceManager.CreateResourceContext();
            activeLanguage = ResolveLanguage(preferredLanguage);
            resourceContext.QualifierValues().Insert(L"Language", activeLanguage);
        }
        catch (...) { resourceManager = nullptr; resourceContext = nullptr; activeLanguage = SystemLanguage(); }
    }

    void LocalizationService::ApplyLanguage(std::wstring_view preferredLanguage) noexcept
    {
        Initialize(preferredLanguage);
    }

    std::wstring LocalizationService::ActiveLanguage()
    {
        std::lock_guard lock(resourceMutex);
        if (activeLanguage.empty()) activeLanguage = SystemLanguage();
        return activeLanguage;
    }

    std::wstring LocalizationService::GetString(std::wstring_view key) noexcept
    {
        try
        {
            std::lock_guard lock(resourceMutex);
            if (!resourceManager) resourceManager = winrt::Microsoft::Windows::ApplicationModel::Resources::ResourceManager{};
            if (!resourceContext) resourceContext = resourceManager.CreateResourceContext();
            if (activeLanguage.empty()) activeLanguage = SystemLanguage();
            resourceContext.QualifierValues().Insert(L"Language", activeLanguage);
            const auto candidate = resourceManager.MainResourceMap().TryGetValue(
                winrt::hstring(L"Resources/") + winrt::hstring(key), resourceContext);
            if (candidate) return std::wstring(candidate.ValueAsString());
        }
        catch (...) { }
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
        catch (...) { return std::wstring(key); }
    }

    void LocalizationService::SetComboItems(winrt::Microsoft::UI::Xaml::Controls::ComboBox const& combo,
        std::span<std::pair<std::wstring, std::wstring> const> items)
    {
        std::wstring selectedTag;
        if (combo.SelectedItem())
        {
            try { selectedTag = std::wstring(winrt::unbox_value<winrt::hstring>(combo.SelectedItem().as<winrt::Microsoft::UI::Xaml::Controls::ComboBoxItem>().Tag())); }
            catch (...) { }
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
