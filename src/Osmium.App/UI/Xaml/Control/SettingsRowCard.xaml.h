#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import Osmium.UI.Shell.TrimmedToolTipController;

#include "UI/Xaml/Control/SettingsRowCard.g.h"

namespace winrt::Osmium::UI::Xaml::Control::implementation
{
    struct SettingsRowCard : SettingsRowCardT<SettingsRowCard>
    {
        SettingsRowCard();
        winrt::hstring Glyph();
        void Glyph(winrt::hstring const& value);
        static Microsoft::UI::Xaml::DependencyProperty GlyphProperty();
        winrt::hstring Title();
        void Title(winrt::hstring const& value);
        static Microsoft::UI::Xaml::DependencyProperty TitleProperty();
        winrt::hstring Description();
        void Description(winrt::hstring const& value);
        static Microsoft::UI::Xaml::DependencyProperty DescriptionProperty();
        Windows::Foundation::IInspectable ActionContent();
        void ActionContent(Windows::Foundation::IInspectable const& value);
        static Microsoft::UI::Xaml::DependencyProperty ActionContentProperty();
        Windows::Foundation::IInspectable FooterContent();
        void FooterContent(Windows::Foundation::IInspectable const& value);
        static Microsoft::UI::Xaml::DependencyProperty FooterContentProperty();
        bool IsGrouped();
        void IsGrouped(bool value);
        static Microsoft::UI::Xaml::DependencyProperty IsGroupedProperty();
        bool ShowIcon();
        void ShowIcon(bool value);
        static Microsoft::UI::Xaml::DependencyProperty ShowIconProperty();

        Microsoft::UI::Xaml::Visibility DescriptionVisibility(winrt::hstring const& description);
        Microsoft::UI::Xaml::Visibility GlyphVisibility(winrt::hstring const& glyph, bool showIcon);
        Microsoft::UI::Xaml::Visibility FooterVisibility(Windows::Foundation::IInspectable const& footer);
        Microsoft::UI::Xaml::Visibility ChromeVisibility(bool isGrouped);
        Microsoft::UI::Xaml::Thickness TextMargin(bool showIcon);

    private:
        ::Osmium::UI::Shell::TrimmedToolTipController m_titleToolTip;
    };
}

namespace winrt::Osmium::UI::Xaml::Control::factory_implementation
{
    struct SettingsRowCard : SettingsRowCardT<SettingsRowCard, implementation::SettingsRowCard> {};
}
