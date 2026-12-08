module;

#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>

#include "XamlWorkaround.h"
#include "UI/Shell/NotifyIconXamlHostWindow.xaml.h"

module Osmium.App;

import winrtplus.Microsoft.UI.Interop;
import winrt.Windows.Data.Json;
import winrt.Microsoft.Windows.AppLifecycle;
import winrt.Microsoft.Windows.Storage.Pickers;
import Osmium.Core.Engine;
import Osmium.Core.AppVersionInfo;
import Osmium.Core.AccountService;
import Osmium.Core.AccountModels;
import Osmium.UI.Xaml.View.Windows.AccountChallengePresenter;
import Osmium.Core.SettingsService;
import Osmium.Core.SignalingClient;
import Osmium.Core.RemoteSessionCoordinator;
import Osmium.Core.EmbeddedClientSession;
import Osmium.Core.DeviceIdentity;
import Osmium.Core.QuickLaunchLocalCatalog;
import Osmium.Core.QuickLaunchHostService;
import Osmium.Core.ClipboardService;
import Osmium.Core.PortMappingMessages;
import Osmium.Core.PortMappingTypes;
import Osmium.Core.AuxTransferDelivery;
import Osmium.Core.FileWorkspaceStorage;
import Osmium.Core.FileWorkspaceQueue;
import Osmium.Core.FileWorkspacePaths;
import Osmium.Core.DeviceWallpaperStore;
import Osmium.Core.LoggingService;
import Osmium.Core.ServiceAutoStart;
import Osmium.Core.ShellCredentialStore;
import Osmium.Core.WakeOnLan;
import Osmium.Core.OsmiumSettings;
import Osmium.Core.ServerAnnouncement;
import Osmium.Core.WindowsCompatibility;
import Osmium.Core.DpapiStorage;
import Osmium.Core.WindowsWallpaper;
import Osmium.Core.RelaySendWindow;
import Osmium.Core.LocalProxyPolicy;
import Osmium.Core.RemotePowerService;
import Osmium.Core.AnnouncementService;
import Osmium.Core.StartupService;
import Osmium.Core.ServiceBootHostSupervisor;
import Osmium.Core.ServiceHostRuntime;
import Osmium.Core.SystemServiceControl;
import Osmium.Core.TaskbarFlashController;
import Osmium.Core.LocalizationService;
import Osmium.Core.WindowManagerService;
import Osmium.Core.QrCodeBitmap;
import Osmium.Update.UpdateDownloadClient;
import Osmium.Update.ReleaseIndex;
import Osmium.Update.Models;
import winrt.Osmium.UI.Shell;
import Osmium.AppRuntime;

namespace winrt::Osmium::implementation
{
    struct WorkerApartment final
    {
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

    App::App(bool launchAtStartup) : launchAtStartup_(launchAtStartup)
    {
    }

    App::~App()
    {
        CloseAnnouncementWindow();
        RemoveTrayIcon();
        if (quickLaunchHost_) quickLaunchHost_->Stop(); CloseRemoteSessionWindow();
    }

    void App::LogNative(char const* message)
    {
        if (active_ && active_->logging_) active_->logging_->RawNative(message ? message : "");
    }

    void App::BindViewModels()
    {


        m_overviewViewModel = window_.OverviewViewModel();
        m_overviewViewModel.ActionRequested([weak = get_weak()](auto const&, auto const& args)
                                            {
                                                if (auto self = weak.get())
                                                {
                                                    const auto action = winrt::unbox_value<winrt::hstring>(args);
                                                    if (action == L"Save") self->SaveDeviceName();
                                                    else if (action == L"CopyId") self->CopyDeviceId();
                                                    else if (action == L"Refresh") self->Refresh();
                                                }
                                            });
        accountViewModel_ = window_.AccountViewModel();
        accountViewModel_.ActionRequested([weak = get_weak()](auto const&, auto const& args)
                                          {
                                              if (auto self = weak.get()) self->HandleAccountAction(winrt::unbox_value<winrt::hstring>(args));
                                          });
        settingsViewModel_ = window_.SettingsViewModel();
        settingsViewModel_.ActionRequested([weak = get_weak()](auto const&, auto const& args)
                                           {
                                               if (auto self = weak.get()) self->HandleSettingsAction(winrt::unbox_value<winrt::hstring>(args));
                                           });
        settingsViewModel_.PropertyChanged([weak = get_weak()](auto const&, winrt::Microsoft::UI::Xaml::Data::PropertyChangedEventArgs const& args)
        {
            const auto name = args.PropertyName();
            if (name == L"ShowSameAccountDevicesInSidebar" || name == L"ShowLocalDeviceInSidebar")
                if (auto self = weak.get()) self->SaveSidebarPreference(name);
        });
        fileTransferViewModel_ = window_.FileTransferViewModel();
        fileTransferViewModel_.ActionRequested([weak = get_weak()](auto const&, auto const& args)
                                               {
                                                   if (auto self = weak.get()) self->HandleFileTransferAction(winrt::unbox_value<winrt::hstring>(args));
                                               });
        touchLayoutsViewModel_ = window_.TouchLayoutsViewModel();
        touchLayoutsViewModel_.PropertyChanged([weak = get_weak()](auto const&, winrt::Microsoft::UI::Xaml::Data::PropertyChangedEventArgs const& args)
                                               {
                                                   if (args.PropertyName() == L"TouchLayoutModeIndex")
                                                       if (auto self = weak.get()) self->LoadTouchLayouts(true);
                                               });
        touchLayoutsViewModel_.ActionRequested([weak = get_weak()](auto const&, auto const& args)
                                               {
                                                   if (auto self = weak.get()) self->HandleTouchLayoutsAction(winrt::unbox_value<winrt::hstring>(args));
                                               });
        portMappingViewModel_ = window_.PortMappingViewModel();
        remoteConnectViewModel_ = window_.RemoteConnectViewModel();
        window_.PeerDeviceSelected([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get()) self->RefreshPeerDetails();
        });
        window_.PeerDetails().ActionRequested([weak = get_weak()](auto const&, auto const& args)
        {
            if (auto self = weak.get()) self->HandlePeerAction(winrt::unbox_value<hstring>(args));
        });
        quickLaunchViewModel_ = window_.QuickLaunchViewModel();
        quickLaunchViewModel_.ActionRequested([weak = get_weak()](auto const&, auto const& args)
                                              {
                                                  if (auto self = weak.get()) self->HandleQuickLaunchAction(winrt::unbox_value<winrt::hstring>(args));
                                              });


    }

    void App::OnLaunched(winrt::Microsoft::UI::Xaml::LaunchActivatedEventArgs const&)
    {
        ::Osmium::Core::SyncExecutablePathIfEnabled();
        active_ = this;
        window_ = winrt::Osmium::UI::Xaml::View::Windows::MainWindow{};
        try
        {
            const auto dispatcher = window_.DispatcherQueue();
            activationRevoker_ = winrt::Microsoft::Windows::AppLifecycle::AppInstance::GetCurrent().Activated(
                winrt::auto_revoke, [weak = get_weak(), dispatcher](auto const&, auto const&)
                {
                    dispatcher.TryEnqueue([weak]
                    {
                        if (auto app = weak.get()) app->ShowMainWindow();
                    });
                });
        }
        catch (winrt::hresult_error const&)
        {
            OutputDebugStringW(L"Osmium could not subscribe to redirected activation.\r\n");
        }
        window_.Title(std::wstring(::Osmium::AppRuntime::ProductName) + L" · v" + ::Osmium::Core::AppVersionInfo::Current());
        BindViewModels();
        window_.SettingsOpened([weak = get_weak()](auto const&, auto const&)
                               {
                                   if (auto self = weak.get()) self->OnSettingsOpened();
                               });
        window_.GamepadSettingsChanged([weak = get_weak()](auto const&, auto const&)
                                       {
                                           if (auto self = weak.get())
                                           {
                                               const auto settings = ::Osmium::Core::SettingsService(::Osmium::Core::ExecutableDirectory()).ReadSettings();
                                               self->settingsModel_.MultiController = settings.MultiController;
                                               self->settingsModel_.SwapFaceButtons = settings.SwapFaceButtons;
                                               self->settingsModel_.GamepadMouse = settings.GamepadMouse;
                                               self->settingsModel_.BackgroundGamepad = settings.BackgroundGamepad;
                                               if (self->remoteSessions_) self->remoteSessions_->UpdateSettings(self->settingsModel_);
                                           }
                                       });
        captchaPresenter_ = std::make_unique<::Osmium::UI::Xaml::View::Windows::AccountChallengePresenter>(
            window_);
        lastClipboardSequence_ = ::Osmium::Core::ClipboardService::SequenceNumber();
        clipboardSyncTimer_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
        clipboardSyncTimer_.Interval(std::chrono::milliseconds(500));
        clipboardSyncTimer_.IsRepeating(true);
        clipboardSyncTimer_.Tick([weak = get_weak()](auto&&, auto&&)
                                 {
                                     if (auto self = weak.get()) self->SynchronizeClipboard();
                                 });
        clipboardSyncTimer_.Start();
        uiStateTimer_ = window_.DispatcherQueue().CreateTimer();
        uiStateTimer_.Interval(std::chrono::milliseconds(500));
        uiStateTimer_.IsRepeating(true);
        uiStateTimer_.Tick([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get())
            {
                self->RefreshConnectCooldown();
                self->RefreshPeerActions();
                self->ShowNextAnnouncement();
                if (self->pendingQuickLaunch_ && std::chrono::steady_clock::now() >= self->pendingQuickLaunch_->Deadline)
                    self->CancelQuickLaunch(L"Quick-launch request timed out.");
            }
        });
        uiStateTimer_.Start();
        portMappingViewModel_.StartRequested([weak = get_weak()](auto const&, auto const&)
                                             {
                                                 if (auto self = weak.get()) self->StartPortMapping(false);
                                             });
        portMappingViewModel_.ShellRequested([weak = get_weak()](auto const&, auto const&)
                                             {
                                                 if (auto self = weak.get()) self->StartPortMapping(true);
                                             });
        portMappingViewModel_.StopRequested([weak = get_weak()](auto const&, auto const&)
                                            {
                                                if (auto self = weak.get()) self->StopSelectedPortMapping();
                                            });

