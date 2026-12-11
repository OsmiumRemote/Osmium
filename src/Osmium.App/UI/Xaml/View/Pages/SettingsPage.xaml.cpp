#include "XamlWorkaround.h"
#include "UI/Xaml/Control/TogglePasswordBox.xaml.h"
#include "UI/Xaml/View/Pages/SettingsPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/SettingsPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/SettingsPage.g.cpp")
#include "UI/Xaml/View/Pages/SettingsPage.g.cpp"
#endif

import std;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;

    SettingsPage::SettingsPage()
    {
        InitializeComponent();
        SettingsNavigation().SelectedItem(SettingsNavigation().MenuItems().GetAt(0));
        m_updateStatusToolTip.Enable(updateStatus_());
        m_logStatusToolTip.Enable(logStatus_());
        m_wakeResultToolTip.Enable(wakeResult_());
    }

    void SettingsPage::SettingsNavigation_SelectionChanged(NavigationView const&, NavigationViewSelectionChangedEventArgs const& args)
    {
        const auto item = args.SelectedItem().try_as<NavigationViewItem>();
        if (!item) return;
        const auto tag = unbox_value<hstring>(item.Tag());
        const std::array panels{
            std::pair{ L"General", GeneralPanel() },
            std::pair{ L"CaptureSecurity", CaptureSecurityPanel() },
            std::pair{ L"RemotePower", RemotePowerPanel() },
            std::pair{ L"Video", VideoPanel() },
            std::pair{ L"Network", NetworkPanel() },
            std::pair{ L"Devices", DevicesPanel() },
            std::pair{ L"Advanced", AdvancedPanel() },
            std::pair{ L"About", AboutPanel() },
        };
        for (auto const& [section, panel] : panels)
            panel.Visibility(tag == section ? Visibility::Visible : Visibility::Collapsed);
        SettingsScroll().ChangeView(nullptr, box_value(0.0).as<winrt::Windows::Foundation::IReference<double>>(), nullptr, true);
    }

    void SettingsPage::LanguagePreference_SelectionChanged(
        winrt::Windows::Foundation::IInspectable const& sender, SelectionChangedEventArgs const&)
    {
        const auto combo = sender.try_as<ComboBox>();
        if (!combo) return;
        m_viewModel.LanguageIndex(combo.SelectedIndex());
        // The app ignores the initial binding pass; subsequent user selections persist `auto` or an explicit locale.
        m_viewModel.RequestNamedAction(L"SaveLanguagePreference");
    }

    void SettingsPage::ThemePreference_SelectionChanged(
        winrt::Windows::Foundation::IInspectable const& sender, SelectionChangedEventArgs const&)
    {
        const auto combo = sender.try_as<ComboBox>();
        if (!combo) return;
        m_viewModel.ThemeIndex(combo.SelectedIndex());
        // Theme changes apply immediately so the page and every tracked window remain visually consistent.
        m_viewModel.RequestNamedAction(L"SaveThemePreference");
    }
}
