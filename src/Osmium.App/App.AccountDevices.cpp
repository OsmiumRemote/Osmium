module;

#include "XamlWorkaround.h"

module Osmium.App;

import std;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.WinUI3Package;
import Osmium.Core.AccountModels;
import Osmium.Core.AccountService;
import Osmium.Core.DeviceIdentity;
import Osmium.Core.Engine;
import Osmium.Core.LocalizationService;
import Osmium.Core.SettingsService;
import Osmium.Core.RemoteSessionCoordinator;
import Osmium.Core.ServiceAutoStart;
import winrt.Osmium.UI.Xaml.View.Windows;
import winrt.Osmium.ViewModels;

namespace winrt::Osmium::implementation
{
    using winrt::Microsoft::UI::Xaml::Application;
    using winrt::Microsoft::UI::Xaml::DataTemplate;
    using winrt::Microsoft::UI::Xaml::FrameworkElement;
    using winrt::Microsoft::UI::Xaml::Controls::ContentDialog;
    using winrt::Microsoft::UI::Xaml::Controls::ContentDialogButton;
    using winrt::Microsoft::UI::Xaml::Controls::ContentDialogButtonClickEventArgs;
    using winrt::Microsoft::UI::Xaml::Controls::ContentDialogResult;

    namespace Core = ::Osmium::Core;

    namespace
    {
        struct WorkerApartment final
        {
            // AccountService uses WinRT-backed JSON and HTTP projections; every synchronous
            // call made from a worker therefore owns a matching MTA initialization scope.
            WorkerApartment()
            {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
            }
            ~WorkerApartment()
            {
                winrt::uninit_apartment();
            }
            WorkerApartment(WorkerApartment const&) = delete;
            WorkerApartment& operator=(WorkerApartment const&) = delete;
        };

        struct ResetPeerManagementBusy final
        {
            bool& busy;
            ~ResetPeerManagementBusy()
            {
                busy = false;
            }
        };

        std::wstring ManagedDeviceName(Core::AccountDeviceDto const& device)
        {
            return device.DeviceName.empty()
                ? Core::DeviceIdentity::FormatDeviceId(device.DeviceId) : device.DeviceName;
        }

        bool IsPowerActionAllowed(Core::AccountDeviceDto const& device, std::wstring_view action,
                                  std::wstring_view localDeviceId, bool profileComplete, bool hostStreaming)
        {
            if (hostStreaming || !profileComplete || !device.IsComputerDevice() || !device.AllowRemotePower ||
                Core::DeviceIdentity::NormalizeDeviceId(device.DeviceId) == localDeviceId) return false;
            if (action == L"Wake") return !device.IsOnline && !device.WolMacs.empty();
            if (action == L"Restart" || action == L"Shutdown") return device.IsOnline;
            return false;
        }
    }

    void App::HandleManagedDeviceAction(winrt::Osmium::ViewModels::RemoteDeviceEntry device, hstring action)
    {
        if (!device || m_exiting || m_quickLaunchSigningOut || m_accountViewModel.IsManagedDevicePageLoading()) return;
        const auto normalizedId = Core::DeviceIdentity::NormalizeDeviceId(std::wstring_view(device.DeviceId()));
        // Ignore events from rows replaced by a newer response; resolve capabilities from the
        // current server-supplied page snapshot before starting any account operation.
        const auto current = std::ranges::find_if(m_managedDevicePage, [&](Core::AccountDeviceDto const& entry)
                                                  {
                                                      return Core::DeviceIdentity::NormalizeDeviceId(entry.DeviceId) == normalizedId;
                                                  });
        if (normalizedId.empty() || current == m_managedDevicePage.end()) return;

        if (action == L"Rename") RenameManagedAccountDevice(std::move(device));
        else if (action == L"Remove") RemoveManagedAccountDevice(std::move(device));
        else if (action == L"Wake" || action == L"Restart" || action == L"Shutdown")
            SendManagedAccountDevicePower(std::move(device), std::move(action));
    }

