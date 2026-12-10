#pragma once

import winrt_base;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/DeviceRenameDialogViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct DeviceRenameDialogViewModel : DeviceRenameDialogViewModelT<DeviceRenameDialogViewModel>
    {
        DeviceRenameDialogViewModel(hstring const& originalName, hstring const& customName, hstring const& hintText);

        hstring OriginalName() const { return m_originalName; }
        hstring CustomName() const { return m_customName; }
        void CustomName(hstring const& value);
        hstring HintText() const { return m_hintText; }
        hstring ErrorText() const { return m_errorText; }
        void ErrorText(hstring const& value);
        Microsoft::UI::Xaml::Visibility ErrorVisibility() const noexcept;
        winrt::event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(winrt::event_token const& token) noexcept;

    private:
        void Notify(wchar_t const* propertyName);
        hstring m_originalName, m_customName, m_hintText, m_errorText;
        winrt::event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct DeviceRenameDialogViewModel : DeviceRenameDialogViewModelT<
        DeviceRenameDialogViewModel, implementation::DeviceRenameDialogViewModel> {};
}
