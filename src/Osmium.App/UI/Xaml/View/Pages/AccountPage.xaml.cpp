#include "XamlWorkaround.h"
#include "UI/Xaml/Control/TogglePasswordBox.xaml.h"
#include "UI/Xaml/View/Pages/AccountPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/AccountPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/AccountPage.g.cpp")
#include "UI/Xaml/View/Pages/AccountPage.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    using Microsoft::UI::Xaml::Visibility;
    using namespace Microsoft::UI::Xaml::Controls;

    AccountPage::AccountPage()
    {
        InitializeComponent();
        AccountNavigation().SelectedItem(AccountNavigation().MenuItems().GetAt(0));
        m_accountStatusToolTip.Enable(accountStatus_());
    }

    void AccountPage::SetDeviceListModel(winrt::Osmium::ViewModels::RemoteConnectViewModel const& model)
    {
        DevicesPanel().ViewModel(model);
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
    }
}
