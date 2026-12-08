#include "XamlWorkaround.h"
#include "UI/Xaml/Control/TogglePasswordBox.xaml.h"
#include "UI/Xaml/View/Pages/RemoteConnectPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/RemoteConnectPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/RemoteConnectPage.g.cpp")
#include "UI/Xaml/View/Pages/RemoteConnectPage.g.cpp"
#endif

import winrt.Windows.System;
import Osmium.Core.LocalizationService;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    using ::winrt::Windows::Foundation::IInspectable;
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;

    RemoteConnectPage::RemoteConnectPage()
    {
        InitializeComponent();
        m_viewModel.RecentSessions().VectorChanged([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get()) self->UpdateRecentEmptyState();
        });
        UpdateRecentEmptyState();
    }

    Visibility RemoteConnectPage::SelectionVisibility(bool hasSelection) const noexcept
    {
        return hasSelection ? Visibility::Visible : Visibility::Collapsed;
    }

    void RemoteConnectPage::UpdateRecentEmptyState()
    {
        NoRecentText().Visibility(SelectionVisibility(m_viewModel.RecentSessions().Size() == 0));
    }

    void RemoteConnectPage::AllowRemote_Toggled(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto local = m_viewModel.LocalDevice();
        const auto control = sender.as<ToggleSwitch>();
        if (!local || control.IsOn() == local.AllowRemoteControl()) return;
        local.RequestHostAction(L"ToggleAllowRemote");
        control.IsOn(local.AllowRemoteControl());
    }

    void RemoteConnectPage::Verification_SelectionChanged(IInspectable const& sender, SelectionChangedEventArgs const&)
    {
        const auto local = m_viewModel.LocalDevice();
        const auto control = sender.as<ComboBox>();
        const auto index = control.SelectedIndex();
        if (!local || index < 0 || index > 2 || index == local.VerificationMethod()) return;
        const std::array actions{ L"TemporaryCode", L"ConfirmCode", L"FixedCode" };
        local.RequestHostAction(actions[index]);
        control.SelectedIndex(local.VerificationMethod());
    }

    void RemoteConnectPage::ToggleLocalCode_Click(IInspectable const&, RoutedEventArgs const&)
    {
        if (const auto local = m_viewModel.LocalDevice()) local.ToggleAccessCodeVisibility();
    }

    void RemoteConnectPage::LocalDeviceAction_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (const auto local = m_viewModel.LocalDevice()) local.RequestHostAction(unbox_value<hstring>(sender.as<Button>().Tag()));
    }

    void RemoteConnectPage::RecentSession_ItemClick(IInspectable const&, ItemClickEventArgs const& args)
    {
        if (!m_viewModel.CanInitiateRemote() || m_viewModel.IsConnecting()) return;
        if (const auto entry = args.ClickedItem().try_as<winrt::Osmium::ViewModels::RemoteDeviceEntry>())
        {
            uint32_t index{};
            if (!m_viewModel.RecentSessions().IndexOf(entry, index)) return;
            m_viewModel.SelectedRecentSession(entry);
            if (m_viewModel.TargetDeviceId() != entry.DeviceId())
            {
                m_viewModel.TargetDeviceId(entry.DeviceId());
                m_viewModel.AccessCode(L"");
            }
            TargetAccessCodeBox().FocusPassword(FocusState::Programmatic);
        }
    }

    void RemoteConnectPage::RemoveRecentItem_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        m_viewModel.RequestRemoveRecent(unbox_value_or<hstring>(sender.as<Button>().Tag(), L""));
    }

    void RemoteConnectPage::ConnectInput_KeyDown(IInspectable const&, Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args)
    {
        if (args.Key() == winrt::Windows::System::VirtualKey::Enter && m_viewModel.CanConnect())
        {
            args.Handled(true);
            m_viewModel.RequestConnect();
        }
    }
}
