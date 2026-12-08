#pragma once

import winrt.Osmium.ViewModels;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Input;
#include "UI/Xaml/View/Pages/FileTransferPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct FileTransferPage : FileTransferPageT<FileTransferPage>
    {
        FileTransferPage();
        void LocalCommand_Click(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void LocalFiles_SelectionChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void RemoteFiles_SelectionChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void LocalFiles_DoubleTapped(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::DoubleTappedRoutedEventArgs const&);
        void RemoteFiles_DoubleTapped(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::DoubleTappedRoutedEventArgs const&);
        void LocalFiles_KeyDown(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
        void RemoteFiles_KeyDown(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
        void RemotePane_DragOver(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::DragEventArgs const&);
        void RemotePane_DragLeave(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::DragEventArgs const&);
        winrt::fire_and_forget RemotePane_Drop(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::DragEventArgs args);
        void BrowserPanes_SizeChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::SizeChangedEventArgs const&);
        void BrowserTabs_SelectionChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void CancelJob_Click(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args);
        winrt::Osmium::ViewModels::FileTransferViewModel ViewModel() const { return m_viewModel; }

    private:
        void UpdateBrowserLayout();
        winrt::Osmium::ViewModels::FileTransferViewModel m_viewModel;
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct FileTransferPage : FileTransferPageT<FileTransferPage, implementation::FileTransferPage> {};
}
