import winrt.Osmium.ViewModels;
import winrt.Microsoft.UI.Xaml;
#include "UI/Xaml/View/Windows/MainWindow.xaml.h"
#if __has_include("UI/Xaml/View/Windows/MainWindow.g.cpp")
#include "UI/Xaml/View/Windows/MainWindow.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using winrt::Windows::Foundation::EventHandler;
    using winrt::Windows::Foundation::IInspectable;

    MainWindow::MainWindow() { InitializeComponent(); }

    event_token MainWindow::GamepadSettingsChanged(EventHandler<IInspectable> const& handler) { return gamepadSettingsChanged_.add(handler); }
    void MainWindow::GamepadSettingsChanged(event_token const& token) noexcept { gamepadSettingsChanged_.remove(token); }

    void MainWindow::Navigation_SelectionChanged(NavigationView const&, NavigationViewSelectionChangedEventArgs const& args)
    {
        auto item = args.SelectedItem().try_as<NavigationViewItem>();
        if (!item || !PageFrame() || !OverviewPanel()) return;
        const bool gamepad = unbox_value_or<hstring>(item.Tag(), L"") == L"Gamepad";
        if (gamepad)
        {
            if (!gamepadPage_)
            {
                gamepadPage_ = winrt::Osmium::UI::Xaml::View::Pages::GamepadMapperPage{};
                gamepadPage_.ViewModel().BehaviorChanged([weak = get_weak()](auto const&, auto const&)
                {
                    if (auto self = weak.get()) self->gamepadSettingsChanged_(*self, nullptr);
                });
            }
            OverviewPanel().Visibility(Visibility::Collapsed);
            PageFrame().Visibility(Visibility::Visible);
            PageFrame().Content(gamepadPage_);
        }
        else
        {
            PageFrame().Content(nullptr);
            PageFrame().Visibility(Visibility::Collapsed);
            OverviewPanel().Visibility(Visibility::Visible);
        }
    }
}
