import winrt.Microsoft.UI.Xaml.Media;
import Osmium.Core.ImmersiveWindowService;
#include "UI/Xaml/View/Windows/MainWindow.xaml.h"
#if __has_include("UI/Xaml/View/Windows/MainWindow.g.cpp")
#include "UI/Xaml/View/Windows/MainWindow.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using namespace Microsoft::UI::Xaml::Data;
    using winrt::Windows::Foundation::EventHandler;
    using winrt::Windows::Foundation::IInspectable;

    MainWindow::MainWindow()
    {
        InitializeComponent();

        try
        {
            SystemBackdrop(Media::MicaBackdrop{});
        }
        catch (...)
        {
            Root().Background(Application::Current().Resources().Lookup(box_value(L"ApplicationPageBackgroundThemeBrush")).as<Media::Brush>());
        }

        ::Osmium::Core::SetCustomTitleBar(*this, AppTitleBar());
        if (!ExtendsContentIntoTitleBar())
        {
            // The title-bar row is Auto, so collapsing its only child removes the row.
            AppTitleBar().Visibility(Visibility::Collapsed);
        }

        initialized_ = true;
        NavigateTo(L"Overview");
    }

    Visibility MainWindow::SectionVisibility(hstring const& section, hstring const& selectedSection) const noexcept
    {
        return section == selectedSection ? Visibility::Visible : Visibility::Collapsed;
    }

    winrt::Osmium::ViewModels::RemoteHomeViewModel MainWindow::OverviewViewModel()
    {
        return OverviewPage().ViewModel();
    }

    FrameworkElement MainWindow::OverviewPageRoot() { return OverviewPage(); }
    winrt::Osmium::ViewModels::RemoteConnectViewModel MainWindow::RemoteConnectViewModel() { return RemoteConnectPage().ViewModel(); }
    winrt::Osmium::ViewModels::QuickLaunchViewModel MainWindow::QuickLaunchViewModel() { return QuickLaunchPage().ViewModel(); }
    winrt::Osmium::ViewModels::AccountViewModel MainWindow::AccountPageActions() { return AccountPage().ViewModel(); }
    winrt::Osmium::ViewModels::PageActionViewModel MainWindow::SettingsPageActions() { return SettingsPage().ViewModel(); }
    winrt::Osmium::ViewModels::FileTransferViewModel MainWindow::FileTransferPageActions() { return FileTransferPage().ViewModel(); }
    winrt::Osmium::ViewModels::TouchLayoutsViewModel MainWindow::TouchLayoutsPageActions() { return TouchLayoutsPage().ViewModel(); }
    winrt::Osmium::ViewModels::PortMappingViewModel MainWindow::PortMappingViewModel() { return PortMappingPage().ViewModel(); }
    FrameworkElement MainWindow::FileTransferPageRoot() { return FileTransferPage(); }
    FrameworkElement MainWindow::TouchLayoutsPageRoot() { return TouchLayoutsPage(); }
    FrameworkElement MainWindow::AccountPageRoot() { return AccountPage(); }
    FrameworkElement MainWindow::SettingsPageRoot() { return SettingsPage(); }

    event_token MainWindow::PropertyChanged(PropertyChangedEventHandler const& handler) { return propertyChanged_.add(handler); }
    void MainWindow::PropertyChanged(event_token const& token) noexcept { propertyChanged_.remove(token); }
    event_token MainWindow::GamepadSettingsChanged(EventHandler<IInspectable> const& handler) { return gamepadSettingsChanged_.add(handler); }
    void MainWindow::GamepadSettingsChanged(event_token const& token) noexcept { gamepadSettingsChanged_.remove(token); }
    event_token MainWindow::SettingsOpened(EventHandler<IInspectable> const& handler) { return settingsOpened_.add(handler); }
    void MainWindow::SettingsOpened(event_token const& token) noexcept { settingsOpened_.remove(token); }

    void MainWindow::NavigateTo(hstring const& section)
    {
        for (auto const& items : {NavigationRoot().MenuItems(), NavigationRoot().FooterMenuItems()})
        {
            for (auto const& entry : items)
            {
                if (auto item = entry.try_as<NavigationViewItem>(); item && unbox_value_or<hstring>(item.Tag(), L"") == section)
                {
                    NavigationRoot().SelectedItem(item);
                    return;
                }
            }
        }
    }

    void MainWindow::Navigation_SelectionChanged(NavigationView const&, NavigationViewSelectionChangedEventArgs const& args)
    {
        if (!initialized_) return;
        auto item = args.SelectedItem().try_as<NavigationViewItem>();
        if (!item) return;
        auto section = unbox_value_or<hstring>(item.Tag(), L"");
        if (section.empty() || section == selectedSection_) return;

        if (section == L"Gamepad")
        {
            if (!gamepadPage_)
            {
                gamepadPage_ = winrt::Osmium::UI::Xaml::View::Pages::GamepadMapperPage{};
                gamepadPage_.ViewModel().BehaviorChanged([weak = get_weak()](auto const&, auto const&)
                {
                    if (auto self = weak.get()) self->gamepadSettingsChanged_(*self, nullptr);
                });
            }
            PageFrame().Content(gamepadPage_);
        }
        else
        {
            PageFrame().Content(nullptr);
        }

        selectedSection_ = section;
        propertyChanged_(*this, PropertyChangedEventArgs{L"SelectedSection"});
        if (section == L"Settings") settingsOpened_(*this, nullptr);
    }
}
