#pragma once

import winrt.Osmium.ViewModels;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/FileTransferPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct FileTransferPage : FileTransferPageT<FileTransferPage>
    {
        FileTransferPage();
        winrt::Osmium::ViewModels::UiLocalization Localization() const
        {
            return winrt::Osmium::ViewModels::UiLocalization::Current();
        }
        winrt::Osmium::ViewModels::FileTransferViewModel ViewModel() const { return m_viewModel; }

    private:
        winrt::Osmium::ViewModels::FileTransferViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct FileTransferPage : FileTransferPageT<FileTransferPage, implementation::FileTransferPage> {};
}
