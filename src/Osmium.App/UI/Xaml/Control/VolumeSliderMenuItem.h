#pragma once

import std;
import winrt.base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Controls.Primitives;

#include "UI/Xaml/Control/VolumeSliderMenuItem.g.h"

namespace winrt::Osmium::UI::Xaml::Control::implementation
{
    struct VolumeSliderMenuItem : VolumeSliderMenuItemT<VolumeSliderMenuItem>
    {
        VolumeSliderMenuItem();
        double Volume();
        void Volume(double value);
        winrt::hstring ValueLabel();
        void ValueLabel(winrt::hstring const& value);
        winrt::event_token VolumeChanged(Microsoft::UI::Xaml::Controls::Primitives::RangeBaseValueChangedEventHandler const& handler);
        void VolumeChanged(winrt::event_token const& token) noexcept;
        void OnApplyTemplate();

    private:
        void SetSliderValue();
        Microsoft::UI::Xaml::Controls::Slider slider_{nullptr};
        Microsoft::UI::Xaml::Controls::TextBlock valueText_{nullptr};
        Microsoft::UI::Xaml::Controls::Primitives::RangeBase::ValueChanged_revoker sliderChanged_;
        winrt::event<Microsoft::UI::Xaml::Controls::Primitives::RangeBaseValueChangedEventHandler> volumeChanged_;
        double volume_{100};
        winrt::hstring valueLabel_{L"100%"};
        bool syncingValue_{};
    };
}

namespace winrt::Osmium::UI::Xaml::Control::factory_implementation
{
    struct VolumeSliderMenuItem : VolumeSliderMenuItemT<VolumeSliderMenuItem, implementation::VolumeSliderMenuItem> {};
}
