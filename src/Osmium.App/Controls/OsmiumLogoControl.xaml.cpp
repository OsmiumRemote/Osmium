import std;
#include "Controls/OsmiumLogoControl.xaml.h"
#if __has_include("Controls/OsmiumLogoControl.g.cpp")
#include "Controls/OsmiumLogoControl.g.cpp"
#endif

namespace winrt::Osmium::App::Controls::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using Windows::Foundation::IInspectable;

    OsmiumLogoControl::OsmiumLogoControl()
    {
        InitializeComponent();
    }

    DependencyProperty OsmiumLogoControl::AccentBrushProperty()
    {
        static auto const property = DependencyProperty::Register(
            L"AccentBrush", winrt::xaml_typename<Media::Brush>(), winrt::xaml_typename<class_type>(),
            PropertyMetadata{ Media::SolidColorBrush{ Windows::UI::Color{ 255, 96, 205, 255 } } });
        return property;
    }

    Media::Brush OsmiumLogoControl::AccentBrush()
    {
        return GetValue(AccentBrushProperty()).as<Media::Brush>();
    }

    void OsmiumLogoControl::AccentBrush(Media::Brush const& value)
    {
        SetValue(AccentBrushProperty(), value);
    }
}
