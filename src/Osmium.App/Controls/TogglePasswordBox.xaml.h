#pragma once

import winrt.base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Data;
import winrt.Microsoft.UI.Xaml.Media;

#include "Controls/TogglePasswordBox.g.h"

namespace winrt::Osmium::App::Controls::implementation
{
    struct TogglePasswordBox : TogglePasswordBoxT<TogglePasswordBox>
    {
        TogglePasswordBox();
        winrt::hstring Password();
        void Password(winrt::hstring const& value);
        winrt::hstring PlaceholderText();
        void PlaceholderText(winrt::hstring const& value);
        winrt::hstring Header();
        void Header(winrt::hstring const& value);
        int32_t MaxLength();
        void MaxLength(int32_t value);
        bool AllowReveal() const noexcept;
        void AllowReveal(bool value);
        bool IsPasswordRevealed() const noexcept;
        void IsPasswordRevealed(bool value);
        bool FocusPassword(Microsoft::UI::Xaml::FocusState value);
        winrt::event_token PasswordChanged(Microsoft::UI::Xaml::RoutedEventHandler const& handler);
        void PasswordChanged(winrt::event_token const& token) noexcept;
        void RevealToggleBtn_Click(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void InnerPasswordBox_Loaded(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void InnerPasswordBox_PasswordChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        void ApplyRevealVisuals();
        void BindVerticalContentAlignment(Windows::Foundation::IInspectable const& part);
        winrt::event<Microsoft::UI::Xaml::RoutedEventHandler> passwordChanged_;
        bool allowReveal_{true};
        bool isPasswordRevealed_{};
    };
}

namespace winrt::Osmium::App::Controls::factory_implementation
{
    struct TogglePasswordBox : TogglePasswordBoxT<TogglePasswordBox, implementation::TogglePasswordBox> {};
}
