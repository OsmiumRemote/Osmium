#include "XamlWorkaround.h"
#include "ViewModels/PortMappingRuleDialogViewModel.h"
#if __has_include("ViewModels/PortMappingRuleDialogViewModel.g.cpp")
#include "ViewModels/PortMappingRuleDialogViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    PortMappingRuleDialogViewModel::PortMappingRuleDialogViewModel(
        hstring const& name, hstring const& localPort, hstring const& targetAddress, hstring const& targetPort)
        : m_name(name), m_localPort(localPort), m_targetAddress(targetAddress), m_targetPort(targetPort)
    {
    }

    void PortMappingRuleDialogViewModel::Notify(wchar_t const* propertyName)
    {
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{ propertyName });
    }

    void PortMappingRuleDialogViewModel::Name(hstring const& value)
    {
        if (m_name == value) return;
        m_name = value;
        Notify(L"Name");
    }

    void PortMappingRuleDialogViewModel::LocalPort(hstring const& value)
    {
        if (m_localPort == value) return;
        m_localPort = value;
        Notify(L"LocalPort");
    }

    void PortMappingRuleDialogViewModel::TargetAddress(hstring const& value)
    {
        if (m_targetAddress == value) return;
        m_targetAddress = value;
        Notify(L"TargetAddress");
    }

    void PortMappingRuleDialogViewModel::TargetPort(hstring const& value)
    {
        if (m_targetPort == value) return;
        m_targetPort = value;
        Notify(L"TargetPort");
    }

    void PortMappingRuleDialogViewModel::ErrorText(hstring const& value)
    {
        if (m_errorText == value) return;
        const bool wasVisible = !m_errorText.empty();
        m_errorText = value;
        Notify(L"ErrorText");
        if (wasVisible != !m_errorText.empty()) Notify(L"ErrorVisibility");
    }

    Microsoft::UI::Xaml::Visibility PortMappingRuleDialogViewModel::ErrorVisibility() const noexcept
    {
        return m_errorText.empty() ? Microsoft::UI::Xaml::Visibility::Collapsed : Microsoft::UI::Xaml::Visibility::Visible;
    }

    winrt::event_token PortMappingRuleDialogViewModel::PropertyChanged(
        Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler)
    {
        return m_propertyChanged.add(handler);
    }

    void PortMappingRuleDialogViewModel::PropertyChanged(winrt::event_token const& token) noexcept
    {
        m_propertyChanged.remove(token);
    }
}
