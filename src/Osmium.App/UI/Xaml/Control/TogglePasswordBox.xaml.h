#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Data;
import winrt.Microsoft.UI.Xaml.Media;

#include "UI/Xaml/Control/TogglePasswordBox.g.h"

namespace winrt::Osmium::UI::Xaml::Control::implementation
{
    struct TogglePasswordBox : TogglePasswordBoxT<TogglePasswordBox>
    {
        TogglePasswordBox();
        winrt::hstring Password();
        void Password(winrt::hstring const& value);
        static Microsoft::UI::Xaml::DependencyProperty PasswordProperty();
        winrt::hstring PlaceholderText();
        void PlaceholderText(winrt::hstring const& value);
        winrt::hstring Header();
        void Header(winrt::hstring const& value);
        static Microsoft::UI::Xaml::DependencyProperty HeaderProperty();
        int32_t MaxLength();
        void MaxLength(int32_t value);
        bool AllowReveal();
        void AllowReveal(bool value);
        static Microsoft::UI::Xaml::DependencyProperty AllowRevealProperty();
        bool IsPasswordRevealed();
        void IsPasswordRevealed(bool value);
        static Microsoft::UI::Xaml::DependencyProperty IsPasswordRevealedProperty();
        Microsoft::UI::Xaml::Visibility HeaderVisibility(winrt::hstring const& header);
        Microsoft::UI::Xaml::Visibility RevealVisibility(bool allowReveal);
        Microsoft::UI::Xaml::Thickness RevealPadding(bool allowReveal);
        Microsoft::UI::Xaml::Controls::PasswordRevealMode RevealMode(bool allowReveal, bool revealed);
        winrt::hstring RevealGlyph(bool allowReveal, bool revealed);
        bool FocusPassword(Microsoft::UI::Xaml::FocusState value);
        winrt::event_token PasswordChanged(Microsoft::UI::Xaml::RoutedEventHandler const& handler);
        void PasswordChanged(winrt::event_token const& token) noexcept;
        void RevealToggleBtn_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void InnerPasswordBox_Loaded(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void InnerPasswordBox_PasswordChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        static void OnPasswordPropertyChanged(Microsoft::UI::Xaml::DependencyObject const&, Microsoft::UI::Xaml::DependencyPropertyChangedEventArgs const&);
        static void OnRevealPropertyChanged(Microsoft::UI::Xaml::DependencyObject const& sender, Microsoft::UI::Xaml::DependencyPropertyChangedEventArgs const&);
        void BindVerticalContentAlignment(Windows::Foundation::IInspectable const& part);
        winrt::event<Microsoft::UI::Xaml::RoutedEventHandler> m_passwordChanged;
    };
}

namespace winrt::Osmium::UI::Xaml::Control::factory_implementation
{
    struct TogglePasswordBox : TogglePasswordBoxT<TogglePasswordBox, implementation::TogglePasswordBox> {};
}
