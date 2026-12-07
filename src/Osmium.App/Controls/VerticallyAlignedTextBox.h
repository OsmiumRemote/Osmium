#pragma once

import winrt.base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Data;

#include "Controls/VerticallyAlignedTextBox.g.h"

namespace winrt::Osmium::App::Controls::implementation
{
    struct VerticallyAlignedTextBox : VerticallyAlignedTextBoxT<VerticallyAlignedTextBox>
    {
        VerticallyAlignedTextBox();
        void OnApplyTemplate();

    private:
        void BindVerticalContentAlignment(winrt::hstring const& name);
    };
}

namespace winrt::Osmium::App::Controls::factory_implementation
{
    struct VerticallyAlignedTextBox : VerticallyAlignedTextBoxT<VerticallyAlignedTextBox, implementation::VerticallyAlignedTextBox> {};
}
