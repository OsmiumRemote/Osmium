#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/GamepadMapperPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/GamepadMapperPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/GamepadMapperPage.g.cpp")
#include "UI/Xaml/View/Pages/GamepadMapperPage.g.cpp"
#endif

import winrt.Microsoft.UI.Xaml.Controls;
import Osmium.Core.LocalizationService;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using winrt::Windows::Foundation::IInspectable;
    using ::Osmium::Core::LocalizationService;

    GamepadMapperPage::GamepadMapperPage() { InitializeComponent(); }
    void GamepadMapperPage::Page_Loaded(IInspectable const&, RoutedEventArgs const&)
    {
        viewModel_.SetDarkTheme(ActualTheme() == ElementTheme::Dark);
        viewModel_.Activate();
    }
    void GamepadMapperPage::Page_Unloaded(IInspectable const&, RoutedEventArgs const&) { viewModel_.Deactivate(); }
    void GamepadMapperPage::Page_ActualThemeChanged(FrameworkElement const&, IInspectable const&) { viewModel_.SetDarkTheme(ActualTheme() == ElementTheme::Dark); }
    void GamepadMapperPage::RefreshGamepads_Click(IInspectable const&, RoutedEventArgs const&) { viewModel_.RefreshGamepads(); }
    void GamepadMapperPage::PadPart_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (auto button = sender.try_as<Button>()) viewModel_.BeginBinding(unbox_value<hstring>(button.Tag()));
    }
    void GamepadMapperPage::ClearBinding_Click(IInspectable const&, RoutedEventArgs const&) { viewModel_.ClearBinding(); }
    void GamepadMapperPage::CancelBinding_Click(IInspectable const&, RoutedEventArgs const&) { viewModel_.CancelBinding(); }
    void GamepadMapperPage::ApplyMapping_Click(IInspectable const&, RoutedEventArgs const&) { viewModel_.ApplyMapping(); }
    fire_and_forget GamepadMapperPage::ResetMapping_Click(IInspectable const&, RoutedEventArgs const&)
    {
        auto lifetime = get_strong();
        if (!viewModel_.ResetMapping() || resetDialogOpen_ || !XamlRoot()) co_return;
        resetDialogOpen_ = true;
        try
        {
            auto dialog = Resources().Lookup(box_value(L"ResetMappingDialog")).as<ContentDialog>();
            dialog.XamlRoot(XamlRoot());
            dialog.RequestedTheme(ActualTheme());
            dialog.Title(box_value(hstring(LocalizationService::GetString(L"Gamepad_ResetDialogTitle"))));
            dialog.CloseButtonText(hstring(LocalizationService::GetString(L"Assist_OkBtn")));
            dialog.Content().as<TextBlock>().Text(hstring(LocalizationService::GetString(L"Gamepad_ResetOk")));
            co_await dialog.ShowAsync();
        }
        catch (...) {}
        resetDialogOpen_ = false;
    }
}
