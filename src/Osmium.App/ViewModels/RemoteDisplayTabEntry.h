#pragma once

import std;
import winrt_base;
import winrt.Microsoft.UI.Text;
import winrt.Windows.UI.Text;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
import winrt.Microsoft.UI.Xaml.Media;
#include "ViewModels/RemoteDisplayTabEntry.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct RemoteDisplayTabEntry : RemoteDisplayTabEntryT<RemoteDisplayTabEntry>
    {
        RemoteDisplayTabEntry(std::int32_t index, hstring const& label, hstring const& tooltip, double labelMaxWidth)
            : m_index(index), m_label(label), m_tooltip(tooltip), m_labelMaxWidth(labelMaxWidth)
        {
        }

        std::int32_t Index() const noexcept
        {
            return m_index;
        }
        hstring Label() const
        {
            return m_label;
        }
        hstring Tooltip() const
        {
            return m_tooltip;
        }
        // Match the legacy title strip: wider labels when only one remote display is present.
        double LabelMaxWidth() const noexcept
        {
            return m_labelMaxWidth;
        }
        // The XAML template binds the active typography instead of styling the generated TextBlock in code-behind.
        Windows::UI::Text::FontWeight LabelFontWeight() const
        {
            return m_active ? Microsoft::UI::Text::FontWeights::SemiBold() : Microsoft::UI::Text::FontWeights::Normal();
        }
        bool IsActive() const noexcept
        {
            return m_active;
        }
        bool IsHovered() const noexcept
        {
            return m_hovered;
        }
        double TabHeight() const noexcept
        {
            return m_tabHeight;
        }
        std::int32_t ZIndex() const noexcept
        {
            return m_zIndex;
        }
        Microsoft::UI::Xaml::Thickness ButtonPadding() const noexcept
        {
            return m_buttonPadding;
        }
        Microsoft::UI::Xaml::Visibility SeparatorVisibility() const noexcept
        {
            return m_showSeparator ? Microsoft::UI::Xaml::Visibility::Visible : Microsoft::UI::Xaml::Visibility::Collapsed;
        }
        Microsoft::UI::Xaml::Media::Brush FillBrush() const
        {
            return m_fillBrush;
        }
        Microsoft::UI::Xaml::Media::Brush StrokeBrush() const
        {
            return m_strokeBrush;
        }
        Microsoft::UI::Xaml::Media::Brush TextBrush() const
        {
            return m_textBrush;
        }
        Microsoft::UI::Xaml::Media::Brush DividerBrush() const
        {
            return m_dividerBrush;
        }
        void SetVisualState(bool active, bool hovered, bool dark, bool fullscreen, bool showSeparator);

        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void Notify(hstring const& name);
        std::int32_t m_index{};
        hstring m_label, m_tooltip;
        double m_labelMaxWidth{};
        bool m_active{}, m_hovered{}, m_dark{}, m_fullscreen{}, m_showSeparator{}, m_visualStateInitialized{};
        double m_tabHeight{ 32.0 };
        std::int32_t m_zIndex{};
        Microsoft::UI::Xaml::Thickness m_buttonPadding{ 16.0, 0.0, 16.0, 2.0 };
        Microsoft::UI::Xaml::Media::Brush m_fillBrush{ nullptr };
        Microsoft::UI::Xaml::Media::Brush m_strokeBrush{ nullptr };
        Microsoft::UI::Xaml::Media::Brush m_textBrush{ nullptr };
        Microsoft::UI::Xaml::Media::Brush m_dividerBrush{ nullptr };
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteDisplayTabEntry : RemoteDisplayTabEntryT<RemoteDisplayTabEntry, implementation::RemoteDisplayTabEntry>
    {
    };
}
