module;

#include "XamlWorkaround.h"

module Osmium.App;

import std;
import winrt.Windows.Foundation.Collections;
import winrt.Windows.System;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Osmium.ViewModels;
import Osmium.Core.AccountModels;
import Osmium.Core.DeviceIdentity;
import Osmium.Core.Engine;
import Osmium.Core.LocalizationService;
import Osmium.Core.RemoteSessionCoordinator;
import Osmium.Core.SignalingClient;
import Osmium.Core.WindowsCompatibility;

namespace winrt::Osmium::implementation
{
    using ::Osmium::Core::LocalizationService;
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;

    namespace
    {
        bool IsVersionCompatibilityError(std::wstring_view code, std::wstring_view reason)
        {
            const auto equals = [](std::wstring_view left, std::wstring_view right)
                {
                    if (left.size() != right.size()) return false;
                    return std::ranges::equal(left, right, [](wchar_t a, wchar_t b)
                                              {
                                                  return std::towlower(a) == std::towlower(b);
                                              });
                };
            if (equals(code, L"VERSION_INCOMPATIBLE") || equals(code, L"VERSION_UNSUPPORTED") ||
                equals(reason, L"VERSION_INCOMPATIBLE")) return true;
            const auto text = winrt::to_string(winrt::hstring(code));
            int numericCode{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), numericCode);
            return error == std::errc{} && end == text.data() + text.size() &&
                numericCode == ::Osmium::Core::OsmiumErrorCode::VersionUnsupported;
        }

        wchar_t const* ExtendedDisplayErrorKey(std::wstring_view code)
        {
            if (code == L"DECLINED" || code == L"USER_DECLINED") return L"ExtDisplay_ErrDeclined";
            if (code == L"TIMEOUT") return L"ExtDisplay_ErrTimeout";
            if (code == L"DEVICE_OFFLINE" || code == L"TARGET_OFFLINE") return L"ExtDisplay_ErrOffline";
            if (code == L"DRIVER_UNAVAILABLE" || code == L"VIRTUAL_DISPLAY_DRIVER_UNAVAILABLE") return L"ExtDisplay_ErrDriver";
            if (code == L"LIMIT_REACHED" || code == L"HOST_BUSY") return L"ExtDisplay_ErrLimit";
            if (code == L"ACCOUNT_AUTH_REQUIRED" || code == L"SAME_ACCOUNT_REQUIRED" || code == L"FORBIDDEN")
                return L"ExtDisplay_ErrAccount";
            if (code == L"VERSION_INCOMPATIBLE") return L"Conn_VersionIncompatible";
            if (code == L"UNSUPPORTED_TARGET_PLATFORM") return L"ExtDisplay_ErrPlatform";
            return L"ExtDisplay_ErrConnect";
        }

