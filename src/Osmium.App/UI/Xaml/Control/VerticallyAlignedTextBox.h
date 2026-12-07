#pragma once

import winrt.base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Data;

#include "UI/Xaml/Control/VerticallyAlignedTextBox.g.h"

namespace winrt::Osmium::UI::Xaml::Control::implementation
{
    struct VerticallyAlignedTextBox : VerticallyAlignedTextBoxT<VerticallyAlignedTextBox>
    {
        VerticallyAlignedTextBox();
        void OnApplyTemplate();

    private:
        void BindVerticalContentAlignment(winrt::hstring const& name);
    };
}

namespace winrt::Osmium::UI::Xaml::Control::factory_implementation
{
    struct VerticallyAlignedTextBox : VerticallyAlignedTextBoxT<VerticallyAlignedTextBox, implementation::VerticallyAlignedTextBox> {};
}
