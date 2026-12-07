#pragma once

#include "UI/Shell/MainWindow.g.h"

namespace winrt::Osmium::UI::Shell::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();
    };
}

namespace winrt::Osmium::UI::Shell::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
