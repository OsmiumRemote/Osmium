#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/FileTransferViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct FileTransferViewModel : FileTransferViewModelT<FileTransferViewModel>
    {
        using Entry = winrt::Osmium::ViewModels::ListEntry;
        using Entries = Windows::Foundation::Collections::IObservableVector<Entry>;
        using Strings = Windows::Foundation::Collections::IObservableVector<hstring>;

        FileTransferViewModel() = default;
        hstring WorkspaceRemotePath() const { return workspaceRemotePath_; }
        void WorkspaceRemotePath(hstring const& value);
        hstring WorkspaceNewFolder() const { return workspaceNewFolder_; }
        void WorkspaceNewFolder(hstring const& value);
        hstring WorkspaceUploadPath() const { return workspaceUploadPath_; }
        void WorkspaceUploadPath(hstring const& value);
        hstring WorkspaceStatus() const { return workspaceStatus_; }
        void WorkspaceStatus(hstring const& value);
        hstring FileTransferQueueStatus() const { return fileTransferQueueStatus_; }
        void FileTransferQueueStatus(hstring const& value);
        Entries WorkspaceEntries() const { return workspaceEntries_; }
        Entry SelectedWorkspaceEntries() const { return selectedWorkspaceEntries_; }
        void SelectedWorkspaceEntries(Entry const& value);
        Strings TransferQueue() const { return transferQueue_; }
        void RequestAction(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args)
        {
            actions_.RequestAction(sender, args);
        }
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler)
        {
            return actions_.ActionRequested(handler);
        }
        void ActionRequested(event_token const& token) noexcept { actions_.ActionRequested(token); }
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler) { return propertyChanged_.add(handler); }
        void PropertyChanged(event_token const& token) noexcept { propertyChanged_.remove(token); }

    private:
        hstring workspaceRemotePath_{};
        hstring workspaceNewFolder_{};
        hstring workspaceUploadPath_{};
        hstring workspaceStatus_{};
        hstring fileTransferQueueStatus_{};
        winrt::Osmium::ViewModels::PageActionViewModel actions_;
        Entries workspaceEntries_{single_threaded_observable_vector<Entry>()};
        Entry selectedWorkspaceEntries_{nullptr};
        Strings transferQueue_{single_threaded_observable_vector<hstring>()};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct FileTransferViewModel : FileTransferViewModelT<FileTransferViewModel, implementation::FileTransferViewModel> {};
}
