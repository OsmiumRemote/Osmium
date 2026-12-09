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
        std::mutex resourceMutex;
        winrt::Microsoft::Windows::ApplicationModel::Resources::ResourceManager resourceManager{nullptr};
        winrt::Microsoft::Windows::ApplicationModel::Resources::ResourceContext resourceContext{nullptr};
        std::wstring activeLanguage;

#if defined(_DEBUG)
        // Exercise the same indexed property-resource lookup used by WinUI's
        // ModernResourceProvider, independently of XAML loading.
        void TraceResourceCandidates(std::wstring_view stage, std::wstring_view language)
        {
            std::uint32_t index = 0;
            try
            {
                using namespace winrt::Microsoft::Windows::ApplicationModel::Resources;
                ResourceManager manager;
                auto context = manager.CreateResourceContext();
                context.QualifierValues().Insert(L"Language", winrt::hstring(language));
                auto resources = manager.MainResourceMap().GetSubtree(L"Resources");
                const auto count = resources.ResourceCount();
                if (count == 0) winrt::throw_hresult(HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
                for (; index < count; ++index)
                    resources.GetValueByIndex(index, context);
                OutputDebugStringW(std::format(L"Osmium MRT {}: {} candidates resolved for {}.\r\n", stage, count, language).c_str());
            }
            catch (winrt::hresult_error const& error)
            {
                OutputDebugStringW(std::format(L"Osmium MRT {}: language={}, index={}, HRESULT=0x{:08X}: {}\r\n",
                    stage, language, index, static_cast<std::uint32_t>(error.code().value), error.message().c_str()).c_str());
            }
        }
#endif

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
        std::lock_guard lock(resourceMutex);
        auto language = ResolveLanguage(preferredLanguage);
#if defined(_DEBUG)
        TraceResourceCandidates(L"before override", language);
#endif
        // The unpackaged override is process-local. Restore it from settings on
        // every UI launch, before Application::Start. Resolve auto to a supported
        // nonempty tag; older MRT Core releases reject an empty override.
        winrt::Microsoft::Windows::Globalization::ApplicationLanguages::PrimaryLanguageOverride(winrt::hstring(language));
        activeLanguage = std::move(language);
        resourceContext = nullptr;
#if defined(_DEBUG)
        TraceResourceCandidates(L"after override", activeLanguage);
#endif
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
