#pragma once

import winrt_base;
import winrt.Microsoft.UI.Xaml.Data;

#include "ViewModels/UiLocalization.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct UiLocalization : UiLocalizationT<UiLocalization>
    {
        static winrt::Osmium::ViewModels::UiLocalization Current();
        hstring Language() const { return m_language; }
        void Language(hstring const& value);
        hstring Text(hstring const& key, hstring const& language) const;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        hstring m_language;
        winrt::event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct UiLocalization : UiLocalizationT<UiLocalization, implementation::UiLocalization> {};
}
