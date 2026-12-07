#include "UI/Shell/MainWindow.xaml.h"
#if __has_include("UI/Shell/MainWindow.g.cpp")
#include "UI/Shell/MainWindow.g.cpp"
#endif

namespace winrt::Osmium::UI::Shell::implementation
{
    MainWindow::MainWindow()
    {
        InitializeComponent();
    }
}
