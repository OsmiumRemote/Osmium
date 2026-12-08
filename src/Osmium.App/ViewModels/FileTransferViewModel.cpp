#include "ViewModels/FileTransferViewModel.h"
#if __has_include("ViewModels/FileTransferViewModel.g.cpp")
#include "ViewModels/FileTransferViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    void FileTransferViewModel::SelectedWorkspaceEntries(Entry const& value)
    {
        if (selectedWorkspaceEntries_ == value) return;
        selectedWorkspaceEntries_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SelectedWorkspaceEntries"});
    }
}
