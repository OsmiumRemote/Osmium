#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/FileTransferPage.xaml.h"
#if __has_include("UI/Xaml/View/Pages/FileTransferPage.g.cpp")
#include "UI/Xaml/View/Pages/FileTransferPage.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    FileTransferPage::FileTransferPage()
    {
        InitializeComponent();
    }
}
