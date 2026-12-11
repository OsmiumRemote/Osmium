#include "XamlWorkaround.h"
#include "UI/Xaml/Control/TogglePasswordBox.xaml.h"
#include "UI/Xaml/View/Pages/AccountPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/AccountPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/AccountPage.g.cpp")
#include "UI/Xaml/View/Pages/AccountPage.g.cpp"
#endif

import winrt.Microsoft.UI.Xaml;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    using Microsoft::UI::Xaml::Visibility;
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;

    AccountPage::AccountPage()
    {
        InitializeComponent();
        AccountNavigation().SelectedItem(AccountNavigation().MenuItems().GetAt(0));
        m_accountStatusToolTip.Enable(accountStatus_());
    }

    Visibility AccountPage::AccountVisibility(bool signedIn) const noexcept
    {
        return signedIn ? Visibility::Visible : Visibility::Collapsed;
    }

    Visibility AccountPage::SignInVisibility(bool signedIn) const noexcept
    {
        return AccountVisibility(!signedIn);
    }

    void AccountPage::AccountNavigation_SelectionChanged(NavigationView const&, NavigationViewSelectionChangedEventArgs const& args)
    {
        const auto item = args.SelectedItem().try_as<NavigationViewItem>();
        if (!item) return;
        const auto tag = unbox_value<hstring>(item.Tag());
        ProfilePanel().Visibility(AccountVisibility(tag == L"Profile"));
        DevicesPanel().Visibility(AccountVisibility(tag == L"Devices"));
        HistoryPanel().Visibility(AccountVisibility(tag == L"History"));
        AccountScroll().ChangeView(nullptr, box_value(0.0).as<winrt::Windows::Foundation::IReference<double>>(), nullptr, true);
        if (tag == L"Devices") m_viewModel.RequestRefreshManagedDevices();
    }

    void AccountPage::ManagedDeviceAction_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto button = sender.try_as<Button>();
        const auto device = button ? button.DataContext().try_as<winrt::Osmium::ViewModels::RemoteDeviceEntry>() : nullptr;
        if (button && device && button.Tag())
            m_viewModel.RequestManagedDeviceAction(unbox_value<hstring>(button.Tag()), device);
    }

    void AccountPage::ManagedDevicePageAction_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto button = sender.try_as<Button>();
        if (!button || !button.Tag()) return;
        const auto action = unbox_value<hstring>(button.Tag());
        if (action == L"Refresh") m_viewModel.RequestRefreshManagedDevices();
        else if (action == L"Previous") m_viewModel.RequestPreviousManagedDevicePage();
        else if (action == L"Next") m_viewModel.RequestNextManagedDevicePage();
    }
}
