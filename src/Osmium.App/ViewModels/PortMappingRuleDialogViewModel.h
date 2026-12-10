#pragma once

import winrt_base;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/PortMappingRuleDialogViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct PortMappingRuleDialogViewModel : PortMappingRuleDialogViewModelT<PortMappingRuleDialogViewModel>
    {
        PortMappingRuleDialogViewModel(hstring const& name, hstring const& localPort,
                                       hstring const& targetAddress, hstring const& targetPort);

        hstring Name() const { return m_name; }
        void Name(hstring const& value);
        hstring LocalPort() const { return m_localPort; }
        void LocalPort(hstring const& value);
        hstring TargetAddress() const { return m_targetAddress; }
        void TargetAddress(hstring const& value);
        hstring TargetPort() const { return m_targetPort; }
        void TargetPort(hstring const& value);
        hstring ErrorText() const { return m_errorText; }
        void ErrorText(hstring const& value);
        Microsoft::UI::Xaml::Visibility ErrorVisibility() const noexcept;
        winrt::event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(winrt::event_token const& token) noexcept;

    private:
        void Notify(wchar_t const* propertyName);
        hstring m_name, m_localPort, m_targetAddress, m_targetPort, m_errorText;
        winrt::event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct PortMappingRuleDialogViewModel : PortMappingRuleDialogViewModelT<
        PortMappingRuleDialogViewModel, implementation::PortMappingRuleDialogViewModel> {};
}
