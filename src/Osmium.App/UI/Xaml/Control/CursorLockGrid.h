#pragma once

import std;
import winrt.base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Input;

#include "UI/Xaml/Control/CursorLockGrid.g.h"

namespace winrt::Osmium::UI::Xaml::Control::implementation
{
    struct CursorLockGrid : CursorLockGridT<CursorLockGrid>
    {
        CursorLockGrid();
        Microsoft::UI::Input::InputCursor CustomCursor();
        void CustomCursor(Microsoft::UI::Input::InputCursor const& value);
    };
}

namespace winrt::Osmium::UI::Xaml::Control::factory_implementation
{
    struct CursorLockGrid : CursorLockGridT<CursorLockGrid, implementation::CursorLockGrid> {};
}
