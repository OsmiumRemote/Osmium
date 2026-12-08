#include "XamlWorkaround.h"
#include "ViewModels/UiLocalization.h"
#if __has_include("ViewModels/UiLocalization.g.cpp")
#include "ViewModels/UiLocalization.g.cpp"
#endif

import Osmium.Core.LocalizationService;

namespace winrt::Osmium::ViewModels::implementation
{
    winrt::Osmium::ViewModels::UiLocalization UiLocalization::Current()
    {
        static const auto instance = winrt::make<UiLocalization>();
        return instance;
    }

    void UiLocalization::Language(hstring const& value)
    {
        if (m_language == value) return;
        m_language = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{ L"Language" });
    }

    hstring UiLocalization::Text(hstring const& key, hstring const&) const
    {
        return hstring{ ::Osmium::Core::LocalizationService::GetString(key) };
    }

    event_token UiLocalization::PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler)
    {
        return m_propertyChanged.add(handler);
    }

    void UiLocalization::PropertyChanged(event_token const& token) noexcept
    {
        m_propertyChanged.remove(token);
    }
}
