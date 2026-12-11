#include "XamlWorkaround.h"
#include "ViewModels/RemoteDisplayTabEntry.h"
#if __has_include("ViewModels/RemoteDisplayTabEntry.g.cpp")
#include "ViewModels/RemoteDisplayTabEntry.g.cpp"
#endif

import std;
import winrt.Windows.UI;
import winrt.Microsoft.UI.Xaml.Media;
import winrt.Microsoft.UI.Xaml.Data;

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml::Media;

    void RemoteDisplayTabEntry::Notify(hstring const& name)
    {
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{ name });
    }

    void RemoteDisplayTabEntry::SetVisualState(bool active, bool hovered, bool dark, bool fullscreen, bool showSeparator)
    {
        if (m_visualStateInitialized && m_active == active && m_hovered == hovered && m_dark == dark &&
            m_fullscreen == fullscreen && m_showSeparator == showSeparator) return;
        m_visualStateInitialized = true;
        m_active = active;
        m_hovered = hovered;
        m_dark = dark;
        m_fullscreen = fullscreen;
        m_showSeparator = showSeparator;

        const auto color = [](std::uint8_t alpha, std::uint8_t red, std::uint8_t green, std::uint8_t blue)
            {
                return winrt::Windows::UI::Color{ alpha, red, green, blue };
            };
        const auto background = active
            ? SolidColorBrush(fullscreen ? color(0x88, 0x24, 0x2C, 0x3A) : color(dark ? 0x26 : 0xDC, 0xFF, 0xFF, 0xFF))
            : hovered
            ? SolidColorBrush(fullscreen ? color(0x2C, 0, 0, 0) : dark ? color(0x18, 0xFF, 0xFF, 0xFF) : color(0x12, 0, 0, 0))
            : SolidColorBrush(color(0, 0, 0, 0));
        const auto outline = SolidColorBrush(active
                                             ? (fullscreen ? color(0x44, 0xFF, 0xFF, 0xFF) : dark ? color(0x30, 0xFF, 0xFF, 0xFF) : color(0x22, 0, 0, 0))
                                             : color(0, 0, 0, 0));
        const auto foreground = SolidColorBrush(active
                                                ? (fullscreen || dark ? color(0xFF, 0xF8, 0xFA, 0xFC) : color(0xFF, 0x0F, 0x17, 0x2A))
                                                : hovered
                                                ? (fullscreen ? color(0xF5, 0xFF, 0xFF, 0xFF) : dark ? color(0xF0, 0xFF, 0xFF, 0xFF) : color(0xE6, 0x0F, 0x17, 0x2A))
                                                : (fullscreen ? color(0xD8, 0xE2, 0xE8, 0xF0) : dark ? color(0xB8, 0xE2, 0xE8, 0xF0) : color(0xB8, 0x33, 0x41, 0x55)));
        const auto divider = SolidColorBrush(fullscreen || dark ? color(0x30, 0xFF, 0xFF, 0xFF) : color(0x18, 0, 0, 0));

        m_tabHeight = active ? 38.0 : 32.0;
        m_zIndex = active ? 5 : hovered ? 2 : 1;
        m_buttonPadding = active ? Microsoft::UI::Xaml::Thickness{ 16.0, 0.0, 16.0, 0.0 }
        : Microsoft::UI::Xaml::Thickness{ 16.0, 0.0, 16.0, 2.0 };
        m_fillBrush = background;
        m_strokeBrush = outline;
        m_textBrush = foreground;
        m_dividerBrush = divider;
        Notify(L"IsActive");
        Notify(L"IsHovered");
        Notify(L"LabelFontWeight");
        Notify(L"TabHeight");
        Notify(L"ZIndex");
        Notify(L"ButtonPadding");
        Notify(L"SeparatorVisibility");
        Notify(L"FillBrush");
        Notify(L"StrokeBrush");
        Notify(L"TextBrush");
        Notify(L"DividerBrush");
    }

    event_token RemoteDisplayTabEntry::PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler)
    {
        return m_propertyChanged.add(handler);
    }

    void RemoteDisplayTabEntry::PropertyChanged(event_token const& token) noexcept
    {
        m_propertyChanged.remove(token);
    }
}
