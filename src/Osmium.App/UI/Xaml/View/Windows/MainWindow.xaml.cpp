#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/MainWindow.xaml.h"
#include "Generated Files/UI/Xaml/View/Windows/MainWindow.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Windows/MainWindow.g.cpp")
#include "UI/Xaml/View/Windows/MainWindow.g.cpp"
#endif

import winrt.Microsoft.UI.Xaml.Media;
import winrt.Microsoft.UI.Windowing;
import winrt.Microsoft.UI;
import winrtplus.Microsoft.UI.Interop;
import Osmium.Core.ImmersiveWindowService;
import Osmium.Core.LocalizationService;
import Osmium.UI.Shell.PopupCornerHelper;

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    using namespace winrt;
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using namespace Microsoft::UI::Xaml::Data;
    using winrt::Windows::Foundation::EventHandler;
    using winrt::Windows::Foundation::IInspectable;

    MainWindow::MainWindow()
    {
        InitializeComponent();

        try
        {
            SystemBackdrop(Media::MicaBackdrop{});
        }
        catch (...)
        {
            Root().Background(Application::Current().Resources().Lookup(box_value(L"ApplicationPageBackgroundThemeBrush")).as<Media::Brush>());
        }

        ::Osmium::Core::SetCustomTitleBar(*this, AppTitleBar());
        if (!ExtendsContentIntoTitleBar())
        {
            // The title-bar row is Auto, so collapsing its only child removes the row.
            AppTitleBar().Visibility(Visibility::Collapsed);
        }

        initialized_ = true;
        NavigateTo(L"Overview");
    }

    winrt::Windows::Foundation::IAsyncOperation<ContentDialog> MainWindow::PrepareDialogAsync(hstring key, hstring message)
    {
        auto root = Root();
        auto xamlRoot = root.XamlRoot();
        const winrt::apartment_context uiThread;
        for (int attempt = 0; !xamlRoot && attempt < 15; ++attempt)
        {
            co_await winrt::resume_after(std::chrono::milliseconds(30));
            co_await uiThread;
            xamlRoot = root.XamlRoot();
        }
        if (!xamlRoot) co_return nullptr;

        auto dialog = root.Resources().Lookup(box_value(key)).as<ContentDialog>();
        dialog.Content().as<TextBlock>().Text(message);
        dialog.XamlRoot(xamlRoot);
        co_return dialog;
    }

    winrt::Windows::Foundation::IAsyncOperation<bool> MainWindow::ShowAnnouncementAsync(hstring title, hstring message, bool important)
    {
        auto lifetime = get_strong();
        if (!AppWindow().IsVisible())
        {
            AppWindow().Show();
            Activate();
        }
        auto dialog = co_await PrepareDialogAsync(L"announcementDialog", std::move(message));
        if (!dialog) co_return false;
        dialog.Title(box_value(title));
        dialog.DefaultButton(important ? ContentDialogButton::Close : ContentDialogButton::None);
        co_await dialog.ShowAsync();
        co_return true;
    }

    winrt::Windows::Foundation::IAsyncOperation<bool> MainWindow::ConfirmRemoteSessionAsync(hstring const& message)
    {
        auto lifetime = get_strong();
        AppWindow().Show();
        Activate();
        auto dialog = co_await PrepareDialogAsync(L"approvalDialog", message);
        if (!dialog) co_return false;
        co_return co_await dialog.ShowAsync() == ContentDialogResult::Primary;
    }

    winrt::Windows::Foundation::IAsyncOperation<bool> MainWindow::ConfirmPortMappingAsync(hstring const& message)
    {
        auto lifetime = get_strong();
        AppWindow().Show();
        Activate();
        auto dialog = co_await PrepareDialogAsync(L"portMappingApprovalDialog", message);
        if (!dialog) co_return false;
        co_return co_await dialog.ShowAsync() == ContentDialogResult::Primary;
    }

    winrt::Windows::Foundation::IAsyncAction MainWindow::ShowErrorAsync(hstring const& message)
    {
        auto lifetime = get_strong();
        auto dialog = co_await PrepareDialogAsync(L"errorDialog", message);
        if (dialog) co_await dialog.ShowAsync();
    }

    void MainWindow::ApplyTheme(ElementTheme theme)
    {
        Root().RequestedTheme(theme);
    }

    void MainWindow::InitializeChrome()
    {
        if (chromeInitialized_) return;
        chromeInitialized_ = true;
        UpdateChrome();
        ::Osmium::UI::Shell::AttachPopupCornerBehavior(*this);
        Root().ActualThemeChanged([weak = get_weak()](auto const&, auto const&)
                                  {
                                      if (auto self = weak.get()) self->UpdateChrome();
                                  });
    }

    void MainWindow::UpdateChrome()
    {
        const auto handle = winrt::Microsoft::UI::GetWindowFromWindowId(AppWindow().Id());
        const auto dark = Root().ActualTheme() == ElementTheme::Dark;
        ::Osmium::Core::InstallImmersiveWindowMessageBridge(reinterpret_cast<void*>(handle), dark);
        ::Osmium::Core::ApplyImmersiveWindowFrame(reinterpret_cast<void*>(handle), dark);
        ::Osmium::Core::SyncContentBridges(reinterpret_cast<void*>(handle));
    }

    void MainWindow::Root_PointerPressed(IInspectable const&, Input::PointerRoutedEventArgs const&)
    {
        userInteraction_(*this, nullptr);
    }

    event_token MainWindow::UserInteraction(EventHandler<IInspectable> const& handler)
    {
        return userInteraction_.add(handler);
    }
    void MainWindow::UserInteraction(event_token const& token) noexcept
    {
        userInteraction_.remove(token);
    }

    Visibility MainWindow::SectionVisibility(hstring const& section, hstring const& selectedSection) const noexcept
    {
        return section == selectedSection ? Visibility::Visible : Visibility::Collapsed;
    }

    winrt::Osmium::ViewModels::RemoteHomeViewModel MainWindow::OverviewViewModel()
    {
        return OverviewPage().ViewModel();
    }

    winrt::Osmium::ViewModels::RemoteConnectViewModel MainWindow::RemoteConnectViewModel()
    {
        return RemoteConnectPage().ViewModel();
    }
    winrt::Osmium::ViewModels::QuickLaunchViewModel MainWindow::QuickLaunchViewModel()
    {
        return QuickLaunchPage().ViewModel();
    }
    winrt::Osmium::ViewModels::AccountViewModel MainWindow::AccountViewModel()
    {
        return AccountPage().ViewModel();
    }
    winrt::Osmium::ViewModels::SettingsViewModel MainWindow::SettingsViewModel()
    {
        return SettingsPage().ViewModel();
    }
    winrt::Osmium::ViewModels::FileTransferViewModel MainWindow::FileTransferViewModel()
    {
        return FileTransferPage().ViewModel();
    }
    winrt::Osmium::ViewModels::TouchLayoutsViewModel MainWindow::TouchLayoutsViewModel()
    {
        return TouchLayoutsPage().ViewModel();
    }
    winrt::Osmium::ViewModels::PortMappingViewModel MainWindow::PortMappingViewModel()
    {
        return PortMappingPage().ViewModel();
    }

    event_token MainWindow::PropertyChanged(PropertyChangedEventHandler const& handler)
    {
        return propertyChanged_.add(handler);
    }
    void MainWindow::PropertyChanged(event_token const& token) noexcept
    {
        propertyChanged_.remove(token);
    }
    event_token MainWindow::GamepadSettingsChanged(EventHandler<IInspectable> const& handler)
    {
        return gamepadSettingsChanged_.add(handler);
    }
    void MainWindow::GamepadSettingsChanged(event_token const& token) noexcept
    {
        gamepadSettingsChanged_.remove(token);
    }
    event_token MainWindow::SettingsOpened(EventHandler<IInspectable> const& handler)
    {
        return settingsOpened_.add(handler);
    }
    void MainWindow::SettingsOpened(event_token const& token) noexcept
    {
        settingsOpened_.remove(token);
    }

    void MainWindow::RefreshNavigationLabels()
    {
        using ::Osmium::Core::LocalizationService;
        for (auto const& items : { NavigationRoot().MenuItems(), NavigationRoot().FooterMenuItems() })
        {
            for (auto const& entry : items)
            {
                const auto item = entry.try_as<NavigationViewItem>();
                if (!item) continue;
                const auto tag = unbox_value_or<hstring>(item.Tag(), L"");
                wchar_t const* key = nullptr;
                if (tag == L"Overview") key = L"Nav_SectionThisDevice";
                else if (tag == L"RemoteConnect") key = L"Nav_ConnectWorkspace";
                else if (tag == L"QuickLaunch") key = L"Nav_QuickLaunch";
                else if (tag == L"PortMapping") key = L"Nav_PortMapping";
                else if (tag == L"FileTransfer") key = L"FileTransfer_Title";
                else if (tag == L"TouchLayouts") key = L"Nav_TouchLayouts";
                else if (tag == L"Gamepad") key = L"Nav_GamepadMapper";
                else if (tag == L"Account") key = L"Nav_Account";
                else if (tag == L"Settings") key = L"Nav_Settings";
                if (key) item.Content(box_value(hstring(LocalizationService::GetString(key))));
            }
        }
    }

    void MainWindow::NavigateTo(hstring const& section)
    {
        for (auto const& items : { NavigationRoot().MenuItems(), NavigationRoot().FooterMenuItems() })
        {
            for (auto const& entry : items)
            {
                if (auto item = entry.try_as<NavigationViewItem>(); item && unbox_value_or<hstring>(item.Tag(), L"") == section)
                {
                    if (item.Visibility() == Visibility::Visible)
                    {
                        NavigationRoot().SelectedItem(item);
                    }
                    else
                    {
                        NavigationRoot().SelectedItem(nullptr);
                        ApplySelection(section);
                    }
                    return;
                }
            }
        }
    }

    void MainWindow::ApplySidebarVisibility(bool showLocalDevice, Windows::Foundation::Collections::IVectorView<hstring> const& visibleDeviceIds)
    {
        const std::set<hstring> visible(visibleDeviceIds.begin(), visibleDeviceIds.end());
        for (auto const& [id, item] : peerItems_)
            item.Visibility(visible.contains(id) ? Visibility::Visible : Visibility::Collapsed);

        const bool showLocal = showLocalDevice || visible.empty();
        for (auto const& entry : NavigationRoot().MenuItems())
        {
            if (auto item = entry.try_as<NavigationViewItem>(); item && unbox_value_or<hstring>(item.Tag(), L"") == L"Overview")
            {
                item.Visibility(showLocal ? Visibility::Visible : Visibility::Collapsed);
                break;
            }
        }
        if (auto selected = NavigationRoot().SelectedItem().try_as<NavigationViewItem>(); selected && selected.Visibility() == Visibility::Collapsed)
            NavigationRoot().SelectedItem(nullptr);
    }

    winrt::Osmium::UI::Xaml::View::Pages::PeerDevicePage MainWindow::PeerDetails()
    {
        return PeerDetailsPage();
    }

    event_token MainWindow::PeerDeviceSelected(EventHandler<IInspectable> const& handler)
    {
        return peerDeviceSelected_.add(handler);
    }

    void MainWindow::PeerDeviceSelected(event_token const& token) noexcept
    {
        peerDeviceSelected_.remove(token);
    }

    void MainWindow::UpdatePeerNavigation(Windows::Foundation::Collections::IVectorView<winrt::Osmium::ViewModels::RemoteDeviceEntry> const& devices, hstring const& localDeviceId)
    {
        auto items = NavigationRoot().MenuItems();
        std::set<hstring> ids;
        for (auto const& device : devices)
        {
            if (!device || device.DeviceId().empty() || device.DeviceId() == localDeviceId) continue;
            const auto id = device.DeviceId();
            if (!ids.insert(id).second) continue;
            auto it = peerItems_.find(id);
            if (it == peerItems_.end())
            {
                NavigationViewItem item;
                item.Tag(box_value(hstring(L"PeerDevice:") + id));
                item.Icon(SymbolIcon{Symbol::Contact});
                item.Content(box_value(device.Name()));
                item.Opacity(device.Online() ? 1.0 : 0.55);
                items.InsertAt(static_cast<uint32_t>(peerItems_.size() + 1), item);
                peerItems_.emplace(id, item);
            }
            else
            {
                it->second.Content(box_value(device.Name()));
                it->second.Opacity(device.Online() ? 1.0 : 0.55);
            }
        }
        for (auto it = peerItems_.begin(); it != peerItems_.end();)
        {
            if (ids.contains(it->first)) { ++it; continue; }
            if (selectedPeerDeviceId_ == it->first) NavigateTo(L"Overview");
            uint32_t index{};
            if (items.IndexOf(it->second, index)) items.RemoveAt(index);
            it = peerItems_.erase(it);
        }
    }

    void MainWindow::Navigation_SelectionChanged(NavigationView const&, NavigationViewSelectionChangedEventArgs const& args)
    {
        if (!initialized_) return;
        auto item = args.SelectedItem().try_as<NavigationViewItem>();
        if (!item) return;
        ApplySelection(unbox_value_or<hstring>(item.Tag(), L""));
    }

    void MainWindow::ApplySelection(hstring const& tag)
    {
        auto section = tag;
        if (section.empty()) return;
        constexpr std::wstring_view peerPrefix = L"PeerDevice:";
        const bool peer = std::wstring_view(section).starts_with(peerPrefix);
        const auto peerId = peer ? hstring(std::wstring_view(section).substr(peerPrefix.size())) : hstring{};
        if (peer) section = L"PeerDevice";
        if (section == selectedSection_ && peerId == selectedPeerDeviceId_) return;
        selectedPeerDeviceId_ = peerId;

        if (section == L"Gamepad")
        {
            if (!gamepadPage_)
            {
                gamepadPage_ = winrt::Osmium::UI::Xaml::View::Pages::GamepadMapperPage{};
                gamepadPage_.ViewModel().BehaviorChanged([weak = get_weak()](auto const&, auto const&)
                                                         {
                                                             if (auto self = weak.get()) self->gamepadSettingsChanged_(*self, nullptr);
                                                         });
            }
            PageFrame().Content(gamepadPage_);
        }
        else
        {
            PageFrame().Content(nullptr);
        }

        selectedSection_ = section;
        propertyChanged_(*this, PropertyChangedEventArgs{ L"SelectedSection" });
        if (peer) peerDeviceSelected_(*this, box_value(peerId));
        if (section == L"Settings") settingsOpened_(*this, nullptr);
    }
}
