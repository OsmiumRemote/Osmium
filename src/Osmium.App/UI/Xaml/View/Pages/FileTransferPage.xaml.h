#pragma once

import winrt.Osmium.ViewModels;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/FileTransferPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct FileTransferPage : FileTransferPageT<FileTransferPage>
    {
        FileTransferPage();
        void CancelJob_Click(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args);
        winrt::Osmium::ViewModels::FileTransferViewModel ViewModel() const { return m_viewModel; }

    private:
        winrt::Osmium::ViewModels::FileTransferViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct FileTransferPage : FileTransferPageT<FileTransferPage, implementation::FileTransferPage> {};
}
