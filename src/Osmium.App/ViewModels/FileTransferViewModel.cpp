#include "XamlWorkaround.h"
#include "ViewModels/FileTransferViewModel.h"
#if __has_include("ViewModels/FileTransferViewModel.g.cpp")
#include "ViewModels/FileTransferViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    void FileTransferViewModel::WorkspaceRemotePath(hstring const& value)
    {
        if (workspaceRemotePath_ == value) return;
        workspaceRemotePath_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"WorkspaceRemotePath"});
    }

    void FileTransferViewModel::WorkspaceNewFolder(hstring const& value)
    {
        if (workspaceNewFolder_ == value) return;
        workspaceNewFolder_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"WorkspaceNewFolder"});
    }

    void FileTransferViewModel::WorkspaceUploadPath(hstring const& value)
    {
        if (workspaceUploadPath_ == value) return;
        workspaceUploadPath_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"WorkspaceUploadPath"});
    }

    void FileTransferViewModel::WorkspaceStatus(hstring const& value)
    {
        if (workspaceStatus_ == value) return;
        workspaceStatus_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"WorkspaceStatus"});
    }

    void FileTransferViewModel::FileTransferQueueStatus(hstring const& value)
    {
        if (fileTransferQueueStatus_ == value) return;
        fileTransferQueueStatus_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"FileTransferQueueStatus"});
    }

    void FileTransferViewModel::SelectedWorkspaceEntries(Entry const& value)
    {
        if (selectedWorkspaceEntries_ == value) return;
        selectedWorkspaceEntries_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SelectedWorkspaceEntries"});
    }
}
