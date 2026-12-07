#pragma once

#include "UI/Xaml/View/Windows/MainWindow.g.h"

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();
    };
}

namespace winrt::Osmium::UI::Xaml::View::Windows::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
