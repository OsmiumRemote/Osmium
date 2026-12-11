#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Media;
import winrt.Windows.UI;

#include "UI/Xaml/Control/OsmiumLogoControl.g.h"

namespace winrt::Osmium::UI::Xaml::Control::implementation
{
    struct OsmiumLogoControl : OsmiumLogoControlT<OsmiumLogoControl>
    {
        OsmiumLogoControl();
        Microsoft::UI::Xaml::Media::Brush AccentBrush();
        void AccentBrush(Microsoft::UI::Xaml::Media::Brush const& value);
        static Microsoft::UI::Xaml::DependencyProperty AccentBrushProperty();
    };
}

namespace winrt::Osmium::UI::Xaml::Control::factory_implementation
{
    struct OsmiumLogoControl : OsmiumLogoControlT<OsmiumLogoControl, implementation::OsmiumLogoControl> {};
}
