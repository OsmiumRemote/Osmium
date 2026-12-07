#pragma once

import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/View/Pages/FileTransferPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct FileTransferPage : FileTransferPageT<FileTransferPage>
    {
        FileTransferPage();
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct FileTransferPage : FileTransferPageT<FileTransferPage, implementation::FileTransferPage> {};
}
