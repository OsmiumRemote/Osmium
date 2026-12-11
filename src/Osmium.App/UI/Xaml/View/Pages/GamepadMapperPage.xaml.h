#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Osmium.ViewModels;
#include "UI/Xaml/View/Pages/GamepadMapperPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct GamepadMapperPage : GamepadMapperPageT<GamepadMapperPage>
    {
        GamepadMapperPage();
        winrt::Osmium::ViewModels::GamepadMapperViewModel ViewModel() const { return m_viewModel; }
        void Page_Loaded(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Page_Unloaded(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void Page_ActualThemeChanged(Microsoft::UI::Xaml::FrameworkElement const&, winrt::Windows::Foundation::IInspectable const&);
        void RefreshGamepads_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void PadPart_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void ClearBinding_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void CancelBinding_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void ApplyMapping_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        winrt::fire_and_forget ResetMapping_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
    private:
        winrt::Osmium::ViewModels::GamepadMapperViewModel m_viewModel;
        bool m_resetDialogOpen{};
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct GamepadMapperPage : GamepadMapperPageT<GamepadMapperPage, implementation::GamepadMapperPage> {};
}