    void App::RefreshManagedDevicePage(std::int32_t offset)
    {
        if (offset < 0 || m_accountViewModel.IsManagedDevicePageLoading()) return;
        if (m_exiting || m_quickLaunchSigningOut || !m_account || !m_account->IsLoggedIn() || m_account->IsLocked())
        {
            m_managedDevicePage.clear();
            auto empty = winrt::single_threaded_vector<winrt::Osmium::ViewModels::RemoteDeviceEntry>();
            m_accountViewModel.UpdateManagedDevicePage(empty.GetView(), L"0 / 0", 0, -1);
            m_accountViewModel.ManagedDeviceStatus(Core::LocalizationService::GetString(
                m_account && m_account->IsLocked() ? L"Acc_ErrLocked" : L"Acc_ErrAuthRequired"));
            m_accountViewModel.IsManagedDevicePageLoading(false);
            return;
        }

        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        if (!dispatcher) return;
        m_accountViewModel.IsManagedDevicePageLoading(true);
        const auto request = ++m_managedDevicePageRevision;

        // Account endpoints are synchronous today, so run the request on an MTA worker and
        // publish the immutable page snapshot back through the UI dispatcher.
        std::thread([weak = get_weak(), dispatcher, request, offset]
                    {
                        Core::AccountDevicesListData page;
                        int errorCode = Core::OsmiumErrorCode::NetworkError;
                        unsigned httpStatusCode{};
                        std::optional<unsigned long long> retryAfterSeconds;
                        bool succeeded{};
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const WorkerApartment apartment;
                                const auto result = app->m_account->GetDevicesPage(offset, page);
                                succeeded = result.ok;
                                errorCode = result.code;
                                httpStatusCode = result.httpStatusCode;
                                retryAfterSeconds = result.retryAfterSeconds;
                            }
                            catch (std::exception const& error)
                            {
                                App::LogNative(error.what());
                            }
                            catch (...)
                            {
                                App::LogNative("Account device page request failed with an unknown exception.");
                            }
                        }

                        dispatcher.TryEnqueue([weak, request, offset, page = std::move(page), succeeded, errorCode,
                                              httpStatusCode, retryAfterSeconds]() mutable
                                              {
                                                  auto app = weak.get();
                                                  if (!app || app->m_exiting || app->m_quickLaunchSigningOut ||
                                                      request != app->m_managedDevicePageRevision) return;
                                                  app->m_accountViewModel.IsManagedDevicePageLoading(false);
                                                  if (!succeeded)
                                                  {
                                                      app->m_accountViewModel.ManagedDeviceStatus(hstring(
                                                          app->m_account->FormatFriendlyError(errorCode, httpStatusCode, retryAfterSeconds)));
                                                      return;
                                                  }

                                                  const auto localId = Core::DeviceIdentity::NormalizeDeviceId(app->m_deviceId);
                                                  const bool hostStreaming = (app->m_remoteSessions && app->m_remoteSessions->IsHostStreaming()) ||
                                                      Core::IsServiceHostStreaming();
                                                  const bool profileComplete = app->m_account->IsProfileComplete();
                                                  const auto noMacHint = Core::LocalizationService::GetString(L"Power_TargetNoMacHint");
                                                  const auto incompleteProfileHint = Core::LocalizationService::GetString(L"Power_ProfileIncompleteHint");
                                                  std::vector<winrt::Osmium::ViewModels::RemoteDeviceEntry> entries;
                                                  const auto deviceCount = page.Devices.size();
                                                  // The C# page renders at most 100 rows even if an endpoint response is larger.
                                                  entries.reserve(std::min<std::size_t>(deviceCount, 100));
                                                  app->m_managedDevicePage = std::move(page.Devices);
                                                  for (auto const& source : app->m_managedDevicePage | std::views::take(100))
                                                  {
                                                      const auto formattedId = Core::DeviceIdentity::FormatDeviceId(source.DeviceId);
                                                      const auto name = source.DeviceName.empty() ? formattedId : source.DeviceName;
                                                      const auto status = Core::LocalizationService::GetString(
                                                          source.IsBeingControlled ? L"Status_Streaming" :
                                                          source.IsOnline ? L"Status_Online" : L"Status_Offline");
                                                      const std::wstring_view ip(source.LastIp);
                                                      const auto firstIp = ip.find_first_not_of(L" \t\r\n");
                                                      const std::wstring_view ipText = firstIp == std::wstring_view::npos ? std::wstring_view{ L"-" } : ip;
                                                      const auto title = name + L" - " + formattedId;
                                                      const auto detail = status + L" - " + source.OsVersion + L" - " + std::wstring(ipText);
                                                      const auto id = Core::DeviceIdentity::NormalizeDeviceId(source.DeviceId);
                                                      winrt::Osmium::ViewModels::RemoteDeviceEntry entry(
                                                          hstring(source.DeviceId), hstring(title), hstring(name), hstring(detail), source.IsOnline);
                                                      entry.SetManagementActions(id == localId, source.IsComputerDevice(), source.AllowRemotePower,
                                                                                 !source.WolMacs.empty(), hostStreaming, profileComplete,
                                                                                 hstring(noMacHint), hstring(incompleteProfileHint));
                                                      entries.push_back(std::move(entry));
                                                  }

                                                  const int total = page.TotalDevices.value_or(static_cast<int>(deviceCount));
                                                  const auto count = std::to_wstring(total) + L" / " + std::to_wstring(page.MaxDevices);
                                                  const auto nextOffset = page.NextOffset.value_or(-1);
                                                  auto vector = winrt::single_threaded_vector<winrt::Osmium::ViewModels::RemoteDeviceEntry>(std::move(entries));
                                                  app->m_accountViewModel.UpdateManagedDevicePage(vector.GetView(), hstring(count), offset, nextOffset);
                                                  if (offset == 0) app->RefreshManagedAccountDeviceRoster();
                                              });
                    }).detach();
    }

    void App::RefreshManagedAccountDeviceRoster()
    {
        if (!m_account || !m_account->IsLoggedIn())
        {
            OnAccountAuthenticated();
            return;
        }

        ++m_deviceListRevision;
        ApplyAccountDeviceList(m_account->Devices());
    }

    winrt::fire_and_forget App::RenameManagedAccountDevice(winrt::Osmium::ViewModels::RemoteDeviceEntry entry)
    {
        auto lifetime = get_strong();
        if (m_peerManagementBusy || m_peerRemoteUpdateBusy || !m_account || !m_account->IsLoggedIn() ||
            m_account->IsLocked() || (m_remoteSessions && m_remoteSessions->IsHostStreaming()) || Core::IsServiceHostStreaming()) co_return;

        const auto id = Core::DeviceIdentity::NormalizeDeviceId(std::wstring_view(entry.DeviceId()));
        const auto found = std::ranges::find_if(m_managedDevicePage, [&](Core::AccountDeviceDto const& device)
                                                {
                                                    return Core::DeviceIdentity::NormalizeDeviceId(device.DeviceId) == id;
                                                });
        if (found == m_managedDevicePage.end()) co_return;
        const auto device = *found;
        const auto content = m_window.Content().try_as<FrameworkElement>();
        if (!content || !content.XamlRoot()) co_return;
        const auto root = content.XamlRoot();
        const auto originalName = device.RawDeviceName && !device.RawDeviceName->empty()
            ? *device.RawDeviceName : device.DeviceName;
        const std::array hintArguments{ originalName };
        winrt::Osmium::ViewModels::DeviceRenameDialogViewModel viewModel(
            hstring(originalName), hstring(device.CustomName.value_or(L"")),
            hstring(Core::LocalizationService::Format(L"Set_DeviceRenameHintFmt", hintArguments)));

        m_peerManagementBusy = true;
        const ResetPeerManagementBusy resetBusy{ m_peerManagementBusy };
        RefreshPeerActions();
        const auto userId = m_account->UserId();
        const auto dialogTheme = content.ActualTheme();
        try
        {
            ContentDialog dialog;
            dialog.XamlRoot(root);
            dialog.RequestedTheme(dialogTheme);
            dialog.Title(box_value(Core::LocalizationService::GetString(L"Set_DeviceRenameTitle")));
            dialog.Content(viewModel);
            dialog.ContentTemplate(Application::Current().Resources().Lookup(
                box_value(L"DeviceRenameDialogContentTemplate")).as<DataTemplate>());
            dialog.PrimaryButtonText(Core::LocalizationService::GetString(L"Acc_SaveBtn"));
            if (device.CustomName && !device.CustomName->empty())
                dialog.SecondaryButtonText(Core::LocalizationService::GetString(L"Set_DeviceClearRenameBtn"));
            dialog.CloseButtonText(Core::LocalizationService::GetString(L"Dialog_Cancel"));
            dialog.DefaultButton(ContentDialogButton::Primary);
            dialog.PrimaryButtonClick([weak = get_weak(), id, userId, viewModel](ContentDialog const&,
                                                                                 ContentDialogButtonClickEventArgs const& args)
                                      {
                                          if (auto app = weak.get()) app->SubmitManagedDeviceRename(hstring(id), viewModel.CustomName(), userId, args, viewModel);
                                          else args.Cancel(true);
                                      });
            dialog.SecondaryButtonClick([weak = get_weak(), id, userId, viewModel](ContentDialog const&,
                                                                                   ContentDialogButtonClickEventArgs const& args)
                                        {
                                            if (auto app = weak.get()) app->SubmitManagedDeviceRename(hstring(id), L"", userId, args, viewModel);
                                            else args.Cancel(true);
                                        });

            const auto result = co_await dialog.ShowAsync();
            if (result != ContentDialogResult::None && !m_exiting)
            {
                RefreshManagedAccountDeviceRoster();
                RefreshManagedDevicePage(m_accountViewModel.ManagedDevicePageOffset());
            }
        }
        catch (winrt::hresult_error const& error)
        {
            if (!m_exiting) m_accountViewModel.ManagedDeviceStatus(error.message());
        }
        catch (std::exception const& error)
        {
            if (!m_exiting) m_accountViewModel.ManagedDeviceStatus(winrt::to_hstring(error.what()));
        }
        catch (...)
        {
            if (!m_exiting) m_accountViewModel.ManagedDeviceStatus(Core::LocalizationService::GetString(L"Set_DeviceRenameTitle"));
        }
    }

    winrt::fire_and_forget App::SubmitManagedDeviceRename(
        hstring deviceId, hstring name, std::wstring userId,
        Microsoft::UI::Xaml::Controls::ContentDialogButtonClickEventArgs args,
        winrt::Osmium::ViewModels::DeviceRenameDialogViewModel viewModel)
    {
        auto lifetime = get_strong();
        auto deferral = args.GetDeferral();
        args.Cancel(true);
        const winrt::apartment_context uiThread;
        bool succeeded{};
        int errorCode = Core::OsmiumErrorCode::AccountAuthRequired;
        unsigned httpStatusCode{};
        std::optional<unsigned long long> retryAfterSeconds;
        const auto normalizedId = Core::DeviceIdentity::NormalizeDeviceId(std::wstring_view(deviceId));
        const auto isCurrent = [&]
            {
                const bool deviceStillVisible = std::ranges::any_of(m_managedDevicePage, [&](Core::AccountDeviceDto const& item)
                                                                    {
                                                                        return Core::DeviceIdentity::NormalizeDeviceId(item.DeviceId) == normalizedId;
                                                                    });
                return !m_exiting && !m_quickLaunchSigningOut && m_account && m_account->IsLoggedIn() && !m_account->IsLocked() &&
                    m_account->UserId() == userId && deviceStillVisible &&
                    (!m_remoteSessions || !m_remoteSessions->IsHostStreaming()) && !Core::IsServiceHostStreaming();
            };

        // The deferral keeps the dialog open on failure and lets a successful request close it
        // only after the synchronous account API call has finished on a worker apartment.
        if (isCurrent())
        {
            co_await winrt::resume_background();
            try
            {
                const WorkerApartment apartment;
                const auto result = m_account->RenameDevice(deviceId, name);
                succeeded = result.ok;
                errorCode = result.code;
                httpStatusCode = result.httpStatusCode;
                retryAfterSeconds = result.retryAfterSeconds;
            }
            catch (std::exception const& error)
            {
                App::LogNative(error.what());
                errorCode = Core::OsmiumErrorCode::NetworkError;
            }
            catch (...)
            {
                App::LogNative("Managed device rename failed with an unknown exception.");
                errorCode = Core::OsmiumErrorCode::NetworkError;
            }
            co_await uiThread;
        }

        succeeded = succeeded && !m_exiting;
        args.Cancel(!succeeded);
        if (!succeeded)
        {
            viewModel.ErrorText(hstring(m_account->FormatFriendlyError(errorCode, httpStatusCode, retryAfterSeconds)));
        }
        else
        {
            viewModel.ErrorText(L"");
            m_accountViewModel.ManagedDeviceStatus(Core::LocalizationService::GetString(
                name.empty() ? L"Set_DeviceRenameCleared" : L"Set_DeviceRenameSuccess"));
        }
        deferral.Complete();
    }

    winrt::fire_and_forget App::RemoveManagedAccountDevice(winrt::Osmium::ViewModels::RemoteDeviceEntry entry)
    {
        auto lifetime = get_strong();
        if (m_peerManagementBusy || m_peerRemoteUpdateBusy || !m_account || !m_account->IsLoggedIn() ||
            m_account->IsLocked() || (m_remoteSessions && m_remoteSessions->IsHostStreaming()) || Core::IsServiceHostStreaming()) co_return;

        const auto id = Core::DeviceIdentity::NormalizeDeviceId(std::wstring_view(entry.DeviceId()));
        const auto found = std::ranges::find_if(m_managedDevicePage, [&](Core::AccountDeviceDto const& device)
                                                {
                                                    return Core::DeviceIdentity::NormalizeDeviceId(device.DeviceId) == id;
                                                });
        if (id.empty() || found == m_managedDevicePage.end()) co_return;
        const auto pageOffset = m_accountViewModel.ManagedDevicePageOffset();
        const auto userId = m_account->UserId();
        const auto uiThread = winrt::apartment_context{};
        m_peerManagementBusy = true;
        const ResetPeerManagementBusy resetBusy{ m_peerManagementBusy };
        m_accountViewModel.IsManagedDevicePageLoading(true);

        Core::AccountApiResult result{};
        result.code = Core::OsmiumErrorCode::NetworkError;
        bool sidebarPreferenceSaved = true;
        bool wasHiddenFromSidebar{};
        // This action is intentionally immediate, matching the old account page. Update the
        // local sidebar preference alongside the server request without blocking the UI thread.
        co_await winrt::resume_background();
        try
        {
            const WorkerApartment apartment;
            if (!m_account->IsLoggedIn() || m_account->IsLocked() || m_account->UserId() != userId ||
                (m_remoteSessions && m_remoteSessions->IsHostStreaming()) || Core::IsServiceHostStreaming())
            {
                result.code = Core::OsmiumErrorCode::AccountAuthRequired;
            }
            else
            {
                result = m_account->RemoveDevice(entry.DeviceId());
                if (result.ok)
                {
                    try
                    {
                        const Core::SettingsService settings(Core::ExecutableDirectory());
                        auto preferences = settings.ReadSettings();
                        wasHiddenFromSidebar = preferences.HiddenSidebarDeviceIds.erase(id) != 0;
                        if (wasHiddenFromSidebar) settings.SaveSettings(preferences);
                    }
                    catch (std::exception const& error)
                    {
                        App::LogNative(error.what());
                        sidebarPreferenceSaved = false;
                    }
                    catch (...)
                    {
                        App::LogNative("Could not persist the removed device's sidebar visibility preference.");
                        sidebarPreferenceSaved = false;
                    }
                }
            }
        }
        catch (std::exception const& error)
        {
            App::LogNative(error.what());
            result.code = Core::OsmiumErrorCode::NetworkError;
        }
        catch (...)
        {
            App::LogNative("Managed account device removal failed with an unknown exception.");
            result.code = Core::OsmiumErrorCode::NetworkError;
        }
        co_await uiThread;

        m_accountViewModel.IsManagedDevicePageLoading(false);
        if (!result.ok || m_exiting)
        {
            if (!m_exiting)
                m_accountViewModel.ManagedDeviceStatus(hstring(
                    m_account->FormatFriendlyError(result.code, result.httpStatusCode, result.retryAfterSeconds)));
            co_return;
        }

        if (wasHiddenFromSidebar && sidebarPreferenceSaved) m_settingsModel.HiddenSidebarDeviceIds.erase(id);
        RefreshManagedAccountDeviceRoster();
        m_accountViewModel.ManagedDeviceStatus(Core::LocalizationService::GetString(L"Set_DeviceSignOutSuccess"));
        RefreshManagedDevicePage(m_account->IsLoggedIn() ? pageOffset : 0);
    }

    winrt::fire_and_forget App::SendManagedAccountDevicePower(
        winrt::Osmium::ViewModels::RemoteDeviceEntry entry, hstring action)
    {
        auto lifetime = get_strong();
        if (m_peerManagementBusy || m_peerRemoteUpdateBusy || !m_account || !m_account->IsLoggedIn() || m_account->IsLocked()) co_return;

        const auto id = Core::DeviceIdentity::NormalizeDeviceId(std::wstring_view(entry.DeviceId()));
        auto findDevice = [&]()
            {
                return std::ranges::find_if(m_managedDevicePage, [&](Core::AccountDeviceDto const& device)
                                            {
                                                return Core::DeviceIdentity::NormalizeDeviceId(device.DeviceId) == id;
                                            });
            };
        auto found = findDevice();
        if (id.empty() || found == m_managedDevicePage.end()) co_return;
        auto target = *found;
        const auto localId = Core::DeviceIdentity::NormalizeDeviceId(m_deviceId);
        const bool hostStreaming = (m_remoteSessions && m_remoteSessions->IsHostStreaming()) || Core::IsServiceHostStreaming();
        if (!IsPowerActionAllowed(target, std::wstring_view(action), localId, m_account->IsProfileComplete(), hostStreaming)) co_return;

        const auto content = m_window.Content().try_as<FrameworkElement>();
        if (!content || !content.XamlRoot()) co_return;
        const auto root = content.XamlRoot();
        const auto dialogTheme = content.ActualTheme();
        const auto name = ManagedDeviceName(target);
        const auto userId = m_account->UserId();
        const auto pageOffset = m_accountViewModel.ManagedDevicePageOffset();
        m_peerManagementBusy = true;
        const ResetPeerManagementBusy resetBusy{ m_peerManagementBusy };
        RefreshPeerActions();

        const auto showMessage = [root, dialogTheme](std::wstring_view title, std::wstring_view message)
            {
                ContentDialog dialog;
                dialog.XamlRoot(root);
                dialog.RequestedTheme(dialogTheme);
                dialog.Title(box_value(hstring(title)));
                dialog.Content(box_value(hstring(message)));
                dialog.ContentTemplate(Application::Current().Resources().Lookup(
                    box_value(L"OsmiumDialogMessageMax420Template")).as<DataTemplate>());
                dialog.CloseButtonText(Core::LocalizationService::GetString(L"Assist_OkBtn"));
                dialog.DefaultButton(ContentDialogButton::Close);
                return dialog;
            };

        try
        {
            // Wake is a one-way request. Restart and shutdown require confirmation, then their
            // online and account permissions are rechecked against the latest page snapshot.
            if (action != L"Wake")
            {
                const std::array formatArguments{ name };
                const bool restart = action == L"Restart";
                auto confirmation = showMessage(
                    Core::LocalizationService::GetString(restart ? L"Power_ConfirmRestartTitle" : L"Power_ConfirmShutdownTitle"),
                    Core::LocalizationService::Format(restart ? L"Power_ConfirmRestartBodyFmt" : L"Power_ConfirmShutdownBodyFmt", formatArguments));
                confirmation.PrimaryButtonText(Core::LocalizationService::GetString(restart ? L"Power_ActionRestart" : L"Power_ActionShutdown"));
                confirmation.CloseButtonText(Core::LocalizationService::GetString(L"Dialog_Cancel"));
                confirmation.DefaultButton(ContentDialogButton::Close);
                if (co_await confirmation.ShowAsync() != ContentDialogResult::Primary)
                {
                    RefreshManagedDevicePage(pageOffset);
                    co_return;
                }
            }

            found = findDevice();
            const bool stillAllowed = found != m_managedDevicePage.end() && m_account->IsLoggedIn() && !m_account->IsLocked() &&
                m_account->UserId() == userId && IsPowerActionAllowed(*found, std::wstring_view(action), localId,
                                                                      m_account->IsProfileComplete(), (m_remoteSessions && m_remoteSessions->IsHostStreaming()) || Core::IsServiceHostStreaming());
            if (m_exiting || !stillAllowed)
            {
                RefreshManagedDevicePage(pageOffset);
                co_return;
            }
            target = *found;

            const winrt::apartment_context uiThread;
            Core::RemotePowerResult result{};
            result.errorCode = Core::OsmiumErrorCode::NetworkError;
            co_await winrt::resume_background();
            try
            {
                const WorkerApartment apartment;
                const auto command = action == L"Wake" ? L"wake" : action == L"Restart" ? L"restart" : L"shutdown";
                result = m_account->SendRemotePower(target.DeviceId, command);
            }
            catch (std::exception const& error)
            {
                App::LogNative(error.what());
            }
            catch (...)
            {
                App::LogNative("Remote power request failed with an unknown exception.");
            }
            co_await uiThread;
            if (m_exiting) co_return;

            std::wstring message;
            if (!result.ok)
            {
                using Error = Core::OsmiumErrorCode;
                switch (result.errorCode)
                {
                    case Error::DeviceOffline: message = Core::LocalizationService::GetString(L"Power_ErrDeviceOffline"); break;
                    case Error::SelfConnect: message = Core::LocalizationService::GetString(L"Power_ErrSelfTarget"); break;
                    case Error::PowerDisabled: message = Core::LocalizationService::GetString(L"Power_ErrDisabled"); break;
                    case Error::PowerUnsupported: message = Core::LocalizationService::GetString(L"Power_ErrUnsupported"); break;
                    case Error::PowerCooldown: message = Core::LocalizationService::GetString(L"Power_ErrCooldown"); break;
                    default: message = m_account->FormatFriendlyError(result.errorCode); break;
                }
            }
            else if (action == L"Wake")
            {
                if (result.alreadyOnline)
                {
                    const std::array arguments{ name };
                    message = Core::LocalizationService::Format(L"Power_WakeAlreadyOnlineFmt", arguments);
                }
                else if (result.relayedCount > 0)
                {
                    const std::array arguments{ name, std::to_wstring(result.relayedCount) };
                    message = Core::LocalizationService::Format(L"Power_WakeSentWithRelayFmt", arguments);
                }
                else
                {
                    const std::array arguments{ name };
                    message = Core::LocalizationService::Format(L"Power_WakeSentLanOnlyFmt", arguments);
                }
            }
            else
            {
                const std::array arguments{ name, std::to_wstring(std::max(1, result.delaySeconds)) };
                message = Core::LocalizationService::Format(
                    action == L"Restart" ? L"Power_RestartSentFmt" : L"Power_ShutdownSentFmt", arguments);
            }

            auto resultDialog = showMessage(Core::LocalizationService::GetString(L"Power_DockLabel"), message);
            co_await resultDialog.ShowAsync();
            if (!m_exiting) RefreshManagedDevicePage(pageOffset);
        }
        catch (winrt::hresult_error const& error)
        {
            if (!m_exiting) m_accountViewModel.ManagedDeviceStatus(error.message());
            if (!m_exiting && !m_accountViewModel.IsManagedDevicePageLoading()) RefreshManagedDevicePage(pageOffset);
        }
        catch (std::exception const& error)
        {
            if (!m_exiting) m_accountViewModel.ManagedDeviceStatus(winrt::to_hstring(error.what()));
            if (!m_exiting && !m_accountViewModel.IsManagedDevicePageLoading()) RefreshManagedDevicePage(pageOffset);
        }
        catch (...)
        {
            if (!m_exiting) m_accountViewModel.ManagedDeviceStatus(Core::LocalizationService::GetString(L"Power_DockLabel"));
            if (!m_exiting && !m_accountViewModel.IsManagedDevicePageLoading()) RefreshManagedDevicePage(pageOffset);
        }
    }
}