        hstring ExtendedDisplayErrorMessage(::Osmium::Core::ExtendedDisplayInviteReply const& reply)
        {
            if (IsVersionCompatibilityError(reply.Code, reply.Reason))
                return hstring(LocalizationService::GetString(L"Conn_VersionIncompatible"));
            const auto key = ExtendedDisplayErrorKey(reply.Code);
            if (std::wstring_view(key) != L"ExtDisplay_ErrConnect")
                return hstring(LocalizationService::GetString(key));
            if (!reply.Reason.empty()) return hstring(reply.Reason);
            if (!reply.Code.empty()) return hstring(reply.Code);
            return hstring(LocalizationService::GetString(L"ExtDisplay_ErrConnect"));
        }
    }

    void App::RefreshExtendedDisplays()
    {
        if (!m_overviewViewModel) return;
        const bool supported = m_engine && ::Osmium::Core::SupportsVirtualDisplay();
        const auto now = std::chrono::steady_clock::now();
        if (supported && !m_extendedDisplayBusy && now >= m_extendedDisplayDriverProbeDue)
        {
            m_extendedDisplayDriverProbeDue = now + std::chrono::seconds(5);
            try
            {
                m_extendedDisplayDriverReady = m_engine->ReadVirtualDisplayDriverState().Ready;
            }
            catch (...)
            {
                m_extendedDisplayDriverReady = false;
            }
        }
        std::map<hstring, std::pair<hstring, hstring>> rows;
        if (supported && m_remoteSessions)
        {
            for (auto const& display : m_remoteSessions->ActiveExtendedDisplays())
            {
                const std::array number{ std::to_wstring(display.DisplayIndex + 1) };
                const std::array values{ std::to_wstring(display.Width), std::to_wstring(display.Height),
                    std::to_wstring(display.RefreshRate),
                    display.OutputName.empty() ? LocalizationService::Format(L"ExtDisplay_NumberFmt", number) : display.OutputName };
                const auto detail = LocalizationService::Format(L"ExtDisplay_OutputFmt", values);
                rows.emplace(hstring(display.SessionId), std::pair{ hstring(display.DeviceName), hstring(detail) });
            }
        }
        const bool needsDriver = supported && !m_extendedDisplayDriverReady;
        const std::array count{ std::to_wstring(rows.size()) };
        const hstring countText = rows.empty() ? hstring{} : hstring{ LocalizationService::Format(L"ExtDisplay_ActiveCountFmt", count) };
        auto status = LocalizationService::GetString(rows.empty() && needsDriver ? L"ExtDisplay_DriverMissingHint" : L"ExtDisplay_SubtitleEmpty");
        if (m_remoteSessions)
        {
            const auto error = m_remoteSessions->LastExtendedDisplayError();
            if (!error.empty()) status += L"\n" + LocalizationService::GetString(ExtendedDisplayErrorKey(error));
        }
        if (rows != m_extendedDisplayRows)
        {
            m_extendedDisplayRows = rows;
            // Preserve the session ID in ListEntry::Id for disconnect actions; its display fields feed the XAML row template.
            // ListEntry::Id 保留会话 ID 供断开操作使用；展示字段分别绑定到 XAML 行模板。
            std::vector<winrt::Osmium::ViewModels::ListEntry> displayRows;
            displayRows.reserve(rows.size());
            for (auto const& [sessionId, details] : rows)
            {
                winrt::Osmium::ViewModels::ListEntry entry{ sessionId, details.first };
                entry.Subtitle(details.second);
                displayRows.push_back(std::move(entry));
            }
            m_extendedDisplayRowsView = winrt::single_threaded_vector<winrt::Osmium::ViewModels::ListEntry>(
                std::move(displayRows)).GetView();
        }
        m_overviewViewModel.UpdateExtendedDisplays(supported, needsDriver, m_extendedDisplayBusy, status, countText,
                                                   m_extendedDisplayRowsView);
    }

    bool App::HandleExtendedDisplayAction(std::wstring_view action)
    {
        constexpr std::wstring_view disconnect = L"DisconnectExtendedDisplay:";
        if (action == L"InviteExtendedDisplay") PickExtendedDisplay();
        else if (action == L"InstallExtendedDisplayDriver") InstallExtendedDisplayDriver();
        else if (action == L"ArrangeExtendedDisplays") ArrangeExtendedDisplays();
        else if (action.starts_with(disconnect))
        {
            if (m_remoteSessions) m_remoteSessions->DisconnectExtendedDisplay(action.substr(disconnect.size()));
            RefreshExtendedDisplays();
            RefreshPeerActions();
        }
        else return false;
        return true;
    }

    winrt::fire_and_forget App::PickExtendedDisplay()
    {
        auto lifetime = get_strong();
        if (m_exiting || m_extendedDisplayBusy || !m_remoteSessions) co_return;
        try
        {
            const auto root = m_window.XamlRoot();
            if (!root) co_return;
            if (!m_account || !m_account->IsLoggedIn() || m_account->IsLocked() || !m_signaling->IsAccountAuthenticated())
            {
                ShowErrorDialog(LocalizationService::GetString(L"ExtDisplay_ErrAccount"));
                co_return;
            }
            auto targets = m_remoteSessions->ExtendedDisplayTargets();
            ContentDialog dialog;
            dialog.XamlRoot(root);
            dialog.Title(box_value(hstring(LocalizationService::GetString(L"ExtDisplay_PickerTitle"))));
            if (targets.empty())
            {
                dialog.Content(box_value(hstring(LocalizationService::GetString(L"ExtDisplay_PickerEmpty"))));
                dialog.ContentTemplate(Application::Current().Resources().Lookup(
                    box_value(hstring(L"OsmiumDialogNarrowMessageTemplate"))).as<DataTemplate>());
                dialog.CloseButtonText(LocalizationService::GetString(L"Assist_OkBtn"));
                co_await dialog.ShowAsync();
                co_return;
            }
            ListView list;
            list.SelectionMode(ListViewSelectionMode::Single);
            list.MaxHeight(260);
            list.MinWidth(320);
            list.ItemTemplate(Application::Current().Resources().Lookup(
                box_value(hstring(L"ExtendedDisplayTargetItemTemplate"))).as<DataTemplate>());
            for (auto const& device : targets)
            {
                const auto subtitle = hstring(device.osVersion + L" · " +
                    std::wstring(::Osmium::Core::DeviceIdentity::FormatDeviceId(device.deviceId)));
                winrt::Osmium::ViewModels::ListEntry item{ hstring(device.deviceId), hstring(device.deviceName) };
                item.Subtitle(subtitle);
                list.Items().Append(item);
            }
            list.SelectedIndex(0);
            dialog.Content(list);
            dialog.PrimaryButtonText(LocalizationService::GetString(L"ExtDisplay_PickerConfirmBtn"));
            dialog.CloseButtonText(LocalizationService::GetString(L"Assist_CancelBtn"));
            dialog.DefaultButton(ContentDialogButton::Primary);
            if (co_await dialog.ShowAsync() != ContentDialogResult::Primary) co_return;
            const int index = list.SelectedIndex();
            if (index >= 0 && static_cast<std::size_t>(index) < targets.size())
                InviteExtendedDisplay(std::move(targets[static_cast<std::size_t>(index)]));
        }
        catch (...)
        {
            ShowErrorDialog(LocalizationService::GetString(L"ExtDisplay_ErrConnect"));
        }
    }

    winrt::fire_and_forget App::InviteExtendedDisplay(::Osmium::Core::AccountDevice device)
    {
        auto lifetime = get_strong();
        if (m_exiting || m_extendedDisplayBusy || !m_remoteSessions || !m_engine ||
            !::Osmium::Core::SupportsVirtualDisplay()) co_return;
        m_extendedDisplayBusy = true;
        m_extendedDisplayInviteCancellation = std::stop_source{};
        auto cancellation = m_extendedDisplayInviteCancellation;
        const winrt::apartment_context ui;
        try
        {
            RefreshExtendedDisplays();
            RefreshPeerActions();
            ContentDialog progress;
            const auto root = m_window.XamlRoot();
            if (root)
            {
                progress.XamlRoot(root);
                progress.Title(box_value(hstring(LocalizationService::GetString(L"ExtDisplay_InvitingTitle"))));
                progress.CloseButtonText(LocalizationService::GetString(L"Assist_CancelBtn"));
                const std::array name{ device.deviceName };
                progress.Content(box_value(hstring(LocalizationService::Format(L"ExtDisplay_InvitingMsgFmt", name))));
                progress.ContentTemplate(Application::Current().Resources().Lookup(
                    box_value(hstring(L"OsmiumExtendedDisplayProgressTemplate"))).as<DataTemplate>());
                progress.Closing([cancellation](auto const&, auto const& args) mutable
                                 {
                                     if (args.Result() == ContentDialogResult::None) cancellation.request_stop();
                                 });
            }
            Windows::Foundation::IAsyncOperation<ContentDialogResult> shown{ nullptr };
            if (root) shown = progress.ShowAsync();
            co_await winrt::resume_background();
            ::Osmium::Core::ExtendedDisplayInviteReply reply;
            try
            {
                reply = m_remoteSessions->InviteExtendedDisplay(device.deviceId, cancellation.get_token());
            }
            catch (...)
            {
                reply.Code = L"TRANSPORT_ERROR";
            }
            co_await ui;
            const bool cancelled = cancellation.stop_requested();
            if (shown)
            {
                if (shown.Status() == Windows::Foundation::AsyncStatus::Started) progress.Hide();
                co_await shown;
            }
            if (!reply.Accepted && reply.Code != L"CANCELLED" && reply.Code != L"ALREADY_CONNECTED" &&
                !cancelled && !m_exiting)
            {
                ShowErrorDialog(ExtendedDisplayErrorMessage(reply));
            }
        }
        catch (...)
        {
            if (!m_exiting) ShowErrorDialog(LocalizationService::GetString(L"ExtDisplay_ErrConnect"));
        }
        m_extendedDisplayBusy = false;
        m_extendedDisplayDriverProbeDue = {};
        RefreshExtendedDisplays();
        RefreshPeerActions();
    }

    winrt::fire_and_forget App::InstallExtendedDisplayDriver()
    {
        auto lifetime = get_strong();
        if (m_exiting || m_extendedDisplayBusy || !m_engine) co_return;
        m_extendedDisplayBusy = true;
        RefreshExtendedDisplays();
        const winrt::apartment_context ui;
        co_await winrt::resume_background();
        bool ready{};
        try
        {
            ready = m_engine->EnsureVirtualDisplayDriverInstalled();
        }
        catch (...)
        {
        }
        co_await ui;
        m_extendedDisplayBusy = false;
        m_extendedDisplayDriverProbeDue = {};
        RefreshExtendedDisplays();
        RefreshPeerActions();
        if (!ready && !m_exiting) ShowErrorDialog(LocalizationService::GetString(L"ExtDisplay_ErrDriver"));
    }

    winrt::fire_and_forget App::ArrangeExtendedDisplays()
    {
        try
        {
            co_await winrt::Windows::System::Launcher::LaunchUriAsync(winrt::Windows::Foundation::Uri{ L"ms-settings:display" });
        }
        catch (...)
        {
        }
    }
}
