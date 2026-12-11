#pragma once

import std;
import winrt_base;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/SessionVirtualDisplayDialogViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct SessionVirtualDisplayDialogViewModel : SessionVirtualDisplayDialogViewModelT<SessionVirtualDisplayDialogViewModel>
    {
        SessionVirtualDisplayDialogViewModel(std::int32_t width, std::int32_t height,
                                             std::int32_t refreshRate, bool showAdjustmentHint) noexcept;

        double Width() const noexcept { return m_width; }
        void Width(double value);
        double Height() const noexcept { return m_height; }
        void Height(double value);
        double RefreshRate() const noexcept { return m_refreshRate; }
        void RefreshRate(double value);
        bool ShowValidationError() const noexcept { return m_showValidationError; }
        void ShowValidationError(bool value);
        bool IsValid() const noexcept;
        Microsoft::UI::Xaml::Visibility AdjustmentHintVisibility() const noexcept;
        winrt::event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(winrt::event_token const& token) noexcept;

    private:
        void Notify(wchar_t const* propertyName);
        double m_width{}, m_height{}, m_refreshRate{};
        bool m_showAdjustmentHint{}, m_showValidationError{};
        winrt::event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct SessionVirtualDisplayDialogViewModel : SessionVirtualDisplayDialogViewModelT<
        SessionVirtualDisplayDialogViewModel, implementation::SessionVirtualDisplayDialogViewModel> {};
}
