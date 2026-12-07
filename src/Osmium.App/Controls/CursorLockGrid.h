#pragma once

import std;
import winrt.base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Input;

#include "Controls/CursorLockGrid.g.h"

namespace winrt::Osmium::App::Controls::implementation
{
    struct CursorLockGrid : CursorLockGridT<CursorLockGrid>
    {
        CursorLockGrid();
        Microsoft::UI::Input::InputCursor CustomCursor();
        void CustomCursor(Microsoft::UI::Input::InputCursor const& value);
    };
}

namespace winrt::Osmium::App::Controls::factory_implementation
{
    struct CursorLockGrid : CursorLockGridT<CursorLockGrid, implementation::CursorLockGrid> {};
}
