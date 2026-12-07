#include "UI/Xaml/View/Windows/MainWindow.xaml.h"
#if __has_include("UI/Xaml/View/Windows/MainWindow.g.cpp")
#include "UI/Xaml/View/Windows/MainWindow.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    MainWindow::MainWindow()
    {
        InitializeComponent();
    }
}
