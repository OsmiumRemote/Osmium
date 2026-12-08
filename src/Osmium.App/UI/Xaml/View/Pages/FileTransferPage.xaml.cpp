#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/FileTransferPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/FileTransferPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/FileTransferPage.g.cpp")
#include "UI/Xaml/View/Pages/FileTransferPage.g.cpp"
#endif

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    FileTransferPage::FileTransferPage()
    {
        InitializeComponent();
    }

    void FileTransferPage::CancelJob_Click(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args)
    {
        m_viewModel.RequestAction(sender, args);
    }
}
