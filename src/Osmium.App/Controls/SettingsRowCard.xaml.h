#pragma once

import std;
import winrt.base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import Osmium.UI.Shell.TrimmedToolTipController;

#include "Controls/SettingsRowCard.g.h"

namespace winrt::Osmium::App::Controls::implementation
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

    private:
        static void OnPropertyChanged(Microsoft::UI::Xaml::DependencyObject const& sender, Microsoft::UI::Xaml::DependencyPropertyChangedEventArgs const&);
        void SyncAppearance();
        ::Osmium::UI::Shell::TrimmedToolTipController titleToolTip_;
    };
}

namespace winrt::Osmium::App::Controls::factory_implementation
{
    struct SettingsRowCard : SettingsRowCardT<SettingsRowCard, implementation::SettingsRowCard> {};
}
