#include "XamlWorkaround.h"
#include "ViewModels/DeviceRenameDialogViewModel.h"
#if __has_include("ViewModels/DeviceRenameDialogViewModel.g.cpp")
#include "ViewModels/DeviceRenameDialogViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    DeviceRenameDialogViewModel::DeviceRenameDialogViewModel(
        hstring const& originalName, hstring const& customName, hstring const& hintText)
        : m_originalName(originalName), m_customName(customName), m_hintText(hintText)
    {
    }

    void DeviceRenameDialogViewModel::Notify(wchar_t const* propertyName)
    {
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{ propertyName });
    }

    void DeviceRenameDialogViewModel::CustomName(hstring const& value)
    {
        if (m_customName == value) return;
        m_customName = value;
        Notify(L"CustomName");
    }

    void DeviceRenameDialogViewModel::ErrorText(hstring const& value)
    {
        if (m_errorText == value) return;
        const bool wasVisible = !m_errorText.empty();
        m_errorText = value;
        Notify(L"ErrorText");
        if (wasVisible != !m_errorText.empty()) Notify(L"ErrorVisibility");
    }

    Microsoft::UI::Xaml::Visibility DeviceRenameDialogViewModel::ErrorVisibility() const noexcept
    {
        // Derive visibility from the error payload so the XAML form cannot show an empty validation row.
        return m_errorText.empty() ? Microsoft::UI::Xaml::Visibility::Collapsed : Microsoft::UI::Xaml::Visibility::Visible;
    }

    winrt::event_token DeviceRenameDialogViewModel::PropertyChanged(
        Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler)
    {
        return m_propertyChanged.add(handler);
    }

    void DeviceRenameDialogViewModel::PropertyChanged(winrt::event_token const& token) noexcept
    {
        m_propertyChanged.remove(token);
    }
}
