#include "XamlWorkaround.h"
#include "UI/Xaml/Control/AccountDevicesPane.xaml.h"
#include "UI/Xaml/Control/AccountDevicesPane.xaml.g.hpp"
#if __has_include("UI/Xaml/Control/AccountDevicesPane.g.cpp")
#include "UI/Xaml/Control/AccountDevicesPane.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::Control::implementation
{
    AccountDevicesPane::AccountDevicesPane()
    {
        InitializeComponent();
    }

    Microsoft::UI::Xaml::DependencyProperty AccountDevicesPane::ViewModelProperty()
    {
        static const auto property = Microsoft::UI::Xaml::DependencyProperty::Register(L"ViewModel",
            winrt::xaml_typename<winrt::Osmium::ViewModels::RemoteConnectViewModel>(),
            winrt::xaml_typename<winrt::Osmium::UI::Xaml::Control::AccountDevicesPane>(), nullptr);
        return property;
    }

    winrt::Osmium::ViewModels::RemoteConnectViewModel AccountDevicesPane::ViewModel() const
    {
        return GetValue(ViewModelProperty()).try_as<winrt::Osmium::ViewModels::RemoteConnectViewModel>();
    }

    void AccountDevicesPane::ViewModel(winrt::Osmium::ViewModels::RemoteConnectViewModel const& value)
    {
        SetValue(ViewModelProperty(), value);
    }

    Microsoft::UI::Xaml::Visibility AccountDevicesPane::SelectionVisibility(bool hasSelection) const noexcept
    {
        using Microsoft::UI::Xaml::Visibility;
        return hasSelection ? Visibility::Visible : Visibility::Collapsed;
    }
}