        remoteConnectViewModel_.PropertyChanged([weak = get_weak()](auto const&, winrt::Microsoft::UI::Xaml::Data::PropertyChangedEventArgs const& args)
                                                {
                                                    if (args.PropertyName() != L"SelectedDeviceId") return;
                                                    if (auto self = weak.get())
                                                    {
                                                        self->selectedAccountDevice_ = self->remoteConnectViewModel_.SelectedDeviceId();
                                                        self->portMappingViewModel_.TargetDeviceId(self->selectedAccountDevice_);
                                                    }
                                                });
        remoteConnectViewModel_.ActionRequested([weak = get_weak()](auto const&, auto const& argument)
                                                {
                                                    auto self = weak.get();
                                                    if (!self) return;
                                                    const auto action = winrt::unbox_value<winrt::hstring>(argument);
                                                    if (action == L"Connect") self->ConnectSelectedDevice();
                                                    else if (action == L"Cancel") self->CancelClientConnect();
                                                    else if (action == L"Refresh") self->RefreshAccountDevices();
                                                    else if (action == L"DeviceDetails")
                                                    {
                                                        if (const auto selected = self->remoteConnectViewModel_.SelectedAccountDevice())
                                                        {
                                                            const auto id = selected.DeviceId();
                                                            if (id == self->deviceId_) self->window_.NavigateTo(L"Overview");
                                                            else if (!id.empty()) self->window_.NavigateTo(hstring(L"PeerDevice:") + id);
                                                        }
                                                    }
                                                    else if (action == L"Shell") self->OpenShellAssistance();
                                                    else if (action == L"Rename") self->RenameAccountDevice();
                                                    else if (action == L"Remove") self->RemoveAccountDevice();
                                                    else if (action == L"Wake") self->SendRemotePower(L"wake");
                                                    else if (action == L"Shutdown") self->SendRemotePower(L"shutdown");
                                                    else if (action == L"Restart") self->SendRemotePower(L"restart");
                                                    else if (action == L"RenameRecent" || action == L"RemoveRecent" || action == L"ClearRecent") self->ModifyRecentSessions(action);
                                                });
        window_.AppWindow().Closing([weak = get_weak()](auto&&,
                                                        winrt::Microsoft::UI::Windowing::AppWindowClosingEventArgs const& args)
                                    {
                                        if (auto app = weak.get())
                                        {
                                            if (app->exiting_) return;
                                            if (app->settingsModel_.CloseToTray && app->trayIcon_)
                                            {
                                                args.Cancel(true);
                                                app->window_.AppWindow().Hide();
                                                return;
                                            }
                                            args.Cancel(true);
                                            app->RequestExit();
                                        }
                                    });
        window_.AppWindow().Changed([weak = get_weak()](auto const& sender, auto const&)
                                    {
                                        if (auto app = weak.get(); app && app->settingsModel_.HideToTrayOnMinimize && app->trayIcon_)
                                        {
                                            if (sender.IsVisible())
                                            {
                                                if (auto presenter = sender.Presenter().template try_as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>();
                                                    presenter && presenter.State() == winrt::Microsoft::UI::Windowing::OverlappedPresenterState::Minimized)
                                                    sender.Hide();
                                            }
                                        }
                                    });
        using winrt::Osmium::UI::Shell::NotifyIconXamlHostWindow;
        using TrayHost = winrt::Osmium::UI::Shell::implementation::NotifyIconXamlHostWindow;
        winrt::Osmium::UI::Shell::implementation::TrayActions trayActions;
        trayActions.OpenWindow = [weak = get_weak()]
            {
                if (auto app = weak.get()) app->ShowMainWindow();
            };
        trayActions.SetAutoStart = [weak = get_weak()](bool enabled)
            {
                if (auto app = weak.get())
                {
                    if (::Osmium::Core::SetAutoStartEnabled(enabled))
                        app->settingsViewModel_.AutoStart(enabled);
                }
            };
        trayActions.GetAutoStart = []
            {
                return ::Osmium::Core::IsAutoStartEnabled();
            };
        trayActions.Disconnect = [weak = get_weak()]
            {
                if (auto app = weak.get())
                {
                    if (app->remoteSessions_) app->remoteSessions_->StopHostSessions();
                    if (app->engine_) app->engine_->StopClientSession();
                }
            };
        trayActions.Exit = [weak = get_weak()]
            {
                if (auto app = weak.get())
                {
                    const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
                    if (dispatcher) dispatcher.TryEnqueue([weak]
                                                          {
                                                              if (auto target = weak.get()) target->RequestExit();
                                                          });
                }
            };
        try
        {
            trayIcon_ = NotifyIconXamlHostWindow{};
            const auto iconPath = ::Osmium::Core::ExecutableDirectory() / L"osmium.ico";
            winrt::get_self<TrayHost>(trayIcon_)->Configure(winrt::hstring(iconPath.native()), std::move(trayActions));
            trayIcon_.Show();
        }
        catch (winrt::hresult_error const& error)
        {
            RemoveTrayIcon();
            const auto message = L"Osmium could not show the tray icon: " + std::wstring(error.message()) + L"\r\n";
            OutputDebugStringW(message.c_str());
        }
        Refresh();
        if (!launchAtStartup_ || !trayIcon_ || (!settingsModel_.CloseToTray && !settingsModel_.HideToTrayOnMinimize))
            ShowMainWindow();
        ::Osmium::Core::ResizeWindowWithDpi(window_.AppWindow(), window_, 1360, 900);
        ::Osmium::Core::CenterWindowOnScreen(window_.AppWindow(), 1360, 900);
        const auto windowHandle = winrt::Microsoft::UI::GetWindowFromWindowId(window_.AppWindow().Id());
        window_.InitializeChrome();
        taskbarFlash_ = std::make_unique<::Osmium::Core::TaskbarFlashController>(reinterpret_cast<std::uintptr_t>(windowHandle));
        window_.Activated([weak = get_weak(), windowHandle](auto const&, winrt::Microsoft::UI::Xaml::WindowActivatedEventArgs const& args)
                          {
                              if (auto app = weak.get(); app && app->taskbarFlash_)
                                  app->taskbarFlash_->NotifyWindowActivated(reinterpret_cast<std::uintptr_t>(windowHandle),
                                                                            args.WindowActivationState() == winrt::Microsoft::UI::Xaml::WindowActivationState::PointerActivated);
                          });
        window_.UserInteraction([weak = get_weak(), windowHandle](auto&&, auto&&)
                                {
                                    if (auto app = weak.get(); app && app->taskbarFlash_)
                                        app->taskbarFlash_->Clear(reinterpret_cast<std::uintptr_t>(windowHandle));
                                });
    }

    ::Osmium::Core::AccountApiResult App::ResolveCaptcha(::Osmium::Core::AccountApiResult result, bool applyLoginSession)
    {
        if (!result.RequiresCaptcha()) return result;
        if (captchaPresenter_ && account_) return captchaPresenter_->Resolve(*account_, std::move(result), applyLoginSession);
        result.ok = false;
        result.code = ::Osmium::Core::OsmiumErrorCode::ClientCancelled;
        return result;
    }

    std::wstring App::AccountError(int code, std::wstring_view prefix)
    {
        if (code == ::Osmium::Core::OsmiumErrorCode::ClientCancelled)
            return ::Osmium::Core::LocalizationService::GetString(L"Conn_CaptchaCancelled");
        return std::wstring(prefix) + std::to_wstring(code);
    }

    void App::InitializeAccount()
    {
        if (account_) return;
        const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
        account_ = std::make_unique<::Osmium::Core::AccountService>(settings);
    }

    void App::SynchronizeClipboard()
    {
        RefreshFileWorkspaceQueue();
        if (!remoteSessions_) return;
        const auto features = remoteSessions_->ReadAuxFeatures();
        if (!features)
        {
            lastClipboardSequence_ = 0;
            lastClipboardConfigSequence_ = 0;
            return;
        }
        if (lastClipboardConfigSequence_ != features->Sequence)
        {
            lastClipboardConfigSequence_ = features->Sequence;
            lastClipboardSequence_ = 0;
        }
        if (!features->CanSendClipboard() && !features->CanSendFiles()) return;
        const auto sequence = ::Osmium::Core::ClipboardService::SequenceNumber();
        if (!sequence || sequence == lastClipboardSequence_ || sequence == remoteSessions_->LastRemoteClipboardSequence()) return;
        bool sent{};
        if (features->CanSendFiles() && ::Osmium::Core::ClipboardService::HasDropFiles())
        {
            if (auto files = ::Osmium::Core::ClipboardService::ReadDropFiles()) sent = remoteSessions_->SendFiles(*files);
        }
        else if (features->CanSendClipboard())
        {
            if (auto text = ::Osmium::Core::ClipboardService::ReadText())
                sent = remoteSessions_->SendClipboardText(*text);
            else if (settingsModel_.SharedClipboardSyncImages && ::Osmium::Core::ClipboardService::HasDibImage())
            {
                if (auto dib = ::Osmium::Core::ClipboardService::ReadDib(64 * 1024 * 1024))
                    sent = remoteSessions_->SendClipboardImage(*dib);
            }
        }
        if (sent) lastClipboardSequence_ = sequence;
    }

    void App::StartPortMapping(bool shell)
    {
        if (!remoteSessions_ || selectedAccountDevice_.empty())
        {
            portMappingViewModel_.Status(L"Sign in and select an online device first.");
            return;
        }
        ::Osmium::Core::PortMappingRule rule;
        GUID mappingId{};
        if (FAILED(CoCreateGuid(&mappingId)))
        {
            portMappingViewModel_.Status(L"Could not create a mapping identifier.");
            return;
        }
        rule.DeviceId = std::wstring(selectedAccountDevice_);
        rule.Id = mappingId;
        rule.Name = shell ? L"SSH" : std::wstring(portMappingViewModel_.MappingName());
        rule.TargetAddress = shell ? L"127.0.0.1" : std::wstring(portMappingViewModel_.TargetAddress());
        if (shell)
        {
            rule.LocalPort = 0; rule.TargetPort = 22;
        }
        else
        {
            const auto parsePort = [](std::wstring_view text) -> std::optional<int>
                {
                    if (text.empty()) return std::nullopt;
                    int value{};
                    for (auto ch : text)
                    {
                        if (ch < L'0' || ch > L'9') return std::nullopt;
                        value = value * 10 + static_cast<int>(ch - L'0');
                        if (value > 65535) return std::nullopt;
                    }
                    if (value == 0) return std::nullopt;
                    return value;
                };
            auto localPort = parsePort(portMappingViewModel_.LocalPort());
            auto targetPort = parsePort(portMappingViewModel_.TargetPort());
            if (!localPort || !targetPort)
            {
                portMappingViewModel_.Status(L"Enter valid local and target ports (1–65535).");
                return;
            }
            rule.LocalPort = *localPort;
            rule.TargetPort = *targetPort;
        }
        if (!shell) settingsModel_.PortMappingRules.push_back(rule);
        try
        {
            if (!shell)
            {
                const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
                settings.SaveSettings(settingsModel_);
            }
        }
        catch (std::exception const& error)
        {
            portMappingViewModel_.Status(L"Could not save the mapping: " + winrt::to_hstring(error.what()));
            return;
        }
        portMappingViewModel_.Status(L"Waiting for the remote device to approve the mapping…");
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        portMappingWorkers_.emplace_back([weak = get_weak(), dispatcher, rule = std::move(rule)](std::stop_token stop)
                                         {
                                             auto strong = weak.get();
                                             if (!strong || !strong->remoteSessions_) return;
                                             auto* app = strong.get();
                                             strong = nullptr;
                                             std::uint16_t localPort{};
                                             const auto error = app->remoteSessions_->StartPortMapping(rule, &localPort, stop);
                                             if (!dispatcher) return;
                                             dispatcher.TryEnqueue([weak, rule, localPort, error]
                                                                   {
                                                                       auto self = weak.get();
                                                                       if (!self) return;
                                                                       if (error != ::Osmium::Core::PortMappingError::None)
                                                                       {
                                                                           self->portMappingViewModel_.Status(::Osmium::Core::PortMappingErrorMessage(error));
                                                                           return;
                                                                       }
                                                                       self->portMappingViewModel_.AddMapping(rule.Id, winrt::hstring(rule.Name + L"  127.0.0.1:" + std::to_wstring(localPort) +
                                                                                                                                      L" → " + rule.TargetAddress + L":" + std::to_wstring(rule.TargetPort)));
                                                                       self->portMappingViewModel_.Status(L"Port mapping is active.");
                                                                   });
                                         });
    }

    void App::OpenShellAssistance()
    {
        if (!remoteSessions_ || selectedAccountDevice_.empty())
        {
            portMappingViewModel_.Status(L"Sign in and select an online device first.");
            return;
        }
        GUID ruleId{};
        if (FAILED(CoCreateGuid(&ruleId)))
        {
            portMappingViewModel_.Status(L"Could not create an SSH tunnel identifier."); return;
        }
        ::Osmium::Core::PortMappingRule rule;
        rule.Id = ruleId;
        rule.DeviceId = std::wstring(selectedAccountDevice_);
        rule.Name = L"SSH assistance";
        rule.LocalPort = 0;
        rule.TargetAddress = L"127.0.0.1";
        rule.TargetPort = 22;
        portMappingViewModel_.Status(L"Requesting an SSH tunnel…");
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        portMappingWorkers_.emplace_back([weak = get_weak(), dispatcher, rule](std::stop_token stop)
                                         {
                                             auto strong = weak.get();
                                             if (!strong || !strong->remoteSessions_) return;
                                             auto* app = strong.get();
                                             strong = nullptr;
                                             std::uint16_t localPort{};
                                             const auto error = app->remoteSessions_->StartPortMapping(rule, &localPort, stop);
                                             if (!dispatcher) return;
                                             dispatcher.TryEnqueue([weak, ruleId = rule.Id, deviceId = rule.DeviceId, localPort, error]
                                                                   {
                                                                       auto self = weak.get();
                                                                       if (!self) return;
                                                                       if (error != ::Osmium::Core::PortMappingError::None)
                                                                       {
                                                                           self->portMappingViewModel_.Status(::Osmium::Core::PortMappingErrorMessage(error));
                                                                           return;
                                                                       }
                                                                       winrt::Osmium::UI::Xaml::View::Windows::ShellAssistanceWindow window;
                                                                       window.SetTunnel(localPort, winrt::hstring(deviceId));
                                                                       window.Closed([weak, ruleId](auto&&, auto&&)
                                                                                     {
                                                                                         if (auto app = weak.get())
                                                                                         {
                                                                                             if (app->remoteSessions_) app->remoteSessions_->StopPortMapping(ruleId);
                                                                                             std::erase_if(app->shellWindows_, [ruleId](auto const& entry)
                                                                                                           {
                                                                                                               return entry.first == ruleId;
                                                                                                           });
                                                                                         }
                                                                                     });
                                                                       self->shellWindows_.emplace_back(ruleId, window);
                                                                       window.Activate();
                                                                   });
                                         });
    }

    void App::StopSelectedPortMapping()
    {
        auto selected = portMappingViewModel_.SelectedMapping();
        if (!selected) return;
        const auto id = selected.Id();
        if (remoteSessions_) remoteSessions_->StopPortMapping(id);
        portMappingViewModel_.RemoveMapping(id);
        portMappingViewModel_.Status(L"Port mapping stopped.");
    }

    std::wstring App::WorkspaceChildPath(std::wstring_view parent, std::wstring_view child)
    {
        if (parent.empty()) return std::wstring(child);
        if (child.empty()) return std::wstring(parent);
        return std::wstring(parent) + L"/" + std::wstring(child);
    }

    void App::RefreshWorkspace()
    {
        if (!remoteSessions_)
        {
            fileTransferViewModel_.WorkspaceStatus(L"Connect to a device first."); return;
        }
        const auto path = std::wstring(fileTransferViewModel_.WorkspaceRemotePath());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        fileTransferViewModel_.WorkspaceStatus(L"Loading remote folder…");
        std::thread([weak = get_weak(), dispatcher, path]
                    {
                        std::optional<::Osmium::Core::WorkspaceFolderPage> page;
                        std::wstring error;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                page = app->remoteSessions_->ListWorkspace(path);
                            }
                            catch (std::exception const& exception)
                            {
                                error = winrt::to_hstring(exception.what()).c_str();
                            }
                            catch (...)
                            {
                                error = L"Unable to read the remote folder.";
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, page = std::move(page), error = std::move(error)]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->fileTransferViewModel_.SelectedWorkspaceEntries(nullptr);
                                                                      app->fileTransferViewModel_.WorkspaceEntries().Clear();
                                                                      app->workspaceEntryTypes_.clear();
                                                                      if (!page)
                                                                      {
                                                                          app->fileTransferViewModel_.WorkspaceStatus(error.empty() ? L"Remote session ended." : error);
                                                                          return;
                                                                      }
                                                                      app->fileTransferViewModel_.WorkspaceRemotePath(page->Path);
                                                                      for (auto const& entry : page->Entries)
                                                                      {
                                                                          app->workspaceEntryTypes_[entry.Name] = { entry.Directory, entry.Size };
                                                                          app->fileTransferViewModel_.WorkspaceEntries().Append(winrt::Osmium::ViewModels::ListEntry{ winrt::hstring(entry.Name), winrt::hstring((entry.Directory ? L"📁 " : L"📄 ") + entry.Name) });
                                                                      }
                                                                      app->fileTransferViewModel_.WorkspaceStatus(page->CanUpload || page->CanDownload
                                                                                                                  ? L"Remote folder loaded." : L"File transfer is disabled for this session.");
                                                                  }
                                                              });
                    }).detach();
    }

    void App::OpenWorkspaceSelection()
    {
        auto item = fileTransferViewModel_.SelectedWorkspaceEntries();
        if (!item) return;
        const auto name = std::wstring(item.Id());
        const auto found = workspaceEntryTypes_.find(name);
        if (found == workspaceEntryTypes_.end()) return;
        if (found->second.first)
        {
            fileTransferViewModel_.WorkspaceRemotePath(WorkspaceChildPath(fileTransferViewModel_.WorkspaceRemotePath(), name));
            RefreshWorkspace();
            return;
        }
        if (!remoteSessions_) return;
        const auto destination = ::Osmium::Core::DefaultReceivedFilesDirectory();
        std::filesystem::create_directories(destination);
        ::Osmium::Core::WorkspaceEntry entry{ name, false, found->second.second, 0 };
        const std::array entries{ entry };
        try
        {
            auto jobs = ::Osmium::Core::BuildWorkspaceDownloadPlan(entries, fileTransferViewModel_.WorkspaceRemotePath(), destination,
                                                                   static_cast<std::int64_t>(settingsModel_.FileTransferMaxSizeMb) * 1024 * 1024);
            if (!fileWorkspaceQueue_) throw std::runtime_error("File transfer queue is unavailable");
            fileWorkspaceQueue_->Enqueue(jobs);
            fileTransferViewModel_.WorkspaceStatus(L"Queued download: " + name);
            RefreshFileWorkspaceQueue();
        }
        catch (std::exception const& error)
        {
            fileTransferViewModel_.WorkspaceStatus(winrt::to_hstring(error.what()));
        }
    }

    void App::CreateWorkspaceFolder()
    {
        if (!remoteSessions_)
        {
            fileTransferViewModel_.WorkspaceStatus(L"Connect to a device first."); return;
        }
        const auto path = WorkspaceChildPath(fileTransferViewModel_.WorkspaceRemotePath(), fileTransferViewModel_.WorkspaceNewFolder());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        fileTransferViewModel_.WorkspaceStatus(L"Creating remote folder…");
        std::thread([weak = get_weak(), dispatcher, path]
                    {
                        std::wstring error;
                        try
                        {
                            if (auto app = weak.get()) app->remoteSessions_->CreateWorkspaceFolderRemote(path);
                        }
                        catch (std::exception const& exception)
                        {
                            error = winrt::to_hstring(exception.what()).c_str();
                        }
                        catch (...)
                        {
                            error = L"Folder creation failed.";
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, error = std::move(error)]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      if (!error.empty()) app->fileTransferViewModel_.WorkspaceStatus(error);
                                                                      else
                                                                      {
                                                                          app->fileTransferViewModel_.WorkspaceNewFolder(L""); app->RefreshWorkspace();
                                                                      }
                                                                  }
                                                              });
                    }).detach();
    }

    void App::UploadWorkspaceFile()
    {
        if (!remoteSessions_)
        {
            fileTransferViewModel_.WorkspaceStatus(L"Connect to a device first."); return;
        }
        const auto source = std::filesystem::path(fileTransferViewModel_.WorkspaceUploadPath().c_str());
        try
        {
            const std::array sources{ source };
            auto jobs = ::Osmium::Core::BuildWorkspaceUploadPlan(sources, fileTransferViewModel_.WorkspaceRemotePath(),
                                                                 static_cast<std::int64_t>(settingsModel_.FileTransferMaxSizeMb) * 1024 * 1024);
            if (!fileWorkspaceQueue_) throw std::runtime_error("File transfer queue is unavailable");
            fileWorkspaceQueue_->Enqueue(jobs);
            fileTransferViewModel_.WorkspaceStatus(L"Queued upload: " + source.filename().native());
            RefreshFileWorkspaceQueue();
        }
        catch (std::exception const& error)
        {
            fileTransferViewModel_.WorkspaceStatus(winrt::to_hstring(error.what()));
        }
    }

    void App::RefreshFileWorkspaceQueue()
    {
        if (!fileWorkspaceQueue_) return;
        const auto jobs = fileWorkspaceQueue_->Snapshot();
        fileTransferViewModel_.TransferQueue().Clear();
        for (auto const& job : jobs)
        {
            std::wstring state;
            switch (job.State)
            {
                case ::Osmium::Core::FileJobState::Queued: state = L"queued"; break;
                case ::Osmium::Core::FileJobState::Transferring: state = L"transferring"; break;
                case ::Osmium::Core::FileJobState::Completed: state = L"completed"; break;
                case ::Osmium::Core::FileJobState::Failed: state = L"failed"; break;
                case ::Osmium::Core::FileJobState::Cancelled: state = L"cancelled"; break;
            }
            std::wstring line = std::wstring(job.Upload ? L"Upload · " : L"Download · ") + job.Name + L" · " + state +
                L" · " + std::to_wstring(job.Bytes) + L" / " + std::to_wstring(job.Size) + L" bytes";
            if (job.Speed > 0) line += L" · " + std::to_wstring(static_cast<std::int64_t>(job.Speed / 1024.0)) + L" KiB/s";
            if (job.Error) line += L" · " + *job.Error;
            fileTransferViewModel_.TransferQueue().Append(winrt::hstring(line));
        }
        fileTransferViewModel_.FileTransferQueueStatus(jobs.empty() ? L"No file transfers" : std::to_wstring(jobs.size()) + L" file transfers");
    }

    std::wstring App::QuickLaunchTarget() const
    {
        auto id = ::Osmium::Core::DeviceIdentity::NormalizeDeviceId(quickLaunchViewModel_.TargetDeviceId());
        if (quickLaunchViewModel_.TargetDeviceId().empty()) return std::wstring(deviceId_);
        return id;
    }

    bool App::IsLocalQuickLaunchTarget(std::wstring_view target) const
    {
        return !target.empty() && target == std::wstring_view(deviceId_);
    }

    bool App::BeginQuickLaunch(QuickLaunchOperation operation, std::wstring const& target)
    {
        if (pendingQuickLaunch_ || !signaling_ || !signaling_->IsConnected() || target.empty())
        {
            quickLaunchViewModel_.Status(L"Sign in and choose a reachable device.");
            return false;
        }
        GUID guid{};
        if (FAILED(CoCreateGuid(&guid))) return false;
        wchar_t buffer[40]{};
        if (!StringFromGUID2(guid, buffer, static_cast<int>(std::size(buffer)))) return false;
        pendingQuickLaunch_ = PendingQuickLaunch{ operation, std::wstring(buffer + 1, 36), target,
            std::chrono::steady_clock::now() + (operation == QuickLaunchOperation::Launch ? std::chrono::seconds(90) : std::chrono::seconds(30)) };
        quickLaunchViewModel_.IsBusy(true);
        return true;
    }

    void App::CompleteQuickLaunch(winrt::hstring const& status)
    {
        pendingQuickLaunch_.reset();
        quickLaunchViewModel_.IsBusy(false);
        quickLaunchViewModel_.Status(status);
    }

    void App::CancelQuickLaunch(winrt::hstring const& status)
    {
        if (!pendingQuickLaunch_) return;
        auto pending = std::move(*pendingQuickLaunch_);
        CompleteQuickLaunch(status);
        if (pending.Operation == QuickLaunchOperation::Launch && signaling_ && signaling_->IsConnected())
        {
            try
            {
                signaling_->SendQuickLaunchCancel(pending.Id, pending.Target);
            }
            catch (...)
            {
            }
        }
    }

    bool App::MatchesQuickLaunch(QuickLaunchOperation operation, winrt::Windows::Data::Json::JsonObject const& message) const
    {
        if (!pendingQuickLaunch_ || pendingQuickLaunch_->Operation != operation ||
            message.GetNamedString(L"requestId", L"") != pendingQuickLaunch_->Id) return false;
        const auto host = message.GetNamedString(L"hostDeviceId", L"");
        return host.empty() || host == pendingQuickLaunch_->Target;
    }

    void App::ShowQuickLaunchEntries(std::wstring const& target, std::vector<::Osmium::Core::QuickLaunchBrowseEntry> const& directories,
                                     std::vector<::Osmium::Core::QuickLaunchBrowseEntry> const& executables)
    {
        quickLaunchViewModel_.SelectedEntry(nullptr);
        auto entries = quickLaunchViewModel_.BrowserEntries();
        entries.Clear();
        for (auto const& entry : directories)
            entries.Append(winrt::Osmium::ViewModels::QuickLaunchEntry(L"", target, entry.Name, entry.Path, L"[Folder] " + entry.Name, true));
        for (auto const& entry : executables)
            entries.Append(winrt::Osmium::ViewModels::QuickLaunchEntry(L"", target, entry.Name, entry.Path, entry.Name, false));
    }

    void App::BrowseQuickLaunchDirectory()
    {
        auto target = QuickLaunchTarget();
        auto path = std::wstring(quickLaunchViewModel_.Path());
        if (IsLocalQuickLaunchTarget(target))
        {
            const auto result = ::Osmium::Core::BrowseLocalDirectory(path.empty() ? std::nullopt : std::optional<std::wstring_view>(path));
            if (!result.Ok)
            {
                quickLaunchViewModel_.Status(result.Reason); return;
            }
            ShowQuickLaunchEntries(target, result.Directories, result.Executables);
            quickLaunchViewModel_.Path(result.CurrentPath);
            quickLaunchViewModel_.ParentPath(result.ParentPath);
            quickLaunchViewModel_.Status(L"Directory loaded.");
            return;
        }
        if (!BeginQuickLaunch(QuickLaunchOperation::Browse, target)) return;
        try
        {
            signaling_->SendQuickLaunchBrowseRequest(pendingQuickLaunch_->Id, target, path);
            quickLaunchViewModel_.Status(L"Browsing remote device...");
        }
        catch (...)
        {
            CompleteQuickLaunch(L"Could not send browse request.");
        }
    }

    void App::AcceptQuickLaunchValidation(std::wstring const& target, std::wstring const& path, std::wstring const& name, std::wstring const& icon)
    {
        validatedQuickLaunchTarget_ = target;
        validatedQuickLaunchPath_ = path;
        validatedQuickLaunchIcon_ = icon;
        quickLaunchViewModel_.Path(path);
        quickLaunchViewModel_.AppName(name);
        quickLaunchViewModel_.Status(L"Executable validated.");
    }

    void App::ValidateQuickLaunchPath()
    {
        auto target = QuickLaunchTarget();
        auto path = std::wstring(quickLaunchViewModel_.Path());
        validatedQuickLaunchPath_.clear();
        if (IsLocalQuickLaunchTarget(target))
        {
            const auto result = ::Osmium::Core::ValidateLocalExecutablePath(path);
            if (!result.Ok)
            {
                quickLaunchViewModel_.Status(result.Reason); return;
            }
            if (result.NeedsExeSelection)
            {
                ShowQuickLaunchEntries(target, {}, result.Candidates);
                quickLaunchViewModel_.Status(L"Choose an executable and validate it.");
            }
            else AcceptQuickLaunchValidation(target, result.ResolvedExePath, result.SuggestedName, result.IconData.value_or(L""));
            return;
        }
        if (!BeginQuickLaunch(QuickLaunchOperation::Validate, target)) return;
        try
        {
            signaling_->SendQuickLaunchValidateRequest(pendingQuickLaunch_->Id, target, path);
            quickLaunchViewModel_.Status(L"Validating remote executable...");
        }
        catch (...)
        {
            CompleteQuickLaunch(L"Could not send validation request.");
        }
    }

    std::vector<::Osmium::Core::QuickLaunchBrowseEntry> App::ReadQuickLaunchEntries(winrt::Windows::Data::Json::JsonObject const& message, winrt::hstring const& key)
    {
        std::vector<::Osmium::Core::QuickLaunchBrowseEntry> entries;
        if (message.HasKey(key))
            for (auto const& value : message.GetNamedArray(key))
            {
                auto entry = value.GetObject();
                entries.push_back({ std::wstring(entry.GetNamedString(L"name", L"")), std::wstring(entry.GetNamedString(L"path", L"")) });
            }
        return entries;
    }

    void App::HandleQuickLaunchBrowseResponse(winrt::Windows::Data::Json::JsonObject const& message)
    {
        if (!MatchesQuickLaunch(QuickLaunchOperation::Browse, message)) return;
        const auto target = pendingQuickLaunch_->Target;
        try
        {
            if (!message.GetNamedBoolean(L"ok", false))
            {
                CompleteQuickLaunch(message.GetNamedString(L"reason", L"Browse failed.")); return;
            }
            ShowQuickLaunchEntries(target, ReadQuickLaunchEntries(message, L"directories"), ReadQuickLaunchEntries(message, L"executables"));
            quickLaunchViewModel_.Path(message.GetNamedString(L"currentPath", L""));
            quickLaunchViewModel_.ParentPath(message.GetNamedString(L"parentPath", L""));
            CompleteQuickLaunch(L"Remote directory loaded.");
        }
        catch (...)
        {
            CompleteQuickLaunch(L"Invalid directory response.");
        }
    }

    void App::HandleQuickLaunchValidateResponse(winrt::Windows::Data::Json::JsonObject const& message)
    {
        if (!MatchesQuickLaunch(QuickLaunchOperation::Validate, message)) return;
        const auto target = pendingQuickLaunch_->Target;
        try
        {
            if (!message.GetNamedBoolean(L"ok", false))
            {
                CompleteQuickLaunch(message.GetNamedString(L"reason", L"Validation failed.")); return;
            }
            if (message.GetNamedBoolean(L"needsExeSelection", false))
            {
                ShowQuickLaunchEntries(target, {}, ReadQuickLaunchEntries(message, L"candidates"));
                CompleteQuickLaunch(L"Choose an executable and validate it.");
                return;
            }
            auto icon = message.HasKey(L"iconData") && message.GetNamedValue(L"iconData").ValueType() == winrt::Windows::Data::Json::JsonValueType::String
                ? std::wstring(message.GetNamedString(L"iconData")) : std::wstring{};
            AcceptQuickLaunchValidation(target, std::wstring(message.GetNamedString(L"resolvedExePath", L"")),
                                        std::wstring(message.GetNamedString(L"suggestedName", L"")), icon);
            CompleteQuickLaunch(L"Executable validated.");
        }
        catch (...)
        {
            CompleteQuickLaunch(L"Invalid validation response.");
        }
    }

    void App::StartQuickLaunch(std::wstring const& target, std::wstring const& appId, std::wstring const& path, std::wstring const& name)
    {
        if (path.empty() || target.empty())
        {
            quickLaunchViewModel_.Status(L"Choose an executable and device."); return;
        }
        if (IsLocalQuickLaunchTarget(target))
        {
            std::wstring error;
            quickLaunchViewModel_.Status(::Osmium::Core::LaunchLocalExecutable(path, nullptr, nullptr, &error) ? L"Application launched." : error);
            return;
        }
        if (!remoteSessions_ || remoteConnectViewModel_.IsConnecting() || remoteSessions_->HasActiveSessions())
        {
            quickLaunchViewModel_.Status(L"Close the current remote session first.");
            return;
        }
        if (!BeginQuickLaunch(QuickLaunchOperation::Launch, target)) return;
        try
        {
            signaling_->SendQuickLaunchStartRequest(pendingQuickLaunch_->Id, target, appId, path, name);
            quickLaunchViewModel_.Status(L"Waiting for remote application...");
        }
        catch (...)
        {
            CompleteQuickLaunch(L"Could not send launch request.");
        }
    }

    void App::HandleQuickLaunchStartResponse(winrt::Windows::Data::Json::JsonObject const& message)
    {
        if (!MatchesQuickLaunch(QuickLaunchOperation::Launch, message)) return;
        if (!message.GetNamedBoolean(L"ok", false))
        {
            CompleteQuickLaunch(message.GetNamedString(L"reason", L"Launch failed.")); return;
        }
        const auto status = message.GetNamedString(L"status", L"");
        if (status == L"launching")
        {
            quickLaunchViewModel_.Status(L"Waiting for application readiness..."); return;
        }
        if (status != L"ready") return;
        const auto target = pendingQuickLaunch_->Target;
        if (!remoteSessions_ || remoteConnectViewModel_.IsConnecting() || remoteSessions_->HasActiveSessions())
        {
            CancelQuickLaunch(L"Another remote session is active.");
            return;
        }
        CompleteQuickLaunch(L"Application ready. Connecting...");
        remoteConnectViewModel_.TargetDeviceId(target);
        remoteConnectViewModel_.AccessCode(L"");
        remoteConnectViewModel_.ViewOnly(false);
        remoteConnectViewModel_.RelayOnly(false);
        window_.NavigateTo(L"RemoteConnect");
        ConnectSelectedDevice();
    }

    void App::HandleAccountAction(winrt::hstring const& action)
    {
        if (action == L"SignIn") SignIn();
        else if (action == L"SendRegistrationCode") SendRegistrationCode();
        else if (action == L"CompleteRegistration") CompleteRegistration();
        else if (action == L"SignInWithKey") SignInWithKey();
        else if (action == L"VerifyTwoFa") VerifyTwoFa();
        else if (action == L"StartTwoFaSetup") StartTwoFaSetup();
        else if (action == L"ConfirmTwoFaSetup") ConfirmTwoFaSetup();
        else if (action == L"RemoveTwoFa") RemoveTwoFa();
        else if (action == L"SendLoginKeyCreationCode") SendLoginKeyCreationCode();
        else if (action == L"CreateLoginKey") CreateLoginKey();
        else if (action == L"DeleteLoginKey") DeleteLoginKey();
        else if (action == L"StartQrLogin") StartQrLogin();
        else if (action == L"CancelQrLogin") CancelQrLogin();
        else if (action == L"LookupRecovery") LookupRecovery();
        else if (action == L"SendPasswordResetCode") SendPasswordResetCode();
        else if (action == L"SendRecoveryLoginCode") SendRecoveryLoginCode();
        else if (action == L"ConfirmPasswordReset") ConfirmPasswordReset();
        else if (action == L"ConfirmRecoveryLogin") ConfirmRecoveryLogin();
        else if (action == L"SignOut") SignOut();
        else if (action == L"UpdateAccountProfile") UpdateAccountProfile();
        else if (action == L"RefreshBlacklist") RefreshBlacklist();
        else if (action == L"RemoveBlacklistUser") RemoveBlacklistUser();
        else if (action == L"RefreshAccountHistory") RefreshAccountHistory();
        else if (action == L"RefreshNativeAccountStatus") RefreshNativeAccountStatus();
        else if (action == L"SendEmailChangeCode") SendEmailChangeCode();
        else if (action == L"ConfirmEmailChange") ConfirmEmailChange();
        else if (action == L"SendPasswordSetupCode") SendPasswordSetupCode();
        else if (action == L"ConfirmPasswordSetup") ConfirmPasswordSetup();
        else if (action == L"SendRecoveryEmailCode") SendRecoveryEmailCode();
        else if (action == L"ConfirmRecoveryEmail") ConfirmRecoveryEmail();
        else if (action == L"RemoveRecoveryEmail") RemoveRecoveryEmail();
        else if (action == L"SendAccountLockCode") SendAccountLockCode();
        else if (action == L"LockAccount") LockAccount();
        else if (action == L"UnlockAccount") UnlockAccount();
        else if (action == L"BindOAuthProvider") BindOAuthProvider();
        else if (action == L"UnbindOAuthProvider") UnbindOAuthProvider();
        else if (action == L"NavigateSettings") window_.NavigateTo(L"Settings");
        else if (action == L"OAuth:google") SignInWithOAuth(L"google");
        else if (action == L"OAuth:qq") SignInWithOAuth(L"qq");
        else if (action == L"OAuth:wechat") SignInWithOAuth(L"wechat");
    }

    void App::HandleSettingsAction(winrt::hstring const& action)
    {
        if (action == L"CheckForUpdates") CheckForUpdates();
        else if (action == L"RegenerateAccessCode") RegenerateAccessCode();
        else if (action == L"InstallService") RunServiceInstaller(true);
        else if (action == L"UninstallService") RunServiceInstaller(false);
        else if (action == L"ChoosePrivacyWallpaper") ChoosePrivacyWallpaper();
        else if (action == L"ResetPrivacyWallpaper") ResetPrivacyWallpaper();
        else if (action == L"SavePreferences") SavePreferences();
        else if (action == L"ShowCachedWallpaper") ShowCachedWallpaper();
        else if (action == L"DeleteCachedWallpaper") DeleteCachedWallpaper();
        else if (action == L"SaveShellCredential") SaveShellCredential();
        else if (action == L"LoadShellCredential") LoadShellCredential();
        else if (action == L"ClearLogs") ClearLogs();
        else if (action == L"WakeDevice") WakeDevice();
    }

    void App::HandleFileTransferAction(winrt::hstring const& action)
    {
        if (action == L"RefreshWorkspace") RefreshWorkspace();
        else if (action == L"OpenWorkspaceSelection") OpenWorkspaceSelection();
        else if (action == L"CreateWorkspaceFolder") CreateWorkspaceFolder();
        else if (action == L"UploadWorkspaceFile") UploadWorkspaceFile();
        else if (action == L"CancelFileTransfers" && fileWorkspaceQueue_)
        {
            fileWorkspaceQueue_->Cancel();
            RefreshFileWorkspaceQueue();
        }
        else if (action == L"ClearFileTransfers" && fileWorkspaceQueue_)
        {
            fileWorkspaceQueue_->ClearFinished();
            RefreshFileWorkspaceQueue();
        }
    }

    void App::HandleTouchLayoutsAction(winrt::hstring const& action)
    {
        if (action == L"RefreshTouchLayouts") LoadTouchLayouts(true);
        else if (action == L"PreviousTouchLayouts") LoadTouchLayouts(false, false);
        else if (action == L"NextTouchLayouts") LoadTouchLayouts(false, true);
        else if (action == L"ImportSelectedTouchLayout") ImportSelectedTouchLayout();
    }

    void App::HandleQuickLaunchAction(winrt::hstring const& action)
    {
        if (action == L"Cancel")
        {
            CancelQuickLaunch(L"Request canceled."); return;
        }
        if (pendingQuickLaunch_) return;
        if (action == L"Local" || action == L"Selected")
        {
            if (action == L"Selected" && selectedAccountDevice_.empty())
            {
                quickLaunchViewModel_.Status(L"Select an account device on the remote connect page first.");
                return;
            }
            quickLaunchViewModel_.SelectedEntry(nullptr);
            quickLaunchViewModel_.BrowserEntries().Clear();
            quickLaunchViewModel_.TargetDeviceId(action == L"Local" ? deviceId_ : selectedAccountDevice_);
            quickLaunchViewModel_.Path(L"");
            quickLaunchViewModel_.ParentPath(L"");
            BrowseQuickLaunchDirectory();
        }
        else if (action == L"Browse") BrowseQuickLaunchDirectory();
        else if (action == L"Up")
        {
            quickLaunchViewModel_.Path(quickLaunchViewModel_.ParentPath());
            BrowseQuickLaunchDirectory();
        }
        else if (action == L"Drives")
        {
            quickLaunchViewModel_.Path(L""); BrowseQuickLaunchDirectory();
        }
        else if (action == L"Open")
        {
            auto entry = quickLaunchViewModel_.SelectedEntry();
            if (!entry || entry.DeviceId() != QuickLaunchTarget()) return;
            quickLaunchViewModel_.Path(entry.Path());
            if (entry.IsDirectory()) BrowseQuickLaunchDirectory(); else ValidateQuickLaunchPath();
        }
        else if (action == L"Validate") ValidateQuickLaunchPath();
        else if (action == L"Launch") StartQuickLaunch(QuickLaunchTarget(), L"", std::wstring(quickLaunchViewModel_.Path()), std::wstring(quickLaunchViewModel_.AppName()));
        else if (action == L"LaunchSaved")
        {
            if (auto entry = quickLaunchViewModel_.SelectedApp())
                StartQuickLaunch(std::wstring(entry.DeviceId()), std::wstring(entry.Id()), std::wstring(entry.Path()), std::wstring(entry.Name()));
        }
        else if (action == L"Save") AddQuickLaunchApp();
        else if (action == L"Refresh") RefreshQuickLaunchApps();
        else if (action == L"Delete") DeleteQuickLaunchApp();
    }

    void App::CheckForUpdates()
    {
        if (checkingForUpdates_) return;
        checkingForUpdates_ = true;
        settingsViewModel_.UpdateStatus(L"Checking for updates…");
        settingsViewModel_.UpdateInstallerLinkVisibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
        settingsViewModel_.UpdatePortableLinkVisibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);

        auto endpoint = settingsModel_.SignalingServerUrl();
        if (endpoint.starts_with(L"wss://")) endpoint.replace(0, 6, L"https://");
        else if (endpoint.starts_with(L"ws://")) endpoint.replace(0, 5, L"http://");
        while (!endpoint.empty() && endpoint.back() == L'/') endpoint.pop_back();
