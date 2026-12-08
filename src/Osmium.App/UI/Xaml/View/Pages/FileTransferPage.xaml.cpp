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

    void FileTransferPage::LocalCommand_Click(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        if (auto button = sender.try_as<Microsoft::UI::Xaml::Controls::AppBarButton>())
            m_viewModel.RequestNamedAction(unbox_value_or<hstring>(button.Tag(), L""));
    }

    void FileTransferPage::LocalFiles_SelectionChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&)
    {
        if (!LocalFiles()) return;
        std::vector<hstring> names;
        for (auto const& item : LocalFiles().SelectedItems())
            if (auto row = item.try_as<winrt::Osmium::ViewModels::FileTransferEntryRow>()) names.push_back(row.Name());
        m_viewModel.SelectedLocalNames().ReplaceAll(names);
    }

    void FileTransferPage::RemoteFiles_SelectionChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&)
    {
        if (!RemoteFiles()) return;
        std::vector<hstring> names;
        winrt::Osmium::ViewModels::FileTransferEntryRow selected{nullptr};
        for (auto const& item : RemoteFiles().SelectedItems())
            if (auto row = item.try_as<winrt::Osmium::ViewModels::FileTransferEntryRow>())
            {
                names.push_back(row.Name());
                selected = row;
            }
        m_viewModel.SelectedRemoteNames().ReplaceAll(names);
        m_viewModel.SelectedWorkspaceEntries(names.size() == 1 ? selected : nullptr);
    }

    void FileTransferPage::LocalFiles_DoubleTapped(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::DoubleTappedRoutedEventArgs const&)
    {
        if (m_viewModel.CanOpenLocal()) m_viewModel.RequestNamedAction(L"OpenLocalWorkspaceSelection");
    }

    void FileTransferPage::RemoteFiles_DoubleTapped(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Input::DoubleTappedRoutedEventArgs const&)
    {
        const auto selected = m_viewModel.SelectedWorkspaceEntries();
        if (selected && selected.IsDirectory() && m_viewModel.CanOpenSelection()) m_viewModel.RequestNamedAction(L"OpenWorkspaceSelection");
    }

    void FileTransferPage::BrowserPanes_SizeChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::SizeChangedEventArgs const&)
    {
        UpdateBrowserLayout();
    }

    void FileTransferPage::BrowserTabs_SelectionChanged(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&)
    {
        UpdateBrowserLayout();
    }

    void FileTransferPage::UpdateBrowserLayout()
    {
        using namespace Microsoft::UI::Xaml;
        using Microsoft::UI::Xaml::Controls::Grid;
        if (!BrowserPanes() || !BrowserTabs() || !LocalPane() || !RemotePane() || !RemotePaneColumn() || BrowserPanes().ActualWidth() <= 0) return;
        const bool compact = BrowserPanes().ActualWidth() < 620;
        const bool remote = BrowserTabs().SelectedIndex() == 1;
        BrowserTabs().Visibility(compact ? Visibility::Visible : Visibility::Collapsed);
        RemotePaneColumn().Width({compact ? 0.0 : 1.0, compact ? GridUnitType::Pixel : GridUnitType::Star});
        Grid::SetColumn(RemotePane(), compact ? 0 : 1);
        LocalPane().Visibility(compact && remote ? Visibility::Collapsed : Visibility::Visible);
        RemotePane().Visibility(compact && !remote ? Visibility::Collapsed : Visibility::Visible);
    }

    void FileTransferPage::CancelJob_Click(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args)
    {
        m_viewModel.RequestAction(sender, args);
    }
}
