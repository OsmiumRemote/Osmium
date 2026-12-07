#pragma once

import winrt.base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Media;
import winrt.Windows.UI;

#include "Controls/OsmiumLogoControl.g.h"

namespace winrt::Osmium::App::Controls::implementation
{
    struct OsmiumLogoControl : OsmiumLogoControlT<OsmiumLogoControl>
    {
        OsmiumLogoControl();
        Microsoft::UI::Xaml::Media::Brush AccentBrush();
        void AccentBrush(Microsoft::UI::Xaml::Media::Brush const& value);
        static Microsoft::UI::Xaml::DependencyProperty AccentBrushProperty();
    };
}

namespace winrt::Osmium::App::Controls::factory_implementation
{
    struct OsmiumLogoControl : OsmiumLogoControlT<OsmiumLogoControl, implementation::OsmiumLogoControl> {};
}