#if defined(_M_ARM64)
        constexpr std::wstring_view architecture = L"arm64";
#else
        constexpr std::wstring_view architecture = L"x64";
#endif
        const auto version = ::Osmium::Core::AppVersionInfo::Current();
        const std::wstring architectureValue(architecture);
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        std::thread([weak = get_weak(), dispatcher, endpoint = std::move(endpoint), version, architectureValue]
                    {
                        std::optional<::Osmium::Update::WindowsRelease> release;
                        std::wstring failure;
                        try
                        {
                            const auto envelope = ::Osmium::Update::CheckForWindowsUpdate(endpoint, architectureValue, version);
                            if (envelope)
                            {
                                release = ::Osmium::Update::VerifyEnvelope(*envelope, architectureValue);
                                const auto installedVersion = ::Osmium::Core::AppVersionInfo::ParseFourPart(version);
                                const auto availableVersion = ::Osmium::Core::AppVersionInfo::ParseFourPart(release->Version);
                                if (!installedVersion || !availableVersion || *availableVersion <= *installedVersion) release.reset();
                            }
                        }
                        catch (std::exception const& error)
                        {
                            failure = winrt::to_hstring(error.what()).c_str();
                        }
                        catch (...)
                        {
                            failure = L"The update check failed.";
                        }

                        if (!dispatcher) return;
                        dispatcher.TryEnqueue([weak, release = std::move(release), failure = std::move(failure)]() mutable
                                              {
                                                  if (auto self = weak.get())
                                                  {
                                                      self->checkingForUpdates_ = false;
                                                      if (!failure.empty())
                                                      {
                                                          self->settingsViewModel_.UpdateStatus(failure);
                                                          return;
                                                      }
                                                      if (!release)
                                                      {
                                                          self->settingsViewModel_.UpdateStatus(L"Osmium is up to date.");
                                                          return;
                                                      }

                                                      std::wstring status = L"Version " + release->Version + L" is available.";
                                                      if (!release->Build.empty()) status += L"\n" + release->Build;
                                                      self->settingsViewModel_.UpdateStatus(status);
                                                      if (!release->Archive.Urls.empty())
                                                      {
                                                          self->settingsViewModel_.UpdatePortableLinkUri(winrt::Windows::Foundation::Uri(release->Archive.Urls.front()));
                                                          self->settingsViewModel_.UpdatePortableLinkVisibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
                                                      }
                                                  }
                                              });
                    }).detach();
    }

    void App::RefreshConnectCooldown(bool refreshLabel)
    {
        if (!remoteConnectViewModel_) return;
        const auto remainingMs = remoteSessions_ ? remoteSessions_->RemainingConnectCooldownMs() : 0;
        const auto seconds = static_cast<int32_t>((static_cast<std::int64_t>(remainingMs) + 999) / 1000);
        if (!refreshLabel && remoteConnectViewModel_.ConnectCooldownSeconds() == seconds) return;
        remoteConnectViewModel_.ConnectCooldownSeconds(seconds);
        using ::Osmium::Core::LocalizationService;
        if (refreshLabel)
        {
            remoteConnectViewModel_.DeviceDetailsButtonText(LocalizationService::GetString(L"Peer_DeviceDetails"));
            if (settingsViewModel_)
            {
                settingsViewModel_.ShowSameAccountDevicesLabel(LocalizationService::GetString(L"Set_ShowSidebarDevices"));
                settingsViewModel_.ShowLocalDeviceLabel(LocalizationService::GetString(L"Set_ShowLocalDevice"));
            }
            if (window_) window_.RefreshNavigationLabels();
        }
        if (seconds > 0)
        {
            const std::array arguments{ std::to_wstring(seconds) };
            const auto label = LocalizationService::Format(L"Assist_ConnectCooldownFmt", arguments);
            remoteConnectViewModel_.ConnectButtonText(label == L"Assist_ConnectCooldownFmt" ? L"Wait " + arguments[0] + L"s" : label);
        }
        else
        {
            const auto label = LocalizationService::GetString(L"Assist_ConnectBtn");
            remoteConnectViewModel_.ConnectButtonText(label == L"Assist_ConnectBtn" ? L"Connect" : label);
        }
    }

    void App::ConnectSelectedDevice()
    {
        RefreshConnectCooldown();
        if (!remoteConnectViewModel_.CanConnect()) return;
        if (!remoteSessions_)
        {
            remoteConnectViewModel_.Status(L"The signaling service is not ready.");
            return;
        }
        const auto target = ::Osmium::Core::DeviceIdentity::NormalizeDeviceId(remoteConnectViewModel_.TargetDeviceId());
        if (target.empty())
        {
            remoteConnectViewModel_.Status(L"Enter a valid device ID.");
            return;
        }
        const std::wstring code(remoteConnectViewModel_.AccessCode());
        const bool viewOnly = remoteConnectViewModel_.ViewOnly(), relayOnly = remoteConnectViewModel_.RelayOnly();
        remoteConnectViewModel_.IsConnecting(true);
        remoteConnectViewModel_.Status(L"Preparing remote connection...");
        connectCancelRequested_ = false;
        activeConnectSessionId_.clear();
        const auto dispatcher = window_.DispatcherQueue();
        if (connectWorker_.joinable()) connectWorker_.join();
        connectWorker_ = std::jthread([weak = get_weak(), dispatcher, target, code, viewOnly, relayOnly](std::stop_token stop)
                                      {
                                          ::Osmium::Core::RemoteConnectResult result;
                                          try
                                          {
                                              winrt::init_apartment(winrt::apartment_type::multi_threaded);
                                              if (auto app = weak.get(); app && !stop.stop_requested())
                                              {
                                                  result = app->remoteSessions_->Connect(target, code, viewOnly, relayOnly);
                                                  if (stop.stop_requested() && result.accepted) app->remoteSessions_->Cancel(result.sessionId);
                                              }
                                              winrt::uninit_apartment();
                                          }
                                          catch (...)
                                          {
                                              result.message = L"Could not start the remote connection.";
                                          }
                                          dispatcher.TryEnqueue([weak, result = std::move(result)]
                                                                {
                                                                    auto app = weak.get();
                                                                    if (!app || app->exiting_) return;
                                                                    app->activeConnectSessionId_ = result.sessionId;
                                                                    if (!result.accepted || !app->remoteSessions_->HasClientSession(result.sessionId))
                                                                    {
                                                                        app->activeConnectSessionId_.clear();
                                                                        app->remoteConnectViewModel_.IsConnecting(false);
                                                                        app->remoteConnectViewModel_.Status(result.accepted ? app->remoteSessions_->LastState() : result.message);
                                                                        return;
                                                                    }
                                                                    if (app->connectCancelRequested_) app->remoteSessions_->Cancel(result.sessionId);
                                                                    else app->remoteConnectViewModel_.Status(app->remoteSessions_->LastState());
                                                                });
                                      });
    }

    void App::CancelClientConnect()
    {
        connectCancelRequested_ = true;
        remoteConnectViewModel_.Status(L"Cancelling connection...");
        if (remoteSessions_ && !activeConnectSessionId_.empty()) remoteSessions_->Cancel(activeConnectSessionId_);
        else connectWorker_.request_stop();
        CloseRemoteSessionWindow();
    }

    void App::RefreshRecentSessions()
    {
        auto entries = remoteConnectViewModel_.RecentSessions();
        entries.Clear();
        for (auto const& session : settingsModel_.RecentSessions)
            entries.Append(winrt::Osmium::ViewModels::RemoteDeviceEntry(session.DeviceId,
                                                                        session.DisplayName() + L" · " + session.FormattedId(), session.Remark.value_or(L""), false));
    }

    void App::RememberRemoteSession(std::wstring const& id)
    {
        try
        {
            const ::Osmium::Core::SettingsService service(::Osmium::Core::ExecutableDirectory());
            auto preferences = service.ReadSettings();
            auto& sessions = preferences.RecentSessions;
            auto it = std::ranges::find(sessions, id, &::Osmium::Core::RecentSessionRecord::DeviceId);
            ::Osmium::Core::RecentSessionRecord entry;
            if (it != sessions.end())
            {
                entry = std::move(*it); sessions.erase(it);
            }
            entry.DeviceId = id;
            entry.LastConnectedAt = winrt::clock::now();
            for (auto const& device : remoteConnectViewModel_.AccountDevices())
                if (device.DeviceId() == id)
                {
                    entry.Alias = device.Name(); break;
                }
            sessions.insert(sessions.begin(), std::move(entry));
            if (sessions.size() > 50) sessions.resize(50);
            service.SaveSettings(preferences);
            settingsModel_.RecentSessions = std::move(sessions);
            RefreshRecentSessions();
        }
        catch (...)
        {
        }
    }

    void App::ModifyRecentSessions(winrt::hstring const& action)
    {
        try
        {
            const ::Osmium::Core::SettingsService service(::Osmium::Core::ExecutableDirectory());
            auto preferences = service.ReadSettings();
            auto& sessions = preferences.RecentSessions;
            if (action == L"ClearRecent") sessions.clear();
            else
            {
                auto selected = remoteConnectViewModel_.SelectedRecentSession();
                if (!selected) return;
                const std::wstring id(selected.DeviceId());
                auto it = std::ranges::find(sessions, id, &::Osmium::Core::RecentSessionRecord::DeviceId);
                if (it == sessions.end()) return;
                if (action == L"RemoveRecent") sessions.erase(it);
                else
                {
                    const std::wstring remark(remoteConnectViewModel_.RenameName());
                    it->Remark = remark.empty() ? std::nullopt : std::optional<std::wstring>(remark);
                }
            }
            service.SaveSettings(preferences);
            settingsModel_.RecentSessions = std::move(sessions);
            RefreshRecentSessions();
        }
        catch (...)
        {
            remoteConnectViewModel_.Status(L"Could not save recent sessions.");
        }
    }

    void App::OnAccountAuthenticated()
    {
        if (signaling_ && account_) signaling_->UpdateAuthToken(account_->CurrentLtoken());
        UpdateQuickLaunchPolicy();
        if (account_ && account_->IsLoggedIn())
        {
            RefreshAccountDevices();
            RefreshLoginKeys();
            RefreshQuickLaunchApps();
            RefreshBlacklist();
            RefreshAccountHistory();
        }
    }

    void App::CloseRemoteSessionWindow() noexcept
    {
        if (remoteSessionWindow_)
        {
            try
            {
                remoteSessionWindow_.Close();
            }
            catch (...)
            {
            }
            remoteSessionWindow_ = nullptr;
        }
    }

    void App::RequestExit()
    {
        if (exiting_) return;
        exiting_ = true;
        activationRevoker_.revoke();
        connectWorker_.request_stop();
        if (connectWorker_.joinable()) connectWorker_.join();
        CloseRemoteSessionWindow();
        if (remoteSessions_) remoteSessions_->StopClientSessions();
        if (captchaPresenter_) captchaPresenter_->CloseAll();
        if (clipboardSyncTimer_) clipboardSyncTimer_.Stop();
        if (uiStateTimer_) uiStateTimer_.Stop();
        CloseAnnouncementWindow();
        CancelQuickLaunch(L"Application exiting.");
        qrWorker_.request_stop();
        if (qrWorker_.joinable()) qrWorker_.join();
        qrWorker_.request_stop();
        if (qrWorker_.joinable()) qrWorker_.join();
        if (fileWorkspaceQueue_)
        {
            fileWorkspaceQueue_->Cancel(); fileWorkspaceQueue_->Shutdown();
        }
        for (auto& worker : portMappingWorkers_) worker.request_stop();
        portMappingWorkers_.clear();
        RemoveTrayIcon();
        if (taskbarFlash_) taskbarFlash_->Clear();
        if (quickLaunchHost_) quickLaunchHost_->Stop();
        if (signaling_) signaling_->Stop();
        if (remoteSessions_) remoteSessions_->StopHostSessions();
        if (engine_) engine_->StopClientSession();
        try
        {
            window_.Close();
        }
        catch (...)
        {
        }
        try
        {
            winrt::Microsoft::UI::Xaml::Application::Current().Exit();
        }
        catch (...)
        {
        }
    }

    void App::ShowMainWindow()
    {
        if (exiting_ || !window_) return;
        const auto appWindow = window_.AppWindow();
        if (auto presenter = appWindow.Presenter().try_as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>();
            presenter && presenter.State() == winrt::Microsoft::UI::Windowing::OverlappedPresenterState::Minimized)
            presenter.Restore();
        appWindow.Show();
        window_.Activate();
    }

    void App::RemoveTrayIcon() noexcept
    {
        if (!trayIcon_) return;
        const auto tray = std::exchange(trayIcon_, nullptr);
        winrt::get_self<winrt::Osmium::UI::Shell::implementation::NotifyIconXamlHostWindow>(tray)->Remove();
    }

    void App::RequestServiceAutoStart(bool enabled, ::Osmium::Core::SettingsService const& settings)
    {
        try
        {
            if (enabled)
            {
                if (account_) account_->StageServiceSessionForElevation();
                settings.StageServiceIdentityForElevation();
            }
        }
        catch (...)
        {
            settingsViewModel_.ServiceAutoStart(::Osmium::Core::IsServiceAutoStartEnabled());
            accountViewModel_.AccountStatus(L"Could not stage the account identity for the background host.");
            return;
        }
        const auto dataDirectory = settings.DataDirectory();
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(enabled ? L"Enabling the background host…" : L"Disabling the background host…");
        std::thread([weak = get_weak(), dispatcher, enabled, dataDirectory]
                    {
                        bool success = false;
                        try
                        {
                            success = enabled ? ::Osmium::Core::EnableServiceAutoStart(dataDirectory) :
                                ::Osmium::Core::DisableServiceAutoStart();
                        }
                        catch (...)
                        {
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, success, enabled]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      const bool active = ::Osmium::Core::IsServiceAutoStartEnabled();
                                                                      app->settingsViewModel_.ServiceAutoStart(active);
                                                                      app->accountViewModel_.AccountStatus(success ? L"Background host setting updated" :
                                                                                                           L"Could not update the background host setting");
                                                                  }
                                                              });
                    }).detach();
    }

    void App::StartQrLogin()
    {
        try
        {
            InitializeAccount();
        }
        catch (winrt::hresult_error const& error)
        {
            accountViewModel_.QrStatus(error.message()); return;
        }
        qrWorker_.request_stop();
        if (qrWorker_.joinable()) qrWorker_.join();
        qrId_.clear();
        qrPollSecret_.clear();
        accountViewModel_.QrImageSource(nullptr);
        accountViewModel_.QrImageVisibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
        accountViewModel_.QrStatus(L"Creating a sign-in QR code…");
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        qrWorker_ = std::jthread([weak = get_weak(), dispatcher](std::stop_token stopToken)
                                 {
                                     auto app = weak.get();
                                     if (!app) return;
                                     try
                                     {
                                         const auto created = app->account_->CreateQrLogin();
                                         if (stopToken.stop_requested()) return;
                                         if (!created.ok || !created.data || created.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
                                         {
                                             if (dispatcher) dispatcher.TryEnqueue([weak, code = created.code]
                                                                                   {
                                                                                       if (auto target = weak.get()) target->accountViewModel_.QrStatus(L"Could not create QR sign-in session (" + std::to_wstring(code) + L")");
                                                                                   });
                                             return;
                                         }
                                         const auto session = created.data.GetObject();
                                         const auto qrUrl = session.GetNamedString(L"qr_url", L"");
                                         const auto pollUrl = session.GetNamedString(L"poll_url", L"");
                                         const auto qrId = session.GetNamedString(L"qr_id", L"");
                                         const auto pollSecret = session.GetNamedString(L"poll_secret", L"");
                                         const int pollInterval = session.HasKey(L"poll_interval_ms")
                                             ? static_cast<int>(session.GetNamedNumber(L"poll_interval_ms")) : 1500;
                                         const int expiresIn = session.HasKey(L"expires_in")
                                             ? static_cast<int>(session.GetNamedNumber(L"expires_in")) : 180;
                                         if (qrUrl.empty() || pollUrl.empty() || qrId.empty() || pollSecret.empty())
                                         {
                                             if (dispatcher) dispatcher.TryEnqueue([weak]
                                                                                   {
                                                                                       if (auto target = weak.get()) target->accountViewModel_.QrStatus(L"The QR sign-in response was incomplete.");
                                                                                   });
                                             return;
                                         }
                                         if (dispatcher) dispatcher.TryEnqueue([weak, qrUrl, qrId, pollSecret]
                                                                               {
                                                                                   if (auto target = weak.get())
                                                                                   {
                                                                                       target->qrId_ = qrId;
                                                                                       target->qrPollSecret_ = pollSecret;
                                                                                       target->accountViewModel_.QrImageSource(::Osmium::Core::CreateQrCodeBitmap(qrUrl, 416));
                                                                                       target->accountViewModel_.QrImageVisibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
                                                                                       target->accountViewModel_.QrStatus(L"Scan this code with your phone to sign in.");
                                                                                   }
                                                                               });
                                         const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(std::clamp(expiresIn, 15, 600));
                                         const auto interval = std::chrono::milliseconds(std::clamp(pollInterval, 1000, 4000));
                                         int networkErrors = 0;
                                         while (!stopToken.stop_requested() && std::chrono::steady_clock::now() < deadline)
                                         {
                                             for (auto elapsed = std::chrono::milliseconds(0); elapsed < interval && !stopToken.stop_requested();
                                                  elapsed += std::chrono::milliseconds(100)) std::this_thread::sleep_for(std::chrono::milliseconds(100));
                                             if (stopToken.stop_requested()) return;
                                             const auto status = app->account_->PollQrLoginStatus(pollUrl, pollSecret);
                                             if (status.code == ::Osmium::Core::OsmiumErrorCode::NetworkError)
                                             {
                                                 if (++networkErrors >= 6)
                                                 {
                                                     if (dispatcher) dispatcher.TryEnqueue([weak]
                                                                                           {
                                                                                               if (auto target = weak.get()) target->accountViewModel_.QrStatus(L"QR sign-in expired after repeated network errors.");
                                                                                           });
                                                     return;
                                                 }
                                                 continue;
                                             }
                                             networkErrors = 0;
                                             if (!status.ok || !status.data || status.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
                                             {
                                                 if (dispatcher) dispatcher.TryEnqueue([weak, code = status.code]
                                                                                       {
                                                                                           if (auto target = weak.get()) target->accountViewModel_.QrStatus(L"QR sign-in expired (" + std::to_wstring(code) + L")");
                                                                                       });
                                                 return;
                                             }
                                             const auto data = status.data.GetObject();
                                             const auto state = data.GetNamedString(L"state", L"");
                                             if (state == L"scanned" || state == L"awaiting_confirm")
                                             {
                                                 const auto message = state == L"scanned" ? L"QR scanned; waiting for confirmation…" : L"Confirm sign-in on your phone…";
                                                 if (dispatcher) dispatcher.TryEnqueue([weak, message]
                                                                                       {
                                                                                           if (auto target = weak.get()) target->accountViewModel_.QrStatus(message);
                                                                                       });
                                             }
                                             else if (state == L"confirmed")
                                             {
                                                 const bool applied = app->account_->ApplyQrLoginSession(data);
                                                 if (dispatcher) dispatcher.TryEnqueue([weak, applied]
                                                                                       {
                                                                                           if (auto target = weak.get())
                                                                                           {
                                                                                               target->accountViewModel_.QrStatus(applied ? L"QR sign-in succeeded." : L"QR sign-in returned an invalid session.");
                                                                                               target->accountViewModel_.QrImageVisibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
                                                                                               target->qrId_.clear(); target->qrPollSecret_.clear();
                                                                                               if (applied)
                                                                                               {
                                                                                                   target->OnAccountAuthenticated();
                                                                                               }
                                                                                           }
                                                                                       });
                                                 return;
                                             }
                                             else if (state == L"cancelled" || state == L"expired")
                                             {
                                                 if (dispatcher) dispatcher.TryEnqueue([weak]
                                                                                       {
                                                                                           if (auto target = weak.get()) target->accountViewModel_.QrStatus(L"QR sign-in was cancelled or expired.");
                                                                                       });
                                                 return;
                                             }
                                         }
                                         if (!stopToken.stop_requested() && dispatcher) dispatcher.TryEnqueue([weak]
                                                                                                              {
                                                                                                                  if (auto target = weak.get()) target->accountViewModel_.QrStatus(L"QR sign-in expired.");
                                                                                                              });
                                     }
                                     catch (std::exception const& error)
                                     {
                                         if (dispatcher) dispatcher.TryEnqueue([weak, message = std::string(error.what())]
                                                                               {
                                                                                   if (auto target = weak.get()) target->accountViewModel_.QrStatus(winrt::to_hstring(message));
                                                                               });
                                     }
                                 });
    }

    void App::CancelQrLogin()
    {
        qrWorker_.request_stop();
        if (qrWorker_.joinable()) qrWorker_.join();
        if (account_ && !qrId_.empty() && !qrPollSecret_.empty())
        {
            try
            {
                account_->CancelQrLogin(qrId_, qrPollSecret_);
            }
            catch (...)
            {
            }
        }
        qrId_.clear();
        qrPollSecret_.clear();
        accountViewModel_.QrImageSource(nullptr);
        accountViewModel_.QrImageVisibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
        accountViewModel_.QrStatus(L"QR sign-in cancelled.");
    }

    void App::RunServiceInstaller(bool install)
    {
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        settingsViewModel_.SystemServiceStatus(install ? L"Installing the Windows service…" : L"Removing the Windows service…");
        std::thread([weak = get_weak(), dispatcher, install]
                    {
                        const bool success = ::Osmium::Core::RunElevatedCommand(
                            install ? L"--install-service" : L"--uninstall-service");
                        if (dispatcher) dispatcher.TryEnqueue([weak, install, success]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      bool running = false;
                                                                      try
                                                                      {
                                                                          if (app->engine_) running = app->engine_->IsSystemServiceRunning();
                                                                      }
                                                                      catch (...)
                                                                      {
                                                                      }
                                                                      app->settingsViewModel_.SystemServiceStatus(success
                                                                                                                  ? (running ? L"Windows service is installed and running" : L"Windows service installation completed")
                                                                                                                  : L"Windows service operation failed or was cancelled");
                                                                  }
                                                              });
                    }).detach();
    }

    void App::HandleRemotePowerMessage(winrt::Windows::Data::Json::JsonObject const& message)
    {
        if (!remotePower_) return;
        const auto type = message.GetNamedString(L"type", L"");
        const auto readString = [&message](wchar_t const* key)
            {
                return message.HasKey(key) && message.GetNamedValue(key).ValueType() ==
                    winrt::Windows::Data::Json::JsonValueType::String
                    ? std::wstring(message.GetNamedString(key)) : std::wstring{};
            };
        if (type == L"power_command")
        {
            ::Osmium::Core::RemotePowerCommand command;
            command.commandId = readString(L"commandId");
            command.action = readString(L"action");
            command.requesterUserId = readString(L"requesterUserId");
            command.requesterDeviceId = readString(L"requesterDeviceId");
            command.requesterDeviceName = readString(L"requesterDeviceName");
            if (message.HasKey(L"delaySeconds") && message.GetNamedValue(L"delaySeconds").ValueType() ==
                winrt::Windows::Data::Json::JsonValueType::Number)
                command.delaySeconds = static_cast<int>(message.GetNamedNumber(L"delaySeconds"));
            remotePower_->HandlePowerCommand(command);
        }
        else if (type == L"power_wol_relay")
        {
            ::Osmium::Core::RemotePowerWolRelay relay;
            relay.commandId = readString(L"commandId");
            relay.requesterUserId = readString(L"requesterUserId");
            relay.requesterDeviceId = readString(L"requesterDeviceId");
            relay.targetDeviceId = readString(L"targetDeviceId");
            relay.targetDeviceName = readString(L"targetDeviceName");
            const auto readArray = [&message](wchar_t const* key, std::vector<std::wstring>& output)
                {
                    if (!message.HasKey(key) || message.GetNamedValue(key).ValueType() !=
                        winrt::Windows::Data::Json::JsonValueType::Array) return;
                    for (auto const& value : message.GetNamedArray(key))
                        if (value.ValueType() == winrt::Windows::Data::Json::JsonValueType::String)
                            output.emplace_back(value.GetString());
                };
            readArray(L"macs", relay.macs);
            readArray(L"broadcasts", relay.broadcasts);
            remotePower_->HandleWolRelay(relay);
        }
    }

    void App::QueueAnnouncements(std::vector<::Osmium::Core::ServerAnnouncement> announcements)
    {
        if (exiting_) return;
        const auto& dismissed = settingsModel_.DismissedAnnouncementIds;
        for (auto& announcement : announcements)
        {
            if (announcement.id.empty() || announcement.title.empty()) continue;
            if (std::ranges::find(dismissed, announcement.id) == dismissed.end() &&
                queuedAnnouncementIds_.insert(announcement.id).second)
                pendingAnnouncements_.push_back(std::move(announcement));
        }
        ShowNextAnnouncement();
    }

    void App::HandleAnnouncementMessage(winrt::Windows::Data::Json::JsonObject const& message)
    {
        if (message.GetNamedString(L"type", L"") != L"announcement_push" || !message.HasKey(L"announcements") ||
            message.GetNamedValue(L"announcements").ValueType() != winrt::Windows::Data::Json::JsonValueType::Array) return;
        std::vector<::Osmium::Core::ServerAnnouncement> announcements;
        for (auto const& value : message.GetNamedArray(L"announcements"))
            if (value.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                announcements.push_back(::Osmium::Core::ServerAnnouncement::FromJson(value.GetObject()));
        QueueAnnouncements(std::move(announcements));
    }

    void App::UpdateQuickLaunchPolicy()
    {
        if (!quickLaunchHost_) return;
        const auto user = !quickLaunchSigningOut_ && account_ && account_->IsLoggedIn() && !account_->IsLocked() ? account_->UserId() : std::wstring{};
        quickLaunchHost_->UpdatePolicy(user, std::wstring(deviceId_), settingsModel_.HostAllowQuickLaunch, settingsModel_.AllowRemoteControl);
    }

    void App::HandleQuickLaunchMessage(winrt::Windows::Data::Json::JsonObject const& message)
    {
        if (!quickLaunchHost_ || exiting_) return;
        try
        {
            UpdateQuickLaunchPolicy();
            quickLaunchHost_->HandleMessage(message);
        }
        catch (...)
        {
        }
    }

    void App::ShowNextAnnouncement()
    {
        if (exiting_ || announcementWindow_ || pendingAnnouncements_.empty() ||
            (remoteSessions_ && remoteSessions_->HasActiveSessions())) return;
        auto announcement = std::move(pendingAnnouncements_.front());
        pendingAnnouncements_.pop_front();
        using winrt::Osmium::UI::Xaml::View::Windows::ServerAnnouncementWindow;
        try
        {
            announcementWindow_ = ServerAnnouncementWindow{};
            const auto content = window_.Content().try_as<winrt::Microsoft::UI::Xaml::FrameworkElement>();
            const auto theme = content ? content.ActualTheme() : winrt::Microsoft::UI::Xaml::ElementTheme::Default;
            announcementWindow_.Configure(announcement.title, announcement.content, announcement.important, announcement.closeDelaySec, theme);
            announcementWindow_.Closed([weak = get_weak(), id = announcement.id](auto const& sender, auto const&)
            {
                const auto app = weak.get();
                const auto closed = sender.template try_as<ServerAnnouncementWindow>();
                if (!app || !closed || app->announcementWindow_ != closed) return;
                app->announcementWindow_ = nullptr;
                app->queuedAnnouncementIds_.erase(id);
                if (app->exiting_ || !closed.CompletedByUser()) return;
                auto& dismissed = app->settingsModel_.DismissedAnnouncementIds;
                dismissed.push_back(id);
                if (dismissed.size() > 100) dismissed.erase(dismissed.begin(), dismissed.end() - 100);
                try
                {
                    const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
                    settings.SaveSettings(app->settingsModel_);
                }
                catch (...)
                {
                    OutputDebugStringW(L"Osmium could not save the dismissed announcement.\r\n");
                }
            });
            announcementWindow_.Activate();
        }
        catch (...)
        {
            CloseAnnouncementWindow();
            queuedAnnouncementIds_.erase(announcement.id);
            OutputDebugStringW(L"Osmium could not show the server announcement.\r\n");
        }
    }

    void App::CloseAnnouncementWindow() noexcept
    {
        const auto window = std::exchange(announcementWindow_, nullptr);
        if (!window) return;
        try
        {
            window.ForceClose();
        }
        catch (...)
        {
        }
    }

    winrt::fire_and_forget App::ShowIncomingSessionApproval(std::wstring deviceName, std::wstring deviceId,
                                                            std::shared_ptr<std::promise<bool>> result)
    {
        auto self = get_strong();
        bool accepted = false;
        try
        {
            accepted = co_await self->window_.ConfirmRemoteSessionAsync(L"Allow " + deviceName + L" (" + deviceId + L") to connect?");
        }
        catch (...)
        {
        }
        try
        {
            result->set_value(accepted);
        }
        catch (...)
        {
        }
    }

    winrt::fire_and_forget App::ShowPortMappingApproval(std::wstring address, int port,
                                                        std::shared_ptr<std::promise<bool>> result)
    {
        auto self = get_strong();
        bool accepted = false;
        try
        {
            accepted = co_await self->window_.ConfirmPortMappingAsync(L"Allow a remote peer to connect to " + address + L":" + std::to_wstring(port) + L" on this device?");
        }
        catch (...)
        {
        }
        try
        {
            result->set_value(accepted);
        }
        catch (...)
        {
        }
    }

    void App::ShowErrorDialog(winrt::hstring const& message)
    {
        ShowErrorDialogAsync(std::wstring(message));
    }

    void App::ShowErrorDialog(wchar_t const* message)
    {
        ShowErrorDialogAsync(message ? std::wstring(message) : std::wstring{});
    }

    winrt::fire_and_forget App::ShowErrorDialogAsync(std::wstring message)
    {
        auto self = get_strong();
        try
        {
            co_await self->window_.ShowErrorAsync(message);
        }
        catch (...)
        {
        }
    }

    void App::FetchStartupAnnouncements()
    {
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        std::thread([weak = get_weak(), dispatcher]
                    {
                        std::vector<::Osmium::Core::ServerAnnouncement> announcements;
                        try
                        {
                            const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
                            announcements = ::Osmium::Core::AnnouncementService::FetchActive(settings);
                        }
                        catch (...)
                        {
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, announcements = std::move(announcements)]() mutable
                                                              {
                                                                  if (auto app = weak.get()) app->QueueAnnouncements(std::move(announcements));
                                                              });
                    }).detach();
    }

    void App::RefreshOAuthProviders()
    {
        if (oauthLookupStarted_) return;
        oauthLookupStarted_ = true;
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        std::thread([weak = get_weak(), dispatcher]
                    {
                        std::array<bool, 3> available{};
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->GetOAuthProviders();
                                if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                                {
                                    const auto value = result.data.GetObject();
                                    const auto has = [&](wchar_t const* key)
                                        {
                                            return value.HasKey(key) && value.GetNamedValue(key).ValueType() ==
                                                winrt::Windows::Data::Json::JsonValueType::Boolean && value.GetNamedBoolean(key);
                                        };
                                    available = { has(L"google"), has(L"qq"), has(L"wechat") };
                                }
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, available]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      using winrt::Microsoft::UI::Xaml::Visibility;
                                                                      app->accountViewModel_.OAuthGoogleVisibility(available[0] ? Visibility::Visible : Visibility::Collapsed);
                                                                      app->accountViewModel_.OAuthQqVisibility(available[1] ? Visibility::Visible : Visibility::Collapsed);
                                                                      app->accountViewModel_.OAuthWechatVisibility(available[2] ? Visibility::Visible : Visibility::Collapsed);
                                                                  }
                                                              });
                    }).detach();
    }

    void App::ApplyAccountDeviceList(std::vector<::Osmium::Core::AccountDevice> const& devices)
    {
        using winrt::Osmium::ViewModels::RemoteDeviceEntry;
        const auto previous = remoteConnectViewModel_.SelectedAccountDevice();
        const auto selectedId = previous ? previous.DeviceId() : winrt::hstring{};
        const auto targetId = remoteConnectViewModel_.TargetDeviceId();
        const auto accessCode = remoteConnectViewModel_.AccessCode();
        const auto renameName = remoteConnectViewModel_.RenameName();
        auto entries = remoteConnectViewModel_.AccountDevices();
        std::vector<RemoteDeviceEntry> next;
        RemoteDeviceEntry selected{ nullptr };
        next.reserve(devices.size());
        for (auto const& device : devices)
        {
            std::wstring text = device.deviceName + L" · " +
                ::Osmium::Core::DeviceIdentity::FormatDeviceId(device.deviceId) + L" · " + device.osVersion;
            text += L" · " + ::Osmium::Core::LocalizationService::GetString(device.online ? L"Status_Online" : L"Status_Offline");
            if (device.isBeingControlled) text += L" · In session";
            auto entry = RemoteDeviceEntry(device.deviceId, text, device.deviceName, device.online);
            if (previous && entry.DeviceId() == selectedId) selected = entry;
            next.push_back(std::move(entry));
        }
        remoteConnectViewModel_.SelectedAccountDevice(nullptr);
        entries.ReplaceAll(next);
        if (selected)
        {
            remoteConnectViewModel_.SelectedAccountDevice(selected);
            remoteConnectViewModel_.TargetDeviceId(targetId);
            remoteConnectViewModel_.AccessCode(accessCode);
            remoteConnectViewModel_.RenameName(previous.Name() == renameName ? selected.Name() : renameName);
        }
        RefreshSidebarNavigation();
        RefreshPeerDetails();
    }

    void App::RefreshSidebarNavigation()
    {
        if (!window_ || !remoteConnectViewModel_) return;
        auto entries = remoteConnectViewModel_.AccountDevices();
        window_.UpdatePeerNavigation(entries.GetView(), deviceId_);
        std::vector<hstring> visible;
        if (settingsModel_.ShowSameAccountDevicesInSidebar && account_ && account_->IsLoggedIn() && !quickLaunchSigningOut_)
        {
            for (auto const& device : account_->Devices())
            {
                const auto id = ::Osmium::Core::DeviceIdentity::NormalizeDeviceId(device.deviceId);
                if (id.empty() || id == std::wstring_view(deviceId_) || !device.SupportsRemoteHost() ||
                    settingsModel_.HiddenSidebarDeviceIds.contains(id)) continue;
                visible.emplace_back(device.deviceId);
            }
        }
        window_.ApplySidebarVisibility(settingsModel_.ShowLocalDeviceInSidebar, winrt::single_threaded_vector<hstring>(std::move(visible)).GetView());
    }

    void App::SaveSidebarPreference(hstring const& propertyName)
    {
        if (!identityInitialized_ || exiting_) return;
        const bool peers = propertyName == L"ShowSameAccountDevicesInSidebar";
        auto& saved = peers ? settingsModel_.ShowSameAccountDevicesInSidebar : settingsModel_.ShowLocalDeviceInSidebar;
        const bool value = peers ? settingsViewModel_.ShowSameAccountDevicesInSidebar() : settingsViewModel_.ShowLocalDeviceInSidebar();
        if (saved == value) return;
        try
        {
            const ::Osmium::Core::SettingsService service(::Osmium::Core::ExecutableDirectory());
            auto preferences = service.ReadSettings();
            if (peers) preferences.ShowSameAccountDevicesInSidebar = value;
            else preferences.ShowLocalDeviceInSidebar = value;
            service.SaveSettings(preferences);
            saved = value;
            RefreshSidebarNavigation();
        }
        catch (...)
        {
            if (peers) settingsViewModel_.ShowSameAccountDevicesInSidebar(saved);
            else settingsViewModel_.ShowLocalDeviceInSidebar(saved);
            ShowErrorDialog(L"Could not save the sidebar preference.");
        }
    }

    std::optional<::Osmium::Core::AccountDevice> App::SelectedPeerDevice() const
    {
        if (!account_ || !account_->IsLoggedIn() || quickLaunchSigningOut_ || !window_) return std::nullopt;
        const auto id = window_.SelectedPeerDeviceId();
        if (id.empty() || id == deviceId_) return std::nullopt;
        const auto devices = account_->Devices();
        const auto found = std::ranges::find_if(devices, [&](auto const& device) { return device.deviceId == std::wstring_view(id); });
        if (found == devices.end()) return std::nullopt;
        return *found;
    }

    void App::RefreshPeerDetails()
    {
        auto device = SelectedPeerDevice();
        if (!device) return;
        using ::Osmium::Core::LocalizationService;
        const std::wstring controller = device->controllerUserId == account_->UserId() && !device->controllerDeviceName.empty() ?
            device->controllerDeviceName : !device->controllerUserName.empty() ? device->controllerUserName :
            !device->controllerDeviceName.empty() ? device->controllerDeviceName : LocalizationService::GetString(L"Acc_DefaultUser");
        const std::array sessionArgs{controller, device->hostDisplayName.empty() ? device->deviceName : device->hostDisplayName};
        const auto sessionTitle = LocalizationService::Format(L"Session_WhoControllingWhomFmt", sessionArgs);
        std::wstring lastActive = L"-";
        if (device->lastActiveAt > 0)
        {
            try
            {
                const auto time = std::chrono::sys_time<std::chrono::milliseconds>{std::chrono::milliseconds{device->lastActiveAt}};
                lastActive = std::format(L"{:%Y-%m-%d %H:%M:%S}", std::chrono::floor<std::chrono::seconds>(std::chrono::current_zone()->to_local(time)));
            }
            catch (...) {}
        }
        std::wstring wallpaperPath;
        try
        {
            EnsureWallpaperStore();
            wallpaperPath = wallpapers_->GetWallpaperPath(device->deviceId).native();
        }
        catch (...) {}
        window_.PeerDetails().SetDevice(::Osmium::Core::DeviceIdentity::FormatDeviceId(device->deviceId), device->deviceName, device->osVersion,
            device->lastIp, lastActive, device->online, device->isBeingControlled, sessionTitle,
            ::Osmium::Core::DeviceIdentity::FormatDeviceId(device->controllerDeviceId), wallpaperPath);
        RefreshPeerActions();
    }

    void App::RefreshPeerActions()
    {
        if (!window_ || window_.SelectedPeerDeviceId().empty()) return;
        const auto device = SelectedPeerDevice();
        if (!device)
        {
            window_.PeerDetails().SetActions(false, false, false, false, 0, L"");
            window_.PeerDetails().SetManagementActions(false, false, false, false, false, false, false);
            window_.PeerDetails().SetRemoteUpdateAction(false, false);
            return;
        }
        const bool authorized = account_->IsLoggedIn() && !account_->IsLocked();
        const int cooldown = remoteConnectViewModel_.ConnectCooldownSeconds();
        const bool computer = device->IsComputerDevice();
        const bool connect = authorized && device->SupportsRemoteHost() && device->online && device->allowRemote && remoteSessions_ &&
            cooldown == 0 && !remoteConnectViewModel_.IsConnecting() && !remoteSessions_->IsControllingDevice(device->deviceId);
        const bool disconnect = authorized && remoteSessions_ && device->isBeingControlled;
        const bool blacklist = disconnect && computer && !device->controllerUserId.empty() && device->controllerUserId != account_->UserId();
        std::wstring duration;
        if (device->isBeingControlled && device->sessionStartedAt > 0)
        {
            const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            const auto seconds = std::max<int64_t>(0, (now - device->sessionStartedAt) / 1000);
            duration = seconds >= 3600 ? std::format(L"{:02}:{:02}:{:02}", seconds / 3600, seconds / 60 % 60, seconds % 60) :
                std::format(L"{:02}:{:02}", seconds / 60, seconds % 60);
        }
        auto page = window_.PeerDetails();
        page.SetActions(computer, connect, disconnect, blacklist, cooldown, duration);
        page.SetRemoteUpdateAction(authorized && device->online && device->supportsRemoteUpdate,
            !peerRemoteUpdateBusy_ && !peerManagementBusy_);
        const bool canManage = authorized && !peerRemoteUpdateBusy_ && !peerManagementBusy_ && (!remoteSessions_ || !remoteSessions_->IsHostStreaming());
        const bool power = computer && device->allowRemotePower;
        const bool profileComplete = account_->IsProfileComplete();
        const bool canPower = power && canManage && profileComplete;
        const bool hasMacs = !device->wolMacs.empty();
        page.SetManagementActions(canManage, power && !device->online, power && device->online,
            canPower && !device->online && hasMacs, canPower && device->online, profileComplete, hasMacs);
    }

    void App::HandlePeerAction(hstring const& action)
    {
        const auto device = SelectedPeerDevice();
        if (!device) return;
        if (action == L"CopyId")
        {
            if (!::Osmium::Core::ClipboardService::WriteText(::Osmium::Core::DeviceIdentity::FormatDeviceId(device->deviceId)))
                ShowErrorDialog(L"Could not copy the device ID.");
        }
        else if (action == L"Refresh") RefreshAccountDevices();
        else if (action == L"ManageDevices") window_.NavigateTo(L"Account");
        else if (action == L"Rename" || action == L"Wake" || action == L"Restart" || action == L"Shutdown") RunPeerManagement(action);
        else if (action == L"RemoteUpdate") RequestPeerRemoteUpdate();
        else if (action == L"Connect" || action == L"ViewOnly")
        {
            RefreshConnectCooldown();
            if (!account_->IsLoggedIn() || account_->IsLocked() || !device->SupportsRemoteHost() || !device->online || !device->allowRemote ||
                !remoteSessions_ || remoteConnectViewModel_.IsConnecting() || remoteConnectViewModel_.ConnectCooldownSeconds() > 0 ||
                remoteSessions_->IsControllingDevice(device->deviceId)) return;
            remoteConnectViewModel_.TargetDeviceId(device->deviceId);
            remoteConnectViewModel_.AccessCode(L"");
            remoteConnectViewModel_.ViewOnly(action == L"ViewOnly");
            remoteConnectViewModel_.RelayOnly(false);
            window_.NavigateTo(L"RemoteConnect");
            ConnectSelectedDevice();
        }
        else if (action == L"Disconnect" || action == L"Blacklist")
        {
            if (!remoteSessions_ || !device->isBeingControlled || account_->IsLocked()) return;
            if (action == L"Blacklist" && (!device->IsComputerDevice() || device->controllerUserId.empty() || device->controllerUserId == account_->UserId())) return;
            const bool sent = action == L"Disconnect" ? remoteSessions_->ForceDisconnectAccountDevice(device->deviceId) :
                remoteSessions_->BlacklistControllerOnDevice(device->deviceId);
            if (!sent) ShowErrorDialog(L"Could not send the device request.");
            else RefreshAccountDevices();
        }
    }

    winrt::fire_and_forget App::SubmitPeerRename(hstring deviceId, hstring name, Microsoft::UI::Xaml::Controls::ContentDialogButtonClickEventArgs args, Microsoft::UI::Xaml::Controls::TextBlock errorText)
    {
        auto lifetime = get_strong();
        auto deferral = args.GetDeferral();
        args.Cancel(true);
        const winrt::apartment_context uiThread;
        bool ok = false;
        int code = ::Osmium::Core::OsmiumErrorCode::AccountAuthRequired;
        if (!exiting_ && account_ && account_->IsLoggedIn() && !account_->IsLocked() &&
            (!remoteSessions_ || !remoteSessions_->IsHostStreaming()) && window_.SelectedPeerDeviceId() == deviceId)
        {
            co_await winrt::resume_background();
            try
            {
                const WorkerApartment apartment;
                const auto result = account_->RenameDevice(deviceId, name);
                ok = result.ok;
                code = result.code;
            }
            catch (...) { code = ::Osmium::Core::OsmiumErrorCode::NetworkError; }
            co_await uiThread;
        }
        try
        {
            args.Cancel(!ok);
            if (!ok)
            {
                errorText.Text(AccountError(code, ::Osmium::Core::LocalizationService::GetString(L"Set_DeviceRenameTitle") + L": "));
                errorText.Visibility(Microsoft::UI::Xaml::Visibility::Visible);
            }
        }
        catch (...) {}
        deferral.Complete();
    }

    winrt::fire_and_forget App::RunPeerManagement(hstring action)
    {
        auto lifetime = get_strong();
        const auto device = SelectedPeerDevice();
        if (!device || peerRemoteUpdateBusy_ || peerManagementBusy_ || !account_->IsLoggedIn() || account_->IsLocked() ||
            (remoteSessions_ && remoteSessions_->IsHostStreaming())) co_return;
        using namespace Microsoft::UI::Xaml;
        using namespace Microsoft::UI::Xaml::Controls;
        using ::Osmium::Core::LocalizationService;
        auto page = window_.PeerDetails();
        auto root = page.XamlRoot();
        if (!root) co_return;

        const bool rename = action == L"Rename";
        const bool wake = action == L"Wake";
        if (!rename && (!device->IsComputerDevice() || !device->allowRemotePower || !account_->IsProfileComplete() ||
            (wake ? device->online || device->wolMacs.empty() : !device->online))) co_return;

        peerManagementBusy_ = true;
        struct ResetBusy
        {
            bool& busy;
            ~ResetBusy() { busy = false; }
        } resetBusy{peerManagementBusy_};

        const auto id = hstring(device->deviceId);
        const auto name = device->deviceName.empty() ? ::Osmium::Core::DeviceIdentity::FormatDeviceId(device->deviceId) : device->deviceName;
        const winrt::apartment_context uiThread;
        auto showMessage = [root, page](std::wstring_view title, std::wstring_view message) -> ContentDialog
        {
            TextBlock body;
            body.Text(message);
            body.TextWrapping(TextWrapping::Wrap);
            body.MaxWidth(420);
            ContentDialog dialog;
            dialog.XamlRoot(root);
            dialog.RequestedTheme(page.ActualTheme());
            dialog.Title(box_value(hstring{ title }));
            dialog.Content(body);
            dialog.CloseButtonText(LocalizationService::GetString(L"Assist_OkBtn"));
            dialog.DefaultButton(ContentDialogButton::Close);
            return dialog;
        };

        try
        {
            RefreshPeerActions();
            if (rename)
            {
                const auto originalName = device->rawDeviceName.empty() ? device->deviceName : device->rawDeviceName;
                TextBox nameBox;
                nameBox.Header(box_value(hstring(LocalizationService::GetString(L"Set_DeviceRenameHeader"))));
                nameBox.PlaceholderText(originalName);
                nameBox.Text(device->customName);
                nameBox.MaxLength(24);
                nameBox.CornerRadius(CornerRadius{6, 6, 6, 6});
                TextBlock hint;
                const std::array hintArgs{originalName};
                hint.Text(LocalizationService::Format(L"Set_DeviceRenameHintFmt", hintArgs));
                hint.TextWrapping(TextWrapping::Wrap);
                TextBlock error;
                error.TextWrapping(TextWrapping::Wrap);
                error.Visibility(Visibility::Collapsed);
                StackPanel panel;
                panel.Spacing(10);
                panel.MinWidth(340);
                panel.MaxWidth(400);
                panel.Children().Append(nameBox);
                panel.Children().Append(hint);
                panel.Children().Append(error);
                ContentDialog dialog;
                dialog.XamlRoot(root);
                dialog.RequestedTheme(page.ActualTheme());
                dialog.Title(box_value(hstring(LocalizationService::GetString(L"Set_DeviceRenameTitle"))));
                dialog.Content(panel);
                dialog.PrimaryButtonText(LocalizationService::GetString(L"Acc_SaveBtn"));
                if (!device->customName.empty()) dialog.SecondaryButtonText(LocalizationService::GetString(L"Set_DeviceClearRenameBtn"));
                dialog.CloseButtonText(LocalizationService::GetString(L"Dialog_Cancel"));
                dialog.DefaultButton(ContentDialogButton::Primary);
                dialog.PrimaryButtonClick([weak = get_weak(), id, nameBox, error](ContentDialog const&, ContentDialogButtonClickEventArgs const& args)
                {
                    if (auto app = weak.get()) app->SubmitPeerRename(id, nameBox.Text(), args, error);
                    else args.Cancel(true);
                });
                dialog.SecondaryButtonClick([weak = get_weak(), id, error](ContentDialog const&, ContentDialogButtonClickEventArgs const& args)
                {
                    if (auto app = weak.get()) app->SubmitPeerRename(id, L"", args, error);
                    else args.Cancel(true);
                });
                const auto result = co_await dialog.ShowAsync();
                if (result != ContentDialogResult::None && !exiting_) RefreshAccountDevices();
                co_return;
            }

            const bool restart = action == L"Restart";
            if (!wake)
            {
                const std::array args{name};
                auto confirmation = showMessage(
                    LocalizationService::GetString(restart ? L"Power_ConfirmRestartTitle" : L"Power_ConfirmShutdownTitle"),
                    LocalizationService::Format(restart ? L"Power_ConfirmRestartBodyFmt" : L"Power_ConfirmShutdownBodyFmt", args));
                confirmation.PrimaryButtonText(LocalizationService::GetString(restart ? L"Power_ActionRestart" : L"Power_ActionShutdown"));
                confirmation.CloseButtonText(LocalizationService::GetString(L"Dialog_Cancel"));
                if (co_await confirmation.ShowAsync() != ContentDialogResult::Primary) co_return;
            }
            const auto current = SelectedPeerDevice();
            if (exiting_ || !current || current->deviceId != device->deviceId || !account_->IsLoggedIn() || account_->IsLocked() ||
                !account_->IsProfileComplete() || !current->allowRemotePower ||
                (remoteSessions_ && remoteSessions_->IsHostStreaming()) ||
                (wake ? current->online || current->wolMacs.empty() : !current->online)) co_return;

            ::Osmium::Core::RemotePowerResult result{};
            result.errorCode = ::Osmium::Core::OsmiumErrorCode::NetworkError;
            co_await winrt::resume_background();
            try
            {
                const WorkerApartment apartment;
                result = account_->SendRemotePower(id, wake ? L"wake" : restart ? L"restart" : L"shutdown");
            }
            catch (...) {}
            co_await uiThread;
            if (exiting_) co_return;
            std::wstring message;
            if (!result.ok)
            {
                using Error = ::Osmium::Core::OsmiumErrorCode;
                switch (result.errorCode)
                {
                case Error::DeviceOffline: message = LocalizationService::GetString(L"Power_ErrDeviceOffline"); break;
                case Error::SelfConnect: message = LocalizationService::GetString(L"Power_ErrSelfTarget"); break;
                case Error::PowerDisabled: message = LocalizationService::GetString(L"Power_ErrDisabled"); break;
                case Error::PowerUnsupported: message = LocalizationService::GetString(L"Power_ErrUnsupported"); break;
                case Error::PowerCooldown: message = LocalizationService::GetString(L"Power_ErrCooldown"); break;
                default: message = AccountError(result.errorCode, LocalizationService::GetString(L"Power_DockLabel") + L": "); break;
                }
            }
            else if (wake)
            {
                if (result.alreadyOnline)
                {
                    const std::array args{name};
                    message = LocalizationService::Format(L"Power_WakeAlreadyOnlineFmt", args);
                }
                else if (result.relayedCount > 0)
                {
                    const std::array args{name, std::to_wstring(result.relayedCount)};
                    message = LocalizationService::Format(L"Power_WakeSentWithRelayFmt", args);
                }
                else
                {
                    const std::array args{name};
                    message = LocalizationService::Format(L"Power_WakeSentLanOnlyFmt", args);
                }
            }
            else
            {
                const std::array args{name, std::to_wstring(std::max(1, result.delaySeconds))};
                message = LocalizationService::Format(restart ? L"Power_RestartSentFmt" : L"Power_ShutdownSentFmt", args);
            }
            auto resultDialog = showMessage(LocalizationService::GetString(L"Power_DockLabel"), message);
            co_await resultDialog.ShowAsync();
            if (!exiting_) RefreshAccountDevices();
        }
        catch (winrt::hresult_error const& error)
        {
            if (!exiting_ && window_.SelectedPeerDeviceId() == id) page.SetStatus(error.message());
        }
        catch (std::exception const& error)
        {
            if (!exiting_ && window_.SelectedPeerDeviceId() == id) page.SetStatus(winrt::to_hstring(error.what()));
        }
        catch (...)
        {
            if (!exiting_ && window_.SelectedPeerDeviceId() == id) page.SetStatus(LocalizationService::GetString(L"Power_DockLabel"));
        }
    }

    winrt::fire_and_forget App::RequestPeerRemoteUpdate()
    {
        auto lifetime = get_strong();
        const auto device = SelectedPeerDevice();
        if (!device || !device->online || !device->supportsRemoteUpdate || peerRemoteUpdateBusy_ ||
            peerManagementBusy_ || !account_->IsLoggedIn() || account_->IsLocked()) co_return;

        using namespace Microsoft::UI::Xaml;
        using namespace Microsoft::UI::Xaml::Controls;
        using ::Osmium::Core::LocalizationService;
        auto page = window_.PeerDetails();
        const auto root = page.XamlRoot();
        if (!root) co_return;
        const auto id = hstring(device->deviceId);
        const auto userId = account_->UserId();

        peerRemoteUpdateBusy_ = true;
        struct ResetBusy
        {
            bool& busy;
            ~ResetBusy() { busy = false; }
        } resetBusy{peerRemoteUpdateBusy_};

        const auto isCurrent = [&]
        {
            return !exiting_ && !quickLaunchSigningOut_ && account_->IsLoggedIn() && !account_->IsLocked() &&
                account_->UserId() == userId && window_.SelectedPeerDeviceId() == id && page.XamlRoot() == root;
        };
        const auto createDialog = [&](std::wstring_view message)
        {
            TextBlock body;
            body.Text(message);
            body.TextWrapping(TextWrapping::Wrap);
            body.MaxWidth(400);
            ContentDialog dialog;
            dialog.XamlRoot(root);
            dialog.RequestedTheme(page.ActualTheme());
            dialog.Title(box_value(hstring(LocalizationService::GetString(L"Peer_RemoteUpdate"))));
            dialog.Content(body);
            dialog.CloseButtonText(LocalizationService::GetString(L"Assist_OkBtn"));
            dialog.DefaultButton(ContentDialogButton::Close);
            return dialog;
        };

        try
        {
            RefreshPeerActions();
            const std::array args{device->deviceName};
            auto confirm = createDialog(LocalizationService::Format(L"Peer_RemoteUpdateConfirm", args));
            confirm.PrimaryButtonText(LocalizationService::GetString(L"Peer_RemoteUpdate"));
            confirm.CloseButtonText(LocalizationService::GetString(L"Dialog_Cancel"));
            if (co_await confirm.ShowAsync() != ContentDialogResult::Primary || !isCurrent()) co_return;
            const auto current = SelectedPeerDevice();
            if (!current || !current->online || !current->supportsRemoteUpdate) co_return;

            const winrt::apartment_context uiThread;
            std::wstring status;
            unsigned httpStatus{};
            co_await winrt::resume_background();
            try
            {
                const WorkerApartment apartment;
                const auto result = account_->RequestDeviceUpdate(id);
                httpStatus = result.httpStatusCode;
                if (result.ok && result.data && result.data.ValueType() == Windows::Data::Json::JsonValueType::Object)
                    status = result.data.GetObject().GetNamedString(L"status", L"");
            }
            catch (...) {}
            co_await uiThread;
            if (!isCurrent()) co_return;

            const auto key =
                status == L"started" ? L"Peer_RemoteUpdateStarted" :
                status == L"current" ? L"Peer_RemoteUpdateCurrent" :
                status == L"busy" ? L"Peer_RemoteUpdateBusy" :
                status == L"unavailable" ? L"Peer_RemoteUpdateUnavailable" :
                status == L"unconfirmed" || httpStatus == 0 ? L"Peer_RemoteUpdateUnconfirmed" : L"Peer_RemoteUpdateFailed";
            co_await createDialog(LocalizationService::GetString(key)).ShowAsync();
        }
        catch (...)
        {
            if (isCurrent()) page.SetStatus(LocalizationService::GetString(L"Peer_RemoteUpdateFailed"));
        }
    }

    void App::HandleAccountDeviceSync(winrt::Windows::Data::Json::JsonObject const& message)
    {
        if (exiting_ || quickLaunchSigningOut_ || !account_ || !account_->IsLoggedIn()) return;
        if (account_->ApplyDeviceSync(message))
        {
            ++deviceListRevision_;
            ApplyAccountDeviceList(account_->Devices());
        }
    }

    void App::RefreshAccountDevices()
    {
        try
        {
            InitializeAccount();
        }
        catch (winrt::hresult_error const& error)
        {
            accountViewModel_.AccountStatus(error.message());
            return;
        }
        if (quickLaunchSigningOut_ || !account_->IsLoggedIn()) return;
        const auto revision = ++deviceListRevision_;
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(L"Loading account devices…");
        if (!window_.SelectedPeerDeviceId().empty()) window_.PeerDetails().SetStatus(L"Loading account devices…");
        std::thread([weak = get_weak(), dispatcher, revision]
                    {
                        int errorCode = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const WorkerApartment apartment;
                                errorCode = app->account_->RefreshDevices().code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, revision, errorCode]
                                                              {
                                                                  if (auto app = weak.get(); app && !app->exiting_ && !app->quickLaunchSigningOut_ &&
                                                                      app->account_->IsLoggedIn() && app->deviceListRevision_ == revision)
                                                                  {
                                                                      if (errorCode == 0)
                                                                      {
                                                                          const auto devices = app->account_->Devices();
                                                                          app->ApplyAccountDeviceList(devices);
                                                                          app->remoteConnectViewModel_.Status(L"Loaded " + std::to_wstring(devices.size()) + L" account devices");
                                                                      }
                                                                      else app->remoteConnectViewModel_.Status(L"Could not load devices (" + std::to_wstring(errorCode) + L")");
                                                                      if (!app->window_.SelectedPeerDeviceId().empty()) app->window_.PeerDetails().SetStatus(errorCode == 0 ? hstring{} : hstring(L"Could not load devices (" + std::to_wstring(errorCode) + L")"));
                                                                  }
                                                              });
                    }).detach();
    }

    void App::UpdateAccountProfile()
    {
        const std::wstring username(accountViewModel_.AccountUsername());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(L"Updating account profile…");
        std::thread([weak = get_weak(), dispatcher, username]
                    {
                        bool ok = false;
                        int code = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->UpdateUsername(username);
                                ok = result.ok;
                                code = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->accountViewModel_.AccountStatus(ok ? L"Account profile updated" :
                                                                                                           L"Profile update failed (" + std::to_wstring(code) + L")");
                                                                      if (ok) app->accountViewModel_.AccountUsername(app->account_->Username());
                                                                  }
                                                              });
                    }).detach();
    }

    void App::SendRemotePower(std::wstring const& action)
    {
        if (selectedAccountDevice_.empty())
        {
            accountViewModel_.AccountStatus(L"Select a device first.");
            return;
        }
        const auto deviceId = std::wstring(selectedAccountDevice_);
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(L"Sending " + action + L" request…");
        std::thread([weak = get_weak(), dispatcher, deviceId, action]
                    {
                        ::Osmium::Core::RemotePowerResult result{};
                        if (auto app = weak.get())
                        {
                            try
                            {
                                result = app->account_->SendRemotePower(deviceId, action);
                            }
                            catch (...)
                            {
                                result.errorCode = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, action, result]
                                                              {
                                                                  if (auto app = weak.get())
                                                                      app->accountViewModel_.AccountStatus(result.ok ? L"Power request accepted · local WoL packets " +
                                                                                                           std::to_wstring(result.localPacketsSent) : L"Power request failed (" +
                                                                                                           std::to_wstring(result.errorCode) + L")");
                                                              });
                    }).detach();
    }

    void App::RefreshQuickLaunchApps()
    {
        try
        {
            InitializeAccount();
        }
        catch (...)
        {
            quickLaunchViewModel_.SavedStatus(L"Could not initialize the account service."); return;
        }
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        quickLaunchViewModel_.SavedStatus(L"Loading saved quick-launch apps…");
        std::thread([weak = get_weak(), dispatcher]
                    {
                        std::vector<::Osmium::Core::QuickLaunchAppDto> apps;
                        int code{ ::Osmium::Core::OsmiumErrorCode::NetworkError };
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->GetQuickLaunchApps();
                                code = result.code;
                                if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                                {
                                    const auto data = result.data.GetObject();
                                    if (data.HasKey(L"apps")) for (auto const& value : data.GetNamedArray(L"apps"))
                                    {
                                        if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) continue;
                                        const auto item = value.GetObject();
                                        ::Osmium::Core::QuickLaunchAppDto entry;
                                        entry.Id = item.GetNamedString(L"id", L"");
                                        entry.DeviceId = item.GetNamedString(L"device_id", L"");
                                        entry.DeviceName = item.GetNamedString(L"device_name", L"");
                                        entry.Name = item.GetNamedString(L"name", L"");
                                        entry.ExePath = item.GetNamedString(L"exe_path", L"");
                                        apps.push_back(std::move(entry));
                                    }
                                }
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, apps = std::move(apps), code]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->quickLaunchViewModel_.SelectedApp(nullptr);
                                                                      auto entries = app->quickLaunchViewModel_.SavedApps();
                                                                      entries.Clear();
                                                                      for (auto const& entry : apps)
                                                                          entries.Append(winrt::Osmium::ViewModels::QuickLaunchEntry(entry.Id, entry.DeviceId, entry.Name, entry.ExePath, entry.DeviceName + L" · " + entry.Name, false));
                                                                      app->quickLaunchViewModel_.SavedStatus(code == ::Osmium::Core::OsmiumErrorCode::Ok
                                                                                                             ? L"Saved applications refreshed." : L"Could not load saved apps (" + std::to_wstring(code) + L")");
                                                                  }
                                                              });
                    }).detach();
    }

    void App::AddQuickLaunchApp()
    {
        auto deviceId = QuickLaunchTarget();
        const auto name = std::wstring(quickLaunchViewModel_.AppName());
        const auto path = std::wstring(quickLaunchViewModel_.Path());
        if (deviceId != validatedQuickLaunchTarget_ || path != validatedQuickLaunchPath_ || path.empty())
        {
            quickLaunchViewModel_.SavedStatus(L"Validate this executable on the target device before saving.");
            return;
        }
        const auto icon = validatedQuickLaunchIcon_;
        if (deviceId.empty() || name.empty() || path.empty())
        {
            quickLaunchViewModel_.SavedStatus(L"Enter a device ID, app name, and executable path.");
            return;
        }
        try
        {
            InitializeAccount();
        }
        catch (...)
        {
            quickLaunchViewModel_.SavedStatus(L"Could not initialize the account service."); return;
        }
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        quickLaunchViewModel_.SavedStatus(L"Saving quick-launch app…");
        std::thread([weak = get_weak(), dispatcher, deviceId, name, path, icon]
                    {
                        bool ok{};
                        int code{ ::Osmium::Core::OsmiumErrorCode::NetworkError };
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->AddQuickLaunchApp(deviceId, name, path, icon.empty() ? std::nullopt : std::optional<std::wstring_view>(icon));
                                ok = result.ok;
                                code = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->quickLaunchViewModel_.SavedStatus(ok ? L"Quick-launch app saved." : L"Could not save app (" + std::to_wstring(code) + L")");
                                                                      if (ok)
                                                                      {
                                                                          app->RefreshQuickLaunchApps();
                                                                      }
                                                                  }
                                                              });
                    }).detach();
    }

    void App::DeleteQuickLaunchApp()
    {
        auto item = quickLaunchViewModel_.SelectedApp();
        if (!item) return;
        const auto id = std::wstring(item.Id());
        try
        {
            InitializeAccount();
        }
        catch (...)
        {
            quickLaunchViewModel_.SavedStatus(L"Could not initialize the account service."); return;
        }
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        std::thread([weak = get_weak(), dispatcher, id]
                    {
                        bool ok{};
                        int code{ ::Osmium::Core::OsmiumErrorCode::NetworkError };
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->DeleteQuickLaunchApp(id); ok = result.ok; code = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->quickLaunchViewModel_.SavedStatus(ok ? L"Quick-launch app deleted." : L"Could not delete app (" + std::to_wstring(code) + L")");
                                                                      if (ok) app->RefreshQuickLaunchApps();
                                                                  }
                                                              });
                    }).detach();
    }

    void App::RefreshBlacklist()
    {
        try
        {
            InitializeAccount();
        }
        catch (...)
        {
            accountViewModel_.BlacklistStatus(L"Could not initialize the account service."); return;
        }
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        std::thread([weak = get_weak(), dispatcher]
                    {
                        std::vector<std::pair<std::wstring, std::wstring>> blocked;
                        int code{ ::Osmium::Core::OsmiumErrorCode::NetworkError };
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->GetBlacklist();
                                code = result.code;
                                if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                                {
                                    const auto data = result.data.GetObject();
                                    if (data.HasKey(L"items")) for (auto const& value : data.GetNamedArray(L"items"))
                                    {
                                        if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) continue;
                                        const auto item = value.GetObject();
                                        blocked.emplace_back(std::wstring(item.GetNamedString(L"blocked_user_id", L"")),
                                                             std::wstring(item.GetNamedString(L"blocked_username", L"")));
                                    }
                                }
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, blocked = std::move(blocked), code]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->accountViewModel_.SelectedBlacklist(nullptr);
                                                                      app->accountViewModel_.Blacklist().Clear();
                                                                      for (auto const& [id, name] : blocked)
                                                                      {
                                                                          app->accountViewModel_.Blacklist().Append(winrt::Osmium::ViewModels::ListEntry{ winrt::hstring(id), winrt::hstring(name) });
                                                                      }
                                                                      app->accountViewModel_.BlacklistStatus(code == ::Osmium::Core::OsmiumErrorCode::Ok
                                                                                                             ? L"Blocked accounts refreshed." : L"Could not load blocked accounts (" + std::to_wstring(code) + L")");
                                                                  }
                                                              });
                    }).detach();
    }

    void App::RemoveBlacklistUser()
    {
        auto item = accountViewModel_.SelectedBlacklist();
        if (!item) return;
        const auto id = std::wstring(item.Id());
        try
        {
            InitializeAccount();
        }
        catch (...)
        {
            accountViewModel_.BlacklistStatus(L"Could not initialize the account service."); return;
        }
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        std::thread([weak = get_weak(), dispatcher, id]
                    {
                        bool ok{};
                        int code{ ::Osmium::Core::OsmiumErrorCode::NetworkError };
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->RemoveBlacklistUser(id); ok = result.ok; code = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->accountViewModel_.BlacklistStatus(ok ? L"Account unblocked." : L"Could not unblock account (" + std::to_wstring(code) + L")");
                                                                      if (ok) app->RefreshBlacklist();
                                                                  }
                                                              });
                    }).detach();
    }

    void App::RefreshAccountHistory()
    {
        try
        {
            InitializeAccount();
        }
        catch (...)
        {
            accountViewModel_.AccountHistoryStatus(L"Could not initialize the account service."); return;
        }
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountHistoryStatus(L"Loading account history…");
        std::thread([weak = get_weak(), dispatcher]
                    {
                        std::vector<std::wstring> logins, remote;
                        int code{ ::Osmium::Core::OsmiumErrorCode::NetworkError };
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto loginResult = app->account_->GetLoginHistory();
                                code = loginResult.code;
                                if (loginResult.ok && loginResult.data && loginResult.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                                {
                                    const auto data = loginResult.data.GetObject();
                                    if (data.HasKey(L"records")) for (auto const& value : data.GetNamedArray(L"records"))
                                        if (value.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                                        {
                                            const auto record = value.GetObject();
                                            logins.push_back(std::wstring(record.GetNamedString(L"created_at", L"")) + L" · " +
                                                             std::wstring(record.GetNamedString(L"device_name", L"")) + L" · " +
                                                             std::wstring(record.GetNamedString(L"ip", L"")));
                                        }
                                }
                                const auto remoteResult = app->account_->GetRemoteHistory();
                                if (!remoteResult.ok) code = remoteResult.code;
                                if (remoteResult.ok && remoteResult.data && remoteResult.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                                {
                                    const auto data = remoteResult.data.GetObject();
                                    if (data.HasKey(L"records")) for (auto const& value : data.GetNamedArray(L"records"))
                                        if (value.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                                        {
                                            const auto record = value.GetObject();
                                            remote.push_back(std::wstring(record.GetNamedString(L"started_at", L"")) + L" · " +
                                                             std::wstring(record.GetNamedString(L"local_device_name", L"")) + L" ↔ " +
                                                             std::wstring(record.GetNamedString(L"peer_device_name", L"")));
                                        }
                                }
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, logins = std::move(logins), remote = std::move(remote), code]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->accountViewModel_.LoginHistory().Clear();
                                                                      app->accountViewModel_.RemoteHistory().Clear();
                                                                      for (auto const& record : logins) app->accountViewModel_.LoginHistory().Append(winrt::hstring(record));
                                                                      for (auto const& record : remote) app->accountViewModel_.RemoteHistory().Append(winrt::hstring(record));
                                                                      app->accountViewModel_.AccountHistoryStatus(code == ::Osmium::Core::OsmiumErrorCode::Ok
                                                                                                                  ? L"Account history refreshed." : L"Could not load all account history (" + std::to_wstring(code) + L")");
                                                                  }
                                                              });
                    }).detach();
    }

    void App::LoadTouchLayouts(bool reset, bool next)
    {
        if (!account_ || !account_->IsLoggedIn())
        {
            touchLayoutsViewModel_.TouchLayoutStatus(L"Sign in to manage touch layouts.");
            return;
        }
        if (reset)
        {
            touchLayoutHistory_.clear();
            touchLayoutCursor_.reset();
            touchLayoutNext_.reset();
        }
        else if (next)
        {
            if (!touchLayoutNext_) return;
            touchLayoutHistory_.push_back(touchLayoutCursor_);
            touchLayoutCursor_ = touchLayoutNext_;
        }
        else
        {
            if (touchLayoutHistory_.empty()) return;
            touchLayoutCursor_ = touchLayoutHistory_.back();
            touchLayoutHistory_.pop_back();
        }
        const auto mode = touchLayoutsViewModel_.TouchLayoutModeIndex();
        const auto cursor = touchLayoutCursor_;
        auto query = std::wstring(touchLayoutsViewModel_.TouchLayoutSearch());
        while (!query.empty() && iswspace(query.front())) query.erase(query.begin());
        while (!query.empty() && iswspace(query.back())) query.pop_back();
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        touchLayoutsViewModel_.TouchLayoutStatus(L"Loading touch layouts…");
        std::thread([weak = get_weak(), dispatcher, mode, cursor, query = std::move(query)]
                    {
                        std::vector<std::tuple<std::wstring, std::wstring, std::wstring>> rows;
                        std::optional<std::wstring> nextCursor;
                        std::wstring error;
                        int code{ ::Osmium::Core::OsmiumErrorCode::NetworkError };
                        if (auto app = weak.get())
                        {
                            try
                            {
                                ::Osmium::Core::AccountApiResult result;
                                if (mode == 0) result = app->account_->GetTouchLayouts(cursor
                                                                                       ? std::optional<std::wstring_view>(*cursor) : std::nullopt);
                                else
                                {
                                    const std::wstring_view view = mode == 1 ? L"inbox" : L"market";
                                    result = app->account_->GetLayoutExchange(view,
                                                                              cursor ? std::optional<std::wstring_view>(*cursor) : std::nullopt,
                                                                              mode == 2 && !query.empty() ? std::optional<std::wstring_view>(query) : std::nullopt,
                                                                              std::nullopt);
                                }
                                code = result.code;
                                if (!result.ok || !result.data || result.data.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object)
                                    error = L"Touch-layout request failed (" + std::to_wstring(code) + L")";
                                else
                                {
                                    const auto data = result.data.GetObject();
                                    if (data.HasKey(L"next") && data.GetNamedValue(L"next").ValueType() == winrt::Windows::Data::Json::JsonValueType::String)
                                        nextCursor = std::wstring(data.GetNamedString(L"next"));
                                    const auto key = mode == 0 ? L"presets" : L"items";
                                    if (data.HasKey(key)) for (auto const& value : data.GetNamedArray(key))
                                    {
                                        if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) continue;
                                        const auto item = value.GetObject();
                                        const auto id = std::wstring(item.GetNamedString(L"id", L""));
                                        const auto name = std::wstring(item.GetNamedString(L"name", L""));
                                        std::wstring details;
                                        if (mode == 2)
                                        {
                                            details = std::wstring(item.GetNamedString(L"game", L"")) + L" · " + std::to_wstring(static_cast<int>(item.GetNamedNumber(L"uses", 0))) + L" uses";
                                        }
                                        rows.emplace_back(id, name, std::move(details));
                                    }
                                }
                            }
                            catch (std::exception const& exception)
                            {
                                error = winrt::to_hstring(exception.what()).c_str();
                            }
                            catch (...)
                            {
                                error = L"Touch-layout request failed.";
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, mode, cursor, rows = std::move(rows),
                                                              nextCursor = std::move(nextCursor), error = std::move(error)]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->touchLayoutsViewModel_.SelectedLayouts(nullptr);
                                                                      app->touchLayoutsViewModel_.Layouts().Clear();
                                                                      for (auto const& [id, name, details] : rows)
                                                                      {
                                                                          app->touchLayoutsViewModel_.Layouts().Append(winrt::Osmium::ViewModels::ListEntry{ winrt::hstring(id), winrt::hstring(details.empty() ? name : name + L" · " + details) });
                                                                      }
                                                                      app->touchLayoutCursor_ = cursor;
                                                                      app->touchLayoutNext_ = std::move(nextCursor);
                                                                      app->touchLayoutsViewModel_.TouchLayoutStatus(error.empty() ?
                                                                                                                    (rows.empty() ? L"No touch layouts found." : L"Touch layouts loaded.") : error);
                                                                  }
                                                              });
                    }).detach();
    }

    void App::ImportSelectedTouchLayout()
    {
        if (touchLayoutsViewModel_.TouchLayoutModeIndex() == 0) return;
        auto item = touchLayoutsViewModel_.SelectedLayouts();
        if (!item) return;
        const auto id = std::wstring(item.Id());
        const auto view = touchLayoutsViewModel_.TouchLayoutModeIndex() == 1 ? std::wstring(L"inbox") : std::wstring(L"market");
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        touchLayoutsViewModel_.TouchLayoutStatus(L"Importing touch layout…");
        std::thread([weak = get_weak(), dispatcher, id, view]
                    {
                        bool ok{};
                        int code{ ::Osmium::Core::OsmiumErrorCode::NetworkError };
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->ImportTouchLayout(view, id); ok = result.ok; code = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->touchLayoutsViewModel_.TouchLayoutStatus(ok ? L"Touch layout imported." : L"Import failed (" + std::to_wstring(code) + L")");
                                                                      if (ok) app->LoadTouchLayouts(true);
                                                                  }
                                                              });
                    }).detach();
    }

    void App::RenameAccountDevice()
    {
        const std::wstring customName(remoteConnectViewModel_.RenameName());
        RunDeviceMutation(L"Renaming device…", [customName](::Osmium::Core::AccountService& account,
                                                            std::wstring const& deviceId)
                          {
                              return account.RenameDevice(deviceId, customName);
                          });
    }

    void App::RemoveAccountDevice()
    {
        RunDeviceMutation(L"Removing device…", [](::Osmium::Core::AccountService& account,
                                                  std::wstring const& deviceId)
                          {
                              return account.RemoveDevice(deviceId);
                          });
    }

    template <typename Mutation>
    void App::RunDeviceMutation(std::wstring_view progress, Mutation mutation)
    {
        if (selectedAccountDevice_.empty())
        {
            accountViewModel_.AccountStatus(L"Select a device first.");
            return;
        }
        const auto id = std::wstring(selectedAccountDevice_);
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(progress);
        std::thread([weak = get_weak(), dispatcher, id, mutation = std::move(mutation)]() mutable
                    {
                        int code = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        bool ok = false;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = mutation(*app->account_, id);
                                ok = result.ok;
                                code = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->accountViewModel_.AccountStatus(ok ? L"Device updated" : L"Device request failed (" +
                                                                                                           std::to_wstring(code) + L")");
                                                                      if (ok) app->RefreshAccountDevices();
                                                                  }
                                                              });
                    }).detach();
    }

    void App::SignIn()
    {
        try
        {
            InitializeAccount();
        }
        catch (winrt::hresult_error const& error)
        {
            accountViewModel_.AccountStatus(error.message());
            return;
        }
        const std::wstring email(accountViewModel_.AccountEmail());
        const std::wstring password(accountViewModel_.AccountPassword());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(L"Signing in…");
        std::thread([weak = get_weak(), dispatcher, email, password]
                    {
                        bool succeeded = false;
                        int code = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        std::wstring accountName;
                        std::wstring twoFaToken;
                        if (auto self = weak.get())
                        {
                            try
                            {
                                const WorkerApartment apartment;
                                const auto response = self->ResolveCaptcha(self->account_->Login(email, password), true);
                                succeeded = response.ok;
                                code = response.code;
                                twoFaToken = response.twoFaToken;
                                if (succeeded)
                                    accountName = self->account_->Username().empty() ? self->account_->Email() : self->account_->Username();
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher)
                        {
                            dispatcher.TryEnqueue([weak, succeeded, code, twoFaToken = std::move(twoFaToken), accountName = std::move(accountName)]
                                                  {
                                                      if (auto self = weak.get())
                                                      {
                                                          self->accountViewModel_.AccountPassword(L"");
                                                          if (code == ::Osmium::Core::OsmiumErrorCode::TwoFaRequired && !twoFaToken.empty())
                                                          {
                                                              self->twoFaToken_ = twoFaToken;
                                                              self->accountViewModel_.TwoFaCodeVisibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
                                                              self->accountViewModel_.AccountStatus(L"Enter the two-factor authentication code.");
                                                              return;
                                                          }
                                                          self->accountViewModel_.AccountStatus(succeeded ? L"Signed in as " + accountName :
                                                                                                AccountError(code, L"Sign-in failed with code "));
                                                          if (succeeded) self->OnAccountAuthenticated();
                                                          if (succeeded)
                                                          {
                                                              self->twoFaToken_.clear();
                                                              self->accountViewModel_.TwoFaCodeVisibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
                                                          }
                                                      }
                                                  });
                        }
                    }).detach();
    }

    void App::LookupRecovery()
    {
        try
        {
            InitializeAccount();
        }
        catch (winrt::hresult_error const& error)
        {
            accountViewModel_.AccountStatus(error.message()); return;
        }
        const std::wstring email(accountViewModel_.AccountEmail());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(L"Looking up recovery options…");
        std::thread([weak = get_weak(), dispatcher, email]
                    {
                        std::wstring token;
                        std::wstring options;
                        int code = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->LookupAccountRecovery(email);
                                code = result.code;
                                if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                                {
                                    auto data = result.data.GetObject();
                                    token = data.GetNamedString(L"recovery_token", L"");
                                    if (data.HasKey(L"channels"))
                                        for (auto const& entry : data.GetNamedArray(L"channels"))
                                        {
                                            if (entry.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) continue;
                                            auto channel = entry.GetObject();
                                            const auto kind = channel.GetNamedString(L"channel", L"");
                                            const auto masked = channel.GetNamedString(L"masked", L"");
                                            options += kind + L"  " + masked + L"\n";
                                        }
                                }
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, token = std::move(token), options = std::move(options), code]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->recoveryToken_ = token;
                                                                      app->accountViewModel_.RecoveryTokenStatus(token.empty() ?
                                                                                                                 L"No recovery options returned. Error " + std::to_wstring(code) : options);
                                                                  }
                                                              });
                    }).detach();
    }

    winrt::hstring App::SelectedRecoveryChannel() const
    {
        return accountViewModel_.RecoveryChannelIndex() == 1 ? L"recovery" : L"primary";
    }

    void App::SendPasswordResetCode()
    {
        if (recoveryToken_.empty())
        {
            accountViewModel_.AccountStatus(L"Find recovery options first."); return;
        }
        SendRecoveryAction(false);
    }

    void App::SendRecoveryLoginCode()
    {
        if (recoveryToken_.empty())
        {
            accountViewModel_.AccountStatus(L"Find recovery options first."); return;
        }
        SendRecoveryAction(true);
    }

    void App::SendRecoveryAction(bool login)
    {
        const auto token = std::wstring(recoveryToken_);
        const auto email = std::wstring(accountViewModel_.ConfirmEmail());
        const auto channel = std::wstring(SelectedRecoveryChannel());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(L"Sending recovery code…");
        std::thread([weak = get_weak(), dispatcher, token, email, channel, login]
                    {
                        int code = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        bool ok = false;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const WorkerApartment apartment;
                                const auto result = app->ResolveCaptcha(login ? app->account_->SendRecoveryLoginCode(token, email) :
                                                                        app->account_->SendPasswordResetCode(token, channel, email));
                                code = result.code;
                                ok = result.ok;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code]
                                                              {
                                                                  if (auto app = weak.get()) app->accountViewModel_.AccountStatus(ok ? L"Recovery code sent" :
                                                                                                                                  L"Could not send recovery code (" + std::to_wstring(code) + L")");
                                                              });
                    }).detach();
    }

    void App::ConfirmPasswordReset()
    {
        const auto token = std::wstring(recoveryToken_);
        const auto email = std::wstring(accountViewModel_.ConfirmEmail());
        const auto channel = std::wstring(SelectedRecoveryChannel());
        const std::wstring code(accountViewModel_.RecoveryCode());
        const std::wstring password(accountViewModel_.NewPassword());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        std::thread([weak = get_weak(), dispatcher, token, email, channel, code, password]
                    {
                        int resultCode = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        bool ok = false;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const WorkerApartment apartment;
                                const auto result = app->ResolveCaptcha(app->account_->ConfirmPasswordReset(token, channel, email, code, password));
                                resultCode = result.code;
                                ok = result.ok;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, resultCode]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->accountViewModel_.AccountStatus(ok ? L"Password reset" :
                                                                                                           L"Password reset failed (" + std::to_wstring(resultCode) + L")");
                                                                      if (ok) app->accountViewModel_.NewPassword(L"");
                                                                  }
                                                              });
                    }).detach();
    }

    void App::ConfirmRecoveryLogin()
    {
        const auto token = std::wstring(recoveryToken_);
        const auto email = std::wstring(accountViewModel_.ConfirmEmail());
        const std::wstring code(accountViewModel_.RecoveryCode());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        std::thread([weak = get_weak(), dispatcher, token, email, code]
                    {
                        bool ok = false;
                        int resultCode = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const WorkerApartment apartment;
                                const auto result = app->ResolveCaptcha(app->account_->ConfirmRecoveryLogin(token, email, code), true);
                                ok = result.ok;
                                resultCode = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, resultCode]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      if (ok) app->OnAccountAuthenticated();
                                                                      app->accountViewModel_.AccountStatus(ok ? L"Recovery login succeeded" : AccountError(resultCode, L"Recovery login failed with code "));
                                                                  }
                                                              });
                    }).detach();
    }

    void App::SendRegistrationCode()
    {
        try
        {
            InitializeAccount();
        }
        catch (winrt::hresult_error const& error)
        {
            accountViewModel_.AccountStatus(error.message());
            return;
        }
        const std::wstring email(accountViewModel_.AccountEmail());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(L"Requesting verification code…");
        std::thread([weak = get_weak(), dispatcher, email]
                    {
                        int code = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        bool ok = false;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const WorkerApartment apartment;
                                const auto result = app->ResolveCaptcha(app->account_->SendRegistrationCode(email));
                                ok = result.ok;
                                code = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code]
                                                              {
                                                                  if (auto app = weak.get()) app->accountViewModel_.AccountStatus(ok ?
                                                                                                                                  L"Verification code sent" : AccountError(code, L"Request failed with code "));
                                                              });
                    }).detach();
    }

    void App::CompleteRegistration()
    {
        try
        {
            InitializeAccount();
        }
        catch (winrt::hresult_error const& error)
        {
            accountViewModel_.AccountStatus(error.message());
            return;
        }
        const std::wstring email(accountViewModel_.AccountEmail());
        const std::wstring username(accountViewModel_.RegistrationUsername());
        const std::wstring password(accountViewModel_.AccountPassword());
        const std::wstring code(accountViewModel_.RegistrationCode());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(L"Creating account…");
        std::thread([weak = get_weak(), dispatcher, email, username, password, code]
                    {
                        int resultCode = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        bool ok = false;
                        std::wstring accountName;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const WorkerApartment apartment;
                                const auto result = app->ResolveCaptcha(app->account_->ConfirmRegistration(email, username, password, code), true);
                                ok = result.ok;
                                resultCode = result.code;
                                if (ok) accountName = app->account_->Username().empty()
                                    ? app->account_->Email() : app->account_->Username();
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, resultCode, accountName = std::move(accountName)]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->accountViewModel_.AccountStatus(ok ? L"Account created and signed in as " + accountName :
                                                                                                           AccountError(resultCode, L"Registration failed with code "));
                                                                      if (ok)
                                                                      {
                                                                          app->OnAccountAuthenticated();
                                                                          app->accountViewModel_.AccountPassword(L"");
                                                                          app->accountViewModel_.RegistrationCode(L"");
                                                                      }
                                                                  }
                                                              });
                    }).detach();
    }

    void App::VerifyTwoFa()
    {
        if (twoFaToken_.empty())
        {
            accountViewModel_.AccountStatus(L"Start sign-in first.");
            return;
        }
        const std::wstring token(twoFaToken_);
        const std::wstring code(accountViewModel_.TwoFaCode());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(L"Verifying code…");
        std::thread([weak = get_weak(), dispatcher, token, code]
                    {
                        bool succeeded = false;
                        int resultCode = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        if (auto self = weak.get())
                        {
                            try
                            {
                                const WorkerApartment apartment;
                                const auto result = self->ResolveCaptcha(self->account_->VerifyTwoFaLogin(token, code), true);
                                succeeded = result.ok;
                                resultCode = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, succeeded, resultCode]
                                                              {
                                                                  if (auto self = weak.get())
                                                                  {
                                                                      if (succeeded || resultCode == ::Osmium::Core::OsmiumErrorCode::TwoFaExpired)
                                                                      {
                                                                          self->twoFaToken_.clear();
                                                                          self->accountViewModel_.TwoFaCodeVisibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
                                                                      }
                                                                      if (succeeded) self->OnAccountAuthenticated();
                                                                      self->accountViewModel_.AccountStatus(succeeded ? L"Two-factor verification succeeded" :
                                                                                                            AccountError(resultCode, L"Verification failed with code "));
                                                                  }
                                                              });
                    }).detach();
    }

    void App::SignInWithKey()
    {
        try
        {
            InitializeAccount();
        }
        catch (winrt::hresult_error const& error)
        {
            accountViewModel_.AccountStatus(error.message());
            return;
        }
        const std::wstring key(accountViewModel_.LoginKey());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(L"Signing in with login key…");
        std::thread([weak = get_weak(), dispatcher, key]
                    {
                        bool succeeded = false;
                        int code = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        std::wstring accountName;
                        std::wstring twoFaToken;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const WorkerApartment apartment;
                                const auto result = app->ResolveCaptcha(app->account_->LoginWithKey(key), true);
                                succeeded = result.ok;
                                code = result.code;
                                twoFaToken = result.twoFaToken;
                                if (succeeded) accountName = app->account_->Username().empty()
                                    ? app->account_->Email() : app->account_->Username();
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, succeeded, code, twoFaToken = std::move(twoFaToken), accountName = std::move(accountName)]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      if (code == ::Osmium::Core::OsmiumErrorCode::TwoFaRequired && !twoFaToken.empty())
                                                                      {
                                                                          app->twoFaToken_ = twoFaToken;
                                                                          app->accountViewModel_.TwoFaCodeVisibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
                                                                          app->accountViewModel_.AccountStatus(L"Enter the two-factor authentication code.");
                                                                          app->accountViewModel_.LoginKey(L"");
                                                                          return;
                                                                      }
                                                                      app->accountViewModel_.AccountStatus(succeeded ? L"Signed in as " + accountName :
                                                                                                           AccountError(code, L"Sign-in failed with code "));
                                                                      if (succeeded) app->OnAccountAuthenticated();
                                                                      if (succeeded) app->accountViewModel_.LoginKey(L"");
                                                                  }
                                                              });
                    }).detach();
    }

    void App::SignInWithOAuth(std::wstring const& provider)
    {
        try
        {
            InitializeAccount();
        }
        catch (winrt::hresult_error const& error)
        {
            accountViewModel_.AccountStatus(error.message());
            return;
        }
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(L"Waiting for " + provider + L" authorization in your browser…");
        std::thread([weak = get_weak(), dispatcher, provider]
                    {
                        bool succeeded = false;
                        bool requiresTwoFa = false;
                        int code = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        std::wstring token;
                        std::wstring accountName;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->CompleteOAuthLogin(provider);
                                succeeded = result.ok;
                                requiresTwoFa = result.code == ::Osmium::Core::OsmiumErrorCode::TwoFaRequired;
                                code = result.code;
                                token = result.twoFaToken;
                                if (succeeded) accountName = app->account_->Username().empty()
                                    ? app->account_->Email() : app->account_->Username();
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, succeeded, requiresTwoFa, code,
                                                              token = std::move(token), accountName = std::move(accountName)]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      if (requiresTwoFa && !token.empty())
                                                                      {
                                                                          app->twoFaToken_ = token;
                                                                          app->accountViewModel_.TwoFaCodeVisibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
                                                                          app->accountViewModel_.AccountStatus(L"Enter the two-factor authentication code.");
                                                                      }
                                                                      else
                                                                      {
                                                                          if (succeeded) app->OnAccountAuthenticated();
                                                                          app->accountViewModel_.AccountStatus(succeeded ? L"Signed in as " + accountName :
                                                                                                               L"OAuth sign-in failed (" + std::to_wstring(code) + L")");
                                                                      }
                                                                  }
                                                              });
                    }).detach();
    }

    std::wstring App::SelectedOAuthProvider() const
    {
        switch (accountViewModel_.OauthProviderIndex())
        {
            case 1: return L"qq";
            case 2: return L"wechat";
            default: return L"google";
        }
    }

    void App::BindOAuthProvider()
    {
        const auto provider = SelectedOAuthProvider();
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountStatus(L"Complete provider authorization in your browser…");
        std::thread([weak = get_weak(), dispatcher, provider]
                    {
                        bool ok = false;
                        int code = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->CompleteOAuthBinding(provider);
                                ok = result.ok;
                                code = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code]
                                                              {
                                                                  if (auto app = weak.get()) app->accountViewModel_.AccountStatus(ok ? L"Provider linked" :
                                                                                                                                  L"Provider link failed (" + std::to_wstring(code) + L")");
                                                              });
                    }).detach();
    }

    void App::UnbindOAuthProvider()
    {
        const auto provider = SelectedOAuthProvider();
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        std::thread([weak = get_weak(), dispatcher, provider]
                    {
                        bool ok = false;
                        int code = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->UnbindOAuthProvider(provider);
                                ok = result.ok;
                                code = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code]
                                                              {
                                                                  if (auto app = weak.get()) app->accountViewModel_.AccountStatus(ok ? L"Provider unlinked" :
                                                                                                                                  L"Provider unlink failed (" + std::to_wstring(code) + L")");
                                                              });
                    }).detach();
    }

    void App::SignOut()
    {
        quickLaunchSigningOut_ = true;
        ++deviceListRevision_;
        ApplyAccountDeviceList({});
        if (quickLaunchHost_) quickLaunchHost_->UpdatePolicy({}, std::wstring(deviceId_), false, false);
        RunAccountAction(L"Signing out…", L"Signed out",
                         [](::Osmium::Core::AccountService& account)
                         {
                             return account.LogoutRemote();
                         });
        accountViewModel_.AccountStatus(L"Not signed in");
    }

    template<typename Operation>
    void App::RunAccountAction(std::wstring const& progress, std::wstring const& success, Operation&& operation)
    {
        try
        {
            InitializeAccount();
        }
        catch (winrt::hresult_error const& error)
        {
            accountViewModel_.AccountSecurityStatus(error.message());
            return;
        }
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountSecurityStatus(progress);
        std::thread([weak = get_weak(), dispatcher, success, operation = std::forward<Operation>(operation)]() mutable
                    {
                        bool ok = false;
                        int code = ::Osmium::Core::OsmiumErrorCode::NetworkError;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const WorkerApartment apartment;
                                const auto result = app->ResolveCaptcha(operation(*app->account_));
                                ok = result.ok;
                                code = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code, success]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      if (success == L"Signed out")
                                                                      {
                                                                          app->quickLaunchSigningOut_ = false;
                                                                          if (app->signaling_) app->signaling_->UpdateAuthToken(app->account_->CurrentLtoken());
                                                                      }
                                                                      app->UpdateQuickLaunchPolicy();
                                                                      app->accountViewModel_.AccountSecurityStatus(ok ? success :
                                                                                                                   AccountError(code, L"Request failed with code "));
                                                                      if (ok)
                                                                      {
                                                                          app->accountViewModel_.AccountSecurityStatus(success + L" · email " +
                                                                                                                       (app->account_->HasEmail() ? L"set" : L"missing") + L" · password " +
                                                                                                                       (app->account_->HasPassword() ? L"set" : L"missing") + L" · 2FA " +
                                                                                                                       (app->account_->TwoFaEnabled() ? L"enabled" : L"disabled") + L" · recovery " +
                                                                                                                       (app->account_->RecoveryEmail().empty() ? L"not set" : L"set"));
                                                                      }
                                                                  }
                                                              });
                    }).detach();
    }

    void App::StartTwoFaSetup()
    {
        try
        {
            InitializeAccount();
        }
        catch (winrt::hresult_error const& error)
        {
            accountViewModel_.AccountSecurityStatus(error.message()); return;
        }
        const auto password = std::wstring(accountViewModel_.TwoFaPassword());
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountSecurityStatus(L"Starting two-factor setup…");
        std::thread([weak = get_weak(), dispatcher, password]
                    {
                        bool ok{};
                        int code{ ::Osmium::Core::OsmiumErrorCode::NetworkError };
                        std::wstring token, secret, uri;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->StartTwoFaSetup(password);
                                ok = result.ok;
                                code = result.code;
                                if (ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                                {
                                    const auto data = result.data.GetObject();
                                    token = std::wstring(data.GetNamedString(L"setup_token", L""));
                                    secret = std::wstring(data.GetNamedString(L"secret", L""));
                                    uri = std::wstring(data.GetNamedString(L"otpauth_uri", L""));
                                }
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code, token = std::move(token), secret = std::move(secret), uri = std::move(uri)]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->twoFaSetupToken_ = token;
                                                                      app->accountViewModel_.TwoFaSetupInfo(ok ? L"Secret: " + secret + L"\n" + uri : L"2FA setup failed with code " + std::to_wstring(code));
                                                                      app->accountViewModel_.AccountSecurityStatus(ok ? L"Scan the authenticator URI and enter its current code." : L"Two-factor setup failed.");
                                                                  }
                                                              });
                    }).detach();
    }

    void App::ConfirmTwoFaSetup()
    {
        const auto token = twoFaSetupToken_;
        const auto code = std::wstring(accountViewModel_.TwoFaSetupCode());
        if (token.empty())
        {
            accountViewModel_.AccountSecurityStatus(L"Start 2FA setup first."); return;
        }
        RunAccountAction(L"Confirming two-factor authentication…", L"Two-factor authentication enabled",
                         [token, code](::Osmium::Core::AccountService& account)
                         {
                             return account.ConfirmTwoFaSetup(token, code);
                         });
    }

    void App::RemoveTwoFa()
    {
        const auto password = std::wstring(accountViewModel_.TwoFaPassword());
        RunAccountAction(L"Removing two-factor authentication…", L"Two-factor authentication removed",
                         [password](::Osmium::Core::AccountService& account)
                         {
                             return account.RemoveTwoFa(password);
                         });
    }

    void App::SendLoginKeyCreationCode()
    {
        const auto email = std::wstring(accountViewModel_.LoginKeyConfirmEmail());
        RunAccountAction(L"Sending login-key code…", L"Login-key verification code sent",
                         [email](::Osmium::Core::AccountService& account)
                         {
                             return account.StartCreateLoginKeySendCode(email);
                         });
    }

    void App::RefreshLoginKeys()
    {
        try
        {
            InitializeAccount();
        }
        catch (...)
        {
            accountViewModel_.AccountSecurityStatus(L"Could not initialize the account service."); return;
        }
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        std::thread([weak = get_weak(), dispatcher]
                    {
                        int code{ ::Osmium::Core::OsmiumErrorCode::NetworkError };
                        std::vector<std::pair<std::wstring, std::wstring>> keys;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->GetLoginKeys();
                                code = result.code;
                                if (result.ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                                {
                                    const auto data = result.data.GetObject();
                                    if (data.HasKey(L"keys"))
                                        for (auto const& value : data.GetNamedArray(L"keys"))
                                        {
                                            if (value.ValueType() != winrt::Windows::Data::Json::JsonValueType::Object) continue;
                                            auto item = value.GetObject();
                                            std::wstring id(item.GetNamedString(L"id", L""));
                                            std::wstring name(item.GetNamedString(L"name", L""));
                                            name += L" · ";
                                            name += std::wstring(item.GetNamedString(L"key_prefix", L""));
                                            keys.emplace_back(std::move(id), std::move(name));
                                        }
                                }
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, keys = std::move(keys), code]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->accountViewModel_.SelectedLoginKeys(nullptr);
                                                                      app->accountViewModel_.LoginKeys().Clear();
                                                                      for (auto const& [id, name] : keys)
                                                                      {
                                                                          app->accountViewModel_.LoginKeys().Append(winrt::Osmium::ViewModels::ListEntry{ winrt::hstring(id), winrt::hstring(name) });
                                                                      }
                                                                      if (keys.empty() && code != ::Osmium::Core::OsmiumErrorCode::Ok)
                                                                          app->accountViewModel_.AccountSecurityStatus(L"Could not load login keys (" + std::to_wstring(code) + L")");
                                                                  }
                                                              });
                    }).detach();
    }

    void App::CreateLoginKey()
    {
        const auto code = std::wstring(accountViewModel_.LoginKeyCreateCode());
        const auto name = std::wstring(accountViewModel_.LoginKeyCreateName());
        try
        {
            InitializeAccount();
        }
        catch (...)
        {
            accountViewModel_.AccountSecurityStatus(L"Could not initialize the account service."); return;
        }
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountSecurityStatus(L"Creating login key…");
        std::thread([weak = get_weak(), dispatcher, code, name]
                    {
                        bool ok{};
                        int error{ ::Osmium::Core::OsmiumErrorCode::NetworkError };
                        std::wstring key;
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->CreateLoginKey(code, name);
                                ok = result.ok;
                                error = result.code;
                                if (ok && result.data && result.data.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                                    key = std::wstring(result.data.GetObject().GetNamedString(L"login_key", L""));
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, error, key = std::move(key)]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->accountViewModel_.NewLoginKeyValue(ok ? L"Copy this key now: " + key : L"Login-key creation failed with code " + std::to_wstring(error));
                                                                      app->accountViewModel_.AccountSecurityStatus(ok ? L"Login key created." : L"Login-key creation failed.");
                                                                      if (ok) app->RefreshLoginKeys();
                                                                  }
                                                              });
                    }).detach();
    }

    void App::DeleteLoginKey()
    {
        auto item = accountViewModel_.SelectedLoginKeys();
        if (!item) return;
        const auto id = std::wstring(item.Id());
        try
        {
            InitializeAccount();
        }
        catch (...)
        {
            accountViewModel_.AccountSecurityStatus(L"Could not initialize the account service."); return;
        }
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        accountViewModel_.AccountSecurityStatus(L"Deleting login key…");
        std::thread([weak = get_weak(), dispatcher, id]
                    {
                        bool ok{};
                        int code{ ::Osmium::Core::OsmiumErrorCode::NetworkError };
                        if (auto app = weak.get())
                        {
                            try
                            {
                                const auto result = app->account_->DeleteLoginKey(id);
                                ok = result.ok;
                                code = result.code;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, ok, code]
                                                              {
                                                                  if (auto app = weak.get())
                                                                  {
                                                                      app->accountViewModel_.AccountSecurityStatus(ok ? L"Login key deleted" : L"Login-key deletion failed (" + std::to_wstring(code) + L")");
                                                                      if (ok) app->RefreshLoginKeys();
                                                                  }
                                                              });
                    }).detach();
    }

    void App::RefreshNativeAccountStatus()
    {
        RunAccountAction(L"Loading account profile…", L"Account profile refreshed",
                         [](::Osmium::Core::AccountService& account)
                         {
                             return account.RefreshAccountStatus();
                         });
    }

    void App::SendEmailChangeCode()
    {
        const std::wstring password(accountViewModel_.CurrentAccountPassword());
        const std::wstring newEmail(accountViewModel_.NewAccountEmail());
        RunAccountAction(L"Sending email verification code…", L"Email verification code sent",
                         [password, newEmail](::Osmium::Core::AccountService& account)
                         {
                             return account.SendEmailChangeCode(password, account.Email(), newEmail);
                         });
    }

    void App::ConfirmEmailChange()
    {
        const std::wstring password(accountViewModel_.CurrentAccountPassword());
        const std::wstring newEmail(accountViewModel_.NewAccountEmail());
        const std::wstring code(accountViewModel_.EmailChangeCode());
        RunAccountAction(L"Updating account email…", L"Account email updated",
                         [password, newEmail, code](::Osmium::Core::AccountService& account)
                         {
                             return account.ConfirmEmailChange(password, newEmail, code);
                         });
    }

    void App::SendPasswordSetupCode()
    {
        const std::wstring email(accountViewModel_.PasswordConfirmEmail());
        RunAccountAction(L"Sending password setup code…", L"Password setup code sent",
                         [email](::Osmium::Core::AccountService& account)
                         {
                             return account.SendSetPasswordCode(email);
                         });
    }

    void App::ConfirmPasswordSetup()
    {
        const std::wstring code(accountViewModel_.PasswordSetCode());
        const std::wstring password(accountViewModel_.NewAccountPassword());
        RunAccountAction(L"Setting account password…", L"Account password set",
                         [code, password](::Osmium::Core::AccountService& account)
                         {
                             return account.ConfirmSetPassword(code, password);
                         });
    }

    void App::SendRecoveryEmailCode()
    {
        const std::wstring password(accountViewModel_.CurrentAccountPassword());
        const std::wstring email(accountViewModel_.RecoveryEmail());
        RunAccountAction(L"Sending recovery email code…", L"Recovery email code sent",
                         [password, email](::Osmium::Core::AccountService& account)
                         {
                             return account.SendRecoveryEmailCode(password, account.Email(), email);
                         });
    }

    void App::ConfirmRecoveryEmail()
    {
        const std::wstring password(accountViewModel_.CurrentAccountPassword());
        const std::wstring email(accountViewModel_.RecoveryEmail());
        const std::wstring code(accountViewModel_.RecoveryEmailCode());
        RunAccountAction(L"Saving recovery email…", L"Recovery email saved",
                         [password, email, code](::Osmium::Core::AccountService& account)
                         {
                             return account.ConfirmRecoveryEmail(password, email, code);
                         });
    }

    void App::RemoveRecoveryEmail()
    {
        const std::wstring password(accountViewModel_.CurrentAccountPassword());
        const std::wstring code(accountViewModel_.RecoveryEmailCode());
        RunAccountAction(L"Removing recovery email…", L"Recovery email removed",
                         [password, code](::Osmium::Core::AccountService& account)
                         {
                             return account.RemoveRecoveryEmail(password, code);
                         });
    }

    void App::SendAccountLockCode()
    {
        const std::wstring email(accountViewModel_.ConfirmEmail());
        RunAccountAction(L"Sending account lock code…", L"Account lock code sent",
                         [email](::Osmium::Core::AccountService& account)
                         {
                             return account.SendLockCode(email);
                         });
    }

    void App::LockAccount()
    {
        const std::wstring code(accountViewModel_.AccountLockCode());
        RunAccountAction(L"Locking account…", L"Account locked",
                         [code](::Osmium::Core::AccountService& account)
                         {
                             return account.ConfirmLock(code);
                         });
    }

    void App::UnlockAccount()
    {
        const std::wstring code(accountViewModel_.AccountLockCode());
        RunAccountAction(L"Unlocking account…", L"Account unlocked",
                         [code](::Osmium::Core::AccountService& account)
                         {
                             return account.ConfirmUnlock(code, L"primary");
                         });
    }

    ::Osmium::Core::ShellCredentialStore App::CredentialStore() const
    {
        PWSTR localAppData = nullptr;
        winrt::check_hresult(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &localAppData));
        const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> folder(localAppData, CoTaskMemFree);
        return ::Osmium::Core::ShellCredentialStore(folder.get());
    }

    void App::RefreshShellCredentialList()
    {
        try
        {
            const auto store = CredentialStore();
            std::wstring list = L"Saved device IDs";
            for (const auto& id : store.ListDevices()) list += L"\n" + id;
            settingsViewModel_.StoredCredentials(list);
        }
        catch (std::exception const& error)
        {
            settingsViewModel_.StoredCredentials(winrt::to_hstring(error.what()));
        }
    }

    winrt::fire_and_forget App::ChoosePrivacyWallpaper()
    {
        auto self = get_strong();
        try
        {
            auto picker = winrt::Microsoft::Windows::Storage::Pickers::FileOpenPicker{ self->window_.AppWindow().Id() };
            picker.FileTypeFilter().Append(L".jpg");
            picker.FileTypeFilter().Append(L".jpeg");
            picker.FileTypeFilter().Append(L".png");
            picker.FileTypeFilter().Append(L".bmp");
            const auto file = co_await picker.PickSingleFileAsync();
            if (!file) co_return;
            const auto jpeg = ::Osmium::Core::WindowsWallpaper::ReadPrivacyWallpaper(
                std::filesystem::path(file.Path().c_str()));
            if (jpeg.empty())
            {
                self->m_overviewViewModel.Status(L"The selected privacy wallpaper could not be decoded.");
                co_return;
            }
            const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            const auto path = settings.DataDirectory() / std::wstring(::Osmium::Core::WindowsWallpaper::PrivacyWallpaperFileName);
            ::Osmium::Core::DpapiStorage::WriteBytesAtomic(path, std::as_bytes(std::span(jpeg)));
            ::Osmium::Core::SyncProfileFileToService(path, L"privacy-wallpaper.jpg");
            self->settingsModel_.HostUsePrivacyWallpaper = true;
            settings.SaveSettings(self->settingsModel_);
            self->settingsViewModel_.HostUsePrivacyWallpaper(true);
            if (self->remoteSessions_) self->remoteSessions_->UpdateProfile(settings.ReadLocalProfile());
            self->m_overviewViewModel.Status(L"Privacy wallpaper saved.");
        }
        catch (winrt::hresult_error const& error)
        {
            self->m_overviewViewModel.Status(error.message());
        }
        catch (std::exception const& error)
        {
            self->m_overviewViewModel.Status(winrt::to_hstring(error.what()));
        }
    }

    void App::ResetPrivacyWallpaper()
    {
        try
        {
            const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            const auto path = settings.DataDirectory() / std::wstring(::Osmium::Core::WindowsWallpaper::PrivacyWallpaperFileName);
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
            if (::Osmium::Core::IsServiceAutoStartEnabled())
            {
                const auto servicePath = ::Osmium::Core::GetServiceProfileDirectory() /
                    std::wstring(::Osmium::Core::WindowsWallpaper::PrivacyWallpaperFileName);
                std::filesystem::remove(servicePath, ignored);
            }
            settingsModel_.HostUsePrivacyWallpaper = false;
            settings.SaveSettings(settingsModel_);
            settingsViewModel_.HostUsePrivacyWallpaper(false);
            if (remoteSessions_) remoteSessions_->UpdateProfile(settings.ReadLocalProfile());
            m_overviewViewModel.Status(L"Privacy wallpaper reset.");
        }
        catch (std::exception const& error)
        {
            m_overviewViewModel.Status(winrt::to_hstring(error.what()));
        }
    }

    void App::ShowCachedWallpaper()
    {
        try
        {
            EnsureWallpaperStore();
            const auto path = wallpapers_->GetWallpaperPath(settingsViewModel_.WallpaperDeviceId().c_str());
            settingsViewModel_.WallpaperPath(path.empty() ? L"No cached wallpaper." : path.native());
        }
        catch (std::exception const& error)
        {
            settingsViewModel_.WallpaperPath(winrt::to_hstring(error.what()));
        }
    }

    void App::DeleteCachedWallpaper()
    {
        try
        {
            EnsureWallpaperStore();
            wallpapers_->RemoveWallpaper(settingsViewModel_.WallpaperDeviceId().c_str());
            RefreshPeerDetails();
            ShowCachedWallpaper();
        }
        catch (std::exception const& error)
        {
            settingsViewModel_.WallpaperPath(winrt::to_hstring(error.what()));
        }
    }

    void App::EnsureWallpaperStore()
    {
        if (wallpapers_) return;
        const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
        wallpapers_ = std::make_unique<::Osmium::Core::DeviceWallpaperStore>(settings.DataDirectory(), logging_.get());
    }

    void App::ClearLogs()
    {
        try
        {
            const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            if (!logging_) logging_ = std::make_unique<::Osmium::Core::LoggingService>(settings.DataDirectory());
            const auto result = logging_->ClearLogs();
            settingsViewModel_.LogStatus(L"Removed " + std::to_wstring(result.first) + L" files · " +
                                         std::to_wstring(result.second / 1024) + L" KB freed");
        }
        catch (std::exception const& error)
        {
            settingsViewModel_.LogStatus(winrt::to_hstring(error.what()));
        }
    }

    void App::SaveShellCredential()
    {
        try
        {
            const auto store = CredentialStore();
            const auto id = ::Osmium::Core::ShellCredentialStore::DeviceId(settingsViewModel_.CredentialDeviceId().c_str());
            const ::Osmium::Core::ShellCredential value{
                settingsViewModel_.CredentialUsername().c_str(), settingsViewModel_.CredentialSecret().c_str(),
                settingsViewModel_.CredentialPrivateKey().c_str(), settingsViewModel_.CredentialHostKey().c_str() };
            const auto encrypted = store.Encrypt(id, settingsViewModel_.Passphrase().c_str(), value);
            store.Write(id, encrypted);
            settingsViewModel_.Passphrase(L"");
            settingsViewModel_.CredentialSecret(L"");
            RefreshShellCredentialList();
        }
        catch (std::exception const& error)
        {
            ShowErrorDialog(winrt::to_hstring(error.what()));
        }
        catch (winrt::hresult_error const& error)
        {
            ShowErrorDialog(error.message());
        }
    }

    void App::LoadShellCredential()
    {
        try
        {
            const auto id = ::Osmium::Core::ShellCredentialStore::DeviceId(settingsViewModel_.CredentialDeviceId().c_str());
            const auto store = CredentialStore();
            const auto envelope = store.Read(id);
            if (envelope.empty()) throw std::runtime_error("No shell credential is saved for this device.");
            const auto value = store.Decrypt(id, settingsViewModel_.Passphrase().c_str(), envelope);
            settingsViewModel_.CredentialUsername(value.username);
            settingsViewModel_.CredentialSecret(value.secret);
            settingsViewModel_.CredentialPrivateKey(value.privateKey);
            settingsViewModel_.CredentialHostKey(value.hostKey);
            RefreshShellCredentialList();
        }
        catch (std::exception const& error)
        {
            ShowErrorDialog(winrt::to_hstring(error.what()));
        }
        catch (winrt::hresult_error const& error)
        {
            ShowErrorDialog(error.message());
        }
    }

    void App::WakeDevice()
    {
        try
        {
            const auto result = ::Osmium::Core::SendMagicPackets(settingsViewModel_.WakeMac(), settingsViewModel_.WakeBroadcast());
            if (result.macsCount == 0)
            {
                settingsViewModel_.WakeResult(L"Enter a valid unicast MAC address.");
                return;
            }
            settingsViewModel_.WakeResult(L"Sent " + std::to_wstring(result.packetsSent) + L" magic packets.");
        }
        catch (winrt::hresult_error const& error)
        {
            settingsViewModel_.WakeResult(error.message());
        }
    }

    void App::OnSettingsOpened()
    {
        RefreshShellCredentialList();
        settingsViewModel_.WallpaperDeviceId(deviceId_);
        if (logging_)
        {
            const auto stats = logging_->StorageStats();
            settingsViewModel_.LogStatus(std::to_wstring(stats.first) + L" files · " +
                                         std::to_wstring(stats.second / 1024) + L" KB");
        }
    }

    void App::SavePreferences()
    {
        try
        {
            const winrt::hstring language = settingsViewModel_.LanguageIndex() == 1 ? L"zh-CN" : L"en-US";
            const winrt::hstring theme = settingsViewModel_.ThemeIndex() == 1 ? L"Dark" :
                settingsViewModel_.ThemeIndex() == 2 ? L"System" : L"Light";
            const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            settings.SavePreferences(language, theme);
            settingsModel_ = settings.ReadSettings();
            settingsModel_.Language = std::wstring(language);
            ::Osmium::Core::LocalizationService::ApplyLanguage(settingsModel_.Language);
            RefreshConnectCooldown(true);
            settingsModel_.UiTheme = settingsViewModel_.ThemeIndex() == 1 ? ::Osmium::Core::AppThemePreference::Dark :
                settingsViewModel_.ThemeIndex() == 2 ? ::Osmium::Core::AppThemePreference::System : ::Osmium::Core::AppThemePreference::Light;
            settingsModel_.ConnectionMode = static_cast<::Osmium::Core::RemoteConnectionMode>(std::clamp(settingsViewModel_.ConnectionModeIndex(), 0, 3));
            settingsModel_.CloseToTray = settingsViewModel_.CloseToTray();
            settingsModel_.HideToTrayOnMinimize = settingsViewModel_.HideToTrayOnMinimize();
            settingsModel_.AllowRemoteControl = settingsViewModel_.AllowRemoteControl();
            settingsModel_.RequireApprovalDialog = settingsViewModel_.RequireApproval();
            settingsModel_.EnableEncryption = settingsViewModel_.EnableEncryption();
            settingsModel_.HostAllowRemotePower = settingsViewModel_.HostAllowRemotePower();
            settingsModel_.HostAllowQuickLaunch = settingsViewModel_.HostAllowQuickLaunch();
            settingsModel_.HostAllowFileTransfer = settingsViewModel_.HostAllowFileTransfer();
            settingsModel_.HostAllowVirtualKeyboard = settingsViewModel_.HostAllowVirtualKeyboard();
            settingsModel_.HostUsePrivacyWallpaper = settingsViewModel_.HostUsePrivacyWallpaper();
            settingsModel_.EnableSharedClipboard = settingsViewModel_.EnableSharedClipboard();
            settingsModel_.SharedClipboardSyncImages = settingsViewModel_.SharedClipboardImages();
            settingsModel_.HostAllowPrivacyScreen = settingsViewModel_.HostAllowPrivacyScreen();
            auto readNumber = [](winrt::hstring const& text, int fallback)
                {
                    try
                    {
                        return std::stoi(std::wstring(text));
                    }
                    catch (...)
                    {
                        return fallback;
                    }
                };
            settingsModel_.HostMaxWidth = std::clamp(readNumber(settingsViewModel_.HostMaxWidth(), settingsModel_.HostMaxWidth), 0, 8192);
            settingsModel_.HostMaxHeight = std::clamp(readNumber(settingsViewModel_.HostMaxHeight(), settingsModel_.HostMaxHeight), 0, 4320);
            settingsModel_.HostMaxFps = std::clamp(readNumber(settingsViewModel_.HostMaxFps(), settingsModel_.HostMaxFps), 10, 460);
            settingsModel_.HostMaxBitrateKbps = std::clamp(readNumber(settingsViewModel_.HostMaxBitrate(), settingsModel_.HostMaxBitrateKbps), 1000, 500000);
            settings.SaveSettings(settingsModel_);
            UpdateQuickLaunchPolicy();
            if (remotePower_) remotePower_->UpdateSettings(settingsModel_);
            const winrt::hstring policy = settingsViewModel_.RefreshPolicyIndex() == 0 ? L"ManualOnly" :
                settingsViewModel_.RefreshPolicyIndex() == 2 ? L"OnAppStartup" : L"AfterEachSession";
            settings.SaveAccessCodeSettings(settingsViewModel_.FixedAccessCode(), settingsViewModel_.UseFixedAccessCode(), policy);
            ::Osmium::Core::SetAutoStartEnabled(settingsViewModel_.AutoStart());
            if (remoteSessions_) remoteSessions_->UpdateProfile(settings.ReadLocalProfile());
            if (remoteSessions_) remoteSessions_->UpdateSettings(settingsModel_);
            if (signaling_)
            {
                const auto profile = settings.ReadLocalProfile();
                const auto power = ::Osmium::Core::CollectLocalPowerProfile(profile.hostAllowRemotePower);
                signaling_->UpdateStatus(profile.allowRemoteControl, power.allowRemotePower, profile.hostAllowQuickLaunch,
                                         profile.deviceName, power.macAddresses, power.broadcastAddresses, power.wolReady);
            }
            if (settingsViewModel_.ServiceAutoStart() != ::Osmium::Core::IsServiceAutoStartEnabled())
                RequestServiceAutoStart(settingsViewModel_.ServiceAutoStart(), settings);
            window_.ApplyTheme(theme == L"Dark" ? winrt::Microsoft::UI::Xaml::ElementTheme::Dark :
                               theme == L"Light" ? winrt::Microsoft::UI::Xaml::ElementTheme::Light : winrt::Microsoft::UI::Xaml::ElementTheme::Default);
            window_.NavigateTo(L"Overview");
            m_overviewViewModel.Status(L"Settings saved");
        }
        catch (winrt::hresult_error const& error)
        {
            ShowErrorDialog(error.message());
        }
    }

    void App::CopyDeviceId()
    {
        if (!::Osmium::Core::ClipboardService::WriteText(deviceId_))
            ShowErrorDialog(L"Could not write the device ID to the clipboard.");
    }

    void App::RegenerateAccessCode()
    {
        try
        {
            const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            settings.RegenerateTemporaryAccessCode();
            Refresh();
        }
        catch (winrt::hresult_error const& error)
        {
            ShowErrorDialog(error.message());
        }
    }

    void App::SaveDeviceName()
    {
        try
        {
            const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            settings.SaveDeviceName(m_overviewViewModel.DeviceName());
            Refresh();
        }
        catch (winrt::hresult_error const& error)
        {
            ShowErrorDialog(error.message());
        }
    }

    void App::Refresh()
    {
        m_overviewViewModel.HasDeviceId(false);
        deviceId_.clear();
        try
        {
            const ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            if (!identityInitialized_)
            {
                settings.EnsureIdentity();
                identityInitialized_ = true;
            }
            if (!logging_) logging_ = std::make_unique<::Osmium::Core::LoggingService>(settings.DataDirectory());
            const auto profile = settings.ReadLocalProfile();
            settingsModel_ = settings.ReadSettings();
            RefreshRecentSessions();
            ::Osmium::Core::LocalizationService::Initialize(settingsModel_.Language);
            RefreshConnectCooldown(true);
            InitializeAccount();
            RefreshOAuthProviders();
            StartLtokenRefresh();
            if (!signaling_)
            {
                signaling_ = std::make_unique<::Osmium::Core::SignalingClient>(*logging_);
                const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
                signaling_->SetMessageHandler([weak = get_weak(), dispatcher](
                    winrt::Windows::Data::Json::JsonObject const& message)
                    {
                        const auto type = message.GetNamedString(L"type", L"unknown");
                        if (auto app = weak.get()) app->HandleRemotePowerMessage(message);
                        if (!dispatcher) return;
                        dispatcher.TryEnqueue([weak, type, message]
                                              {
                                                  if (auto app = weak.get())
                                                  {
                                                      if (type == L"announcement_push") app->HandleAnnouncementMessage(message);
                                                      else if (type == L"quick_launch_browse_req" || type == L"quick_launch_validate_req" || type == L"quick_launch_start_req" || type == L"quick_launch_cancel") app->HandleQuickLaunchMessage(message);
                                                      else if (type == L"registered") app->accountViewModel_.AccountStatus(L"Connected to signaling server");
                                                      else if (type == L"auth_updated") app->accountViewModel_.AccountStatus(L"Account authentication updated");
                                                      else if (type == L"connect_challenge") app->accountViewModel_.AccountStatus(L"Incoming remote connection challenge");
                                                      else if (type == L"connect_reject") app->accountViewModel_.AccountStatus(L"Remote connection rejected");
                                                      else if (type == L"bridge_ready") app->accountViewModel_.AccountStatus(L"Remote transport bridge ready");
                                                      else if (type == L"quick_launch_start_res") app->HandleQuickLaunchStartResponse(message);
                                                      else if (type == L"quick_launch_apps_sync") app->RefreshQuickLaunchApps();
                                                      else if (type == L"account_devices_sync") app->HandleAccountDeviceSync(message);
                                                      else if (type == L"quick_launch_browse_res") app->HandleQuickLaunchBrowseResponse(message);
                                                      else if (type == L"quick_launch_validate_res") app->HandleQuickLaunchValidateResponse(message);
                                                  }
                                              });
                    });
                if (!engine_) engine_ = std::make_unique<::Osmium::Core::Engine>(&LogNative);
                EnsureWallpaperStore();
                remoteSessions_ = std::make_unique<::Osmium::Core::RemoteSessionCoordinator>(
                    *engine_, *signaling_, *account_, settings, *logging_, *wallpapers_);
                quickLaunchHost_ = std::make_unique<::Osmium::Core::QuickLaunchHostService>(*signaling_, *remoteSessions_, *logging_);
                quickLaunchHost_->UpdatePolicy(account_->IsLoggedIn() && !account_->IsLocked() ? account_->UserId() : std::wstring{},
                                               std::wstring(profile.deviceId), profile.hostAllowQuickLaunch, profile.allowRemoteControl);
                fileWorkspaceQueue_ = std::make_unique<::Osmium::Core::FileWorkspaceQueue>(
                    [weak = get_weak()](::Osmium::Core::FileJobInput const& input,
                                        std::function<void(std::int64_t)> const& progress,
                                        std::function<void(std::wstring)> const& destination, std::stop_token cancellation)
                    {
                        auto app = weak.get();
                        if (!app || !app->remoteSessions_) throw ::Osmium::Core::FileWorkspaceException("session");
                        if (input.Upload)
                        {
                            auto remotePath = app->remoteSessions_->UploadWorkspaceFile(
                                std::filesystem::path(input.Source), input.Target, input.Size, progress, cancellation);
                            destination(remotePath);
                            return remotePath;
                        }
                        auto target = std::filesystem::path(input.Target);
                        auto localPath = app->remoteSessions_->DownloadWorkspaceFile(
                            input.Source, target.parent_path(), input.Size, progress, cancellation,
                            target.filename().native());
                        destination(localPath.wstring());
                        return localPath.wstring();
                    }, std::clamp(settingsModel_.ParallelFileTransfers, 1, ::Osmium::Core::FileWorkspaceQueue::MaxParallelFiles));

                const auto sessionDispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
                remoteSessions_->SetClientWindowHandler([weak = get_weak(), dispatcher = sessionDispatcher](std::wstring const& id)
                                                        {
                                                            return dispatcher && dispatcher.TryEnqueue([weak, id]
                                                                                                       {
                                                                                                           auto session = ::Osmium::Core::EmbeddedClientSession::Find(id);
                                                                                                           if (!session || session->StopRequested()) return;
                                                                                                           auto app = weak.get();
                                                                                                           if (!app || app->exiting_ || app->remoteSessionWindow_)
                                                                                                           {
                                                                                                               session->RequestStop();
                                                                                                               return;
                                                                                                           }
                                                                                                           try
                                                                                                           {
                                                                                                               winrt::Osmium::UI::Xaml::View::Windows::RemoteSessionWindow window;
                                                                                                               if (!window.AttachSession(winrt::hstring(id)))
                                                                                                               {
                                                                                                                   session->RequestStop();
                                                                                                                   window.Close();
                                                                                                                   return;
                                                                                                               }
                                                                                                               app->remoteSessionWindow_ = window;
                                                                                                               window.Closed([weak](auto const& sender, auto const&)
                                                                                                                             {
                                                                                                                                 if (auto owner = weak.get())
                                                                                                                                 {
                                                                                                                                     if (owner->remoteSessionWindow_ == sender) owner->remoteSessionWindow_ = nullptr;
                                                                                                                                     try
                                                                                                                                     {
                                                                                                                                         const auto preferences = ::Osmium::Core::SettingsService(::Osmium::Core::ExecutableDirectory()).ReadSettings();
                                                                                                                                         owner->settingsModel_ = preferences;
                                                                                                                                         if (owner->remoteSessions_) owner->remoteSessions_->UpdateSettings(preferences);
                                                                                                                                     }
                                                                                                                                     catch (...)
                                                                                                                                     {
                                                                                                                                     }
                                                                                                                                 }
                                                                                                                             });
                                                                                                               window.Activate();
                                                                                                               app->RememberRemoteSession(session->DeviceId());
                                                                                                           }
                                                                                                           catch (...)
                                                                                                           {
                                                                                                               session->RequestStop();
                                                                                                               app->CloseRemoteSessionWindow();
                                                                                                           }
                                                                                                       });
                                                        });
                remoteSessions_->SetClientFinishedHandler([weak = get_weak(), dispatcher](std::wstring const& id)
                                                          {
                                                              if (dispatcher) dispatcher.TryEnqueue([weak, id]
                                                                                                    {
                                                                                                        if (auto app = weak.get(); app && !app->exiting_)
                                                                                                        {
                                                                                                            if (app->activeConnectSessionId_ == id)
                                                                                                            {
                                                                                                                app->activeConnectSessionId_.clear();
                                                                                                                app->remoteConnectViewModel_.IsConnecting(false);
                                                                                                            }
                                                                                                            app->RefreshPeerDetails();
                                                                                                        }
                                                                                                    });
                                                          });
                remoteSessions_->SetStateHandler([weak = get_weak(), dispatcher](std::wstring const& state)
                                                 {
                                                     if (dispatcher) dispatcher.TryEnqueue([weak, state]
                                                                                           {
                                                                                               if (auto app = weak.get())
                                                                                               {
                                                                                                   app->remoteConnectViewModel_.Status(state);
                                                                                                   if (app->trayIcon_) app->trayIcon_.SetTooltip(L"Osmium · " + state);
                                                                                                   if (app->taskbarFlash_)
                                                                                                   {
                                                                                                       const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(app->window_.AppWindow().Id());
                                                                                                       if (state == L"Hosting an authenticated remote session")
                                                                                                           app->taskbarFlash_->SetSolidRed(reinterpret_cast<std::uintptr_t>(hwnd));
                                                                                                       else if (state == L"Remote session ended")
                                                                                                           app->taskbarFlash_->Clear(reinterpret_cast<std::uintptr_t>(hwnd));
                                                                                                   }
                                                                                               }
                                                                                           });
                                                 });
                remoteSessions_->SetApprovalHandler([weak = get_weak(), dispatcher](
                    std::wstring const& deviceName, std::wstring const& deviceId)
                    {
                        if (!dispatcher) return false;
                        auto result = std::make_shared<std::promise<bool>>();
                        auto future = result->get_future();
                        if (!dispatcher.TryEnqueue([weak, deviceName, deviceId, result]
                                                   {
                                                       if (auto app = weak.get()) app->ShowIncomingSessionApproval(deviceName, deviceId, result);
                                                       else try
                                                       {
                                                           result->set_value(false);
                                                       }
                                                       catch (...)
                                                       {
                                                       }
                                                   })) return false;
                        if (future.wait_for(std::chrono::seconds(60)) != std::future_status::ready) return false;
                        return future.get();
                    });
                remoteSessions_->SetPortMappingApprovalHandler([weak = get_weak(), dispatcher](
                    std::wstring_view address, int port, std::stop_token cancellation)
                    {
                        if (!dispatcher || cancellation.stop_requested()) return false;
                        auto result = std::make_shared<std::promise<bool>>();
                        auto future = result->get_future();
                        const auto target = std::wstring(address);
                        if (!dispatcher.TryEnqueue([weak, target, port, result]
                                                   {
                                                       if (auto app = weak.get()) app->ShowPortMappingApproval(target, port, result);
                                                       else try
                                                       {
                                                           result->set_value(false);
                                                       }
                                                       catch (...)
                                                       {
                                                       }
                                                   })) return false;
                        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(55);
                        while (future.wait_for(std::chrono::milliseconds(50)) != std::future_status::ready)
                            if (cancellation.stop_requested() || std::chrono::steady_clock::now() >= deadline) return false;
                        return future.get();
                    });
                remotePower_ = std::make_unique<::Osmium::Core::RemotePowerService>(settingsModel_, *account_, *logging_,
                                                                                    [weak = get_weak()]
                                                                                    {
                                                                                        if (auto app = weak.get(); app && app->remoteSessions_) app->remoteSessions_->StopHostSessions();
                                                                                    });
                signaling_->Start(settings, account_->CurrentLtoken());
                FetchStartupAnnouncements();
            }
            else if (signaling_->IsConnected())
            {
                const auto power = ::Osmium::Core::CollectLocalPowerProfile(profile.hostAllowRemotePower);
                signaling_->UpdateStatus(profile.allowRemoteControl, power.allowRemotePower, profile.hostAllowQuickLaunch,
                                         profile.deviceName, power.macAddresses, power.broadcastAddresses, power.wolReady);
            }
            if (profile.theme == L"Dark") window_.ApplyTheme(winrt::Microsoft::UI::Xaml::ElementTheme::Dark);
            else if (profile.theme == L"Light") window_.ApplyTheme(winrt::Microsoft::UI::Xaml::ElementTheme::Light);
            else window_.ApplyTheme(winrt::Microsoft::UI::Xaml::ElementTheme::Default);
            settingsViewModel_.LanguageIndex(profile.language == L"zh-CN" ? 1 : 0);
            settingsViewModel_.ThemeIndex(profile.theme == L"Dark" ? 1 : profile.theme == L"System" ? 2 : 0);
            settingsModel_ = settings.ReadSettings();
            if (remotePower_) remotePower_->UpdateSettings(settingsModel_);
            if (remoteSessions_) remoteSessions_->UpdateSettings(settingsModel_);
            settingsViewModel_.AutoStart(::Osmium::Core::IsAutoStartEnabled());
            settingsViewModel_.ServiceAutoStart(::Osmium::Core::IsServiceAutoStartEnabled());
            settingsViewModel_.CloseToTray(settingsModel_.CloseToTray);
            settingsViewModel_.HideToTrayOnMinimize(settingsModel_.HideToTrayOnMinimize);
            settingsViewModel_.ShowSameAccountDevicesInSidebar(settingsModel_.ShowSameAccountDevicesInSidebar);
            settingsViewModel_.ShowLocalDeviceInSidebar(settingsModel_.ShowLocalDeviceInSidebar);
            settingsViewModel_.ConnectionModeIndex(static_cast<int>(settingsModel_.ConnectionMode));
            settingsViewModel_.AllowRemoteControl(settingsModel_.AllowRemoteControl);
            settingsViewModel_.RequireApproval(settingsModel_.RequireApprovalDialog);
            settingsViewModel_.EnableEncryption(settingsModel_.EnableEncryption);
            settingsViewModel_.HostAllowRemotePower(settingsModel_.HostAllowRemotePower);
            settingsViewModel_.HostAllowQuickLaunch(settingsModel_.HostAllowQuickLaunch);
            settingsViewModel_.HostAllowFileTransfer(settingsModel_.HostAllowFileTransfer);
            settingsViewModel_.HostAllowVirtualKeyboard(settingsModel_.HostAllowVirtualKeyboard);
            settingsViewModel_.HostUsePrivacyWallpaper(settingsModel_.HostUsePrivacyWallpaper);
            settingsViewModel_.EnableSharedClipboard(settingsModel_.EnableSharedClipboard);
            settingsViewModel_.SharedClipboardImages(settingsModel_.SharedClipboardSyncImages);
            settingsViewModel_.HostAllowPrivacyScreen(settingsModel_.HostAllowPrivacyScreen);
            settingsViewModel_.HostMaxWidth(std::to_wstring(settingsModel_.HostMaxWidth));
            settingsViewModel_.HostMaxHeight(std::to_wstring(settingsModel_.HostMaxHeight));
            settingsViewModel_.HostMaxFps(std::to_wstring(settingsModel_.HostMaxFps));
            settingsViewModel_.HostMaxBitrate(std::to_wstring(settingsModel_.HostMaxBitrateKbps));
            settingsViewModel_.FixedAccessCode(profile.fixedAccessCode);
            settingsViewModel_.UseFixedAccessCode(profile.useFixedAccessCode);
            settingsViewModel_.RefreshPolicyIndex(profile.refreshPolicy == L"ManualOnly" ? 0 :
                                                  profile.refreshPolicy == L"OnAppStartup" ? 2 : 1);
            std::wstring info(profile.deviceName);
            info += L"\nVersion " + ::Osmium::Core::AppVersionInfo::Current();
            info += L" · " + ::Osmium::Core::AppVersionInfo::BuildIdentifier();
            m_overviewViewModel.DeviceName(profile.deviceName);
            if (!profile.deviceId.empty())
            {
                deviceId_ = profile.deviceId;
                info += profile.language == L"zh-CN" ? L"\n设备 ID  " : L"\nDevice ID  ";
                info += profile.deviceId.c_str();
                m_overviewViewModel.HasDeviceId(true);
            }
            RefreshSidebarNavigation();
            m_overviewViewModel.AccessCode(profile.temporaryAccessCode);
            accountViewModel_.AccountEmail(account_->Email());
            accountViewModel_.AccountUsername(account_->Username());
            accountViewModel_.AccountStatus(account_->IsLoggedIn()
                                            ? L"Signed in as " + (account_->Username().empty() ? account_->Email() : account_->Username())
                                            : L"Not signed in");
            m_overviewViewModel.ProfileText(winrt::hstring(info));
        }
        catch (winrt::hresult_error const& error)
        {
            m_overviewViewModel.ProfileText(L"Could not read the local profile. " + error.message());
        }
        catch (std::filesystem::filesystem_error const&)
        {
            m_overviewViewModel.ProfileText(L"Could not read the local profile.");
        }

        try
        {
            if (!engine_) engine_ = std::make_unique<::Osmium::Core::Engine>(&LogNative);
            m_overviewViewModel.Status(engine_->DeviceSummary());
            settingsViewModel_.SystemServiceStatus(engine_->IsSystemServiceRunning()
                                                   ? L"Windows service is installed and running" : L"Windows service is not running");
        }
        catch (winrt::hresult_error const& error)
        {
            m_overviewViewModel.Status(L"Could not read local devices. " + error.message());
        }
    }

    void App::StartLtokenRefresh()
    {
        if (!account_->IsLoggedIn() || ltokenRefreshStarted_) return;
        ltokenRefreshStarted_ = true;
        const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        std::thread([weak = get_weak(), dispatcher]
                    {
                        bool refreshed = false;
                        if (auto self = weak.get())
                        {
                            try
                            {
                                refreshed = self->account_->RefreshLtoken().ok;
                            }
                            catch (...)
                            {
                            }
                        }
                        if (dispatcher) dispatcher.TryEnqueue([weak, refreshed]
                                                              {
                                                                  if (auto self = weak.get())
                                                                  {
                                                                      if (refreshed) self->OnAccountAuthenticated();
                                                                      self->accountViewModel_.AccountStatus(refreshed ? L"Account session restored" : L"Sign in again to restore the account session");
                                                                  }
                                                              });
                    }).detach();
    }
}
