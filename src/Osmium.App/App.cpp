module;
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#undef GetCurrentTime

module Osmium.App;

import std;
import winrt.base;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Controls.Primitives;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Windowing;
import winrt.Microsoft.UI;
import winrt.Microsoft.Windows.Storage.Pickers;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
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
import Osmium.Core.ImmersiveWindowService;
import Osmium.Core.LocalizationService;
import Osmium.Core.WindowManagerService;
import Osmium.Core.QrCodeBitmap;
import Osmium.Update.UpdateDownloadClient;
import Osmium.Update.ReleaseIndex;
import Osmium.Update.Models;
import Osmium.UI.Shell.TrayIconController;
import Osmium.UI.Shell.PopupCornerHelper;
import Osmium.UI.Shell.TrimmedToolTipController;
import winrt.Osmium.UI.Xaml.View.Windows;
import winrt.Osmium.ViewModels;
import winrt.Osmium.UI.Xaml.Control;
import Osmium.AppRuntime;

namespace
{

    template<typename T>
    T FindControl(winrt::Microsoft::UI::Xaml::FrameworkElement const& root, wchar_t const* name)
    {
        return root.FindName(name).as<T>();
    }

    struct WorkerApartment final
    {
        WorkerApartment() { winrt::init_apartment(winrt::apartment_type::multi_threaded); }
        ~WorkerApartment() { winrt::uninit_apartment(); }
        WorkerApartment(WorkerApartment const&) = delete;
        WorkerApartment& operator=(WorkerApartment const&) = delete;
    };

    struct App : winrt::Microsoft::UI::Xaml::ApplicationT<App>
    {
        static App* active_;

        ~App() { CloseRemoteSessionWindow(); }

        static void LogNative(char const* message)
        {
            if (active_ && active_->logging_) active_->logging_->RawNative(message ? message : "");
        }

        void BindControls()
        {
            auto root = window_.Content().as<winrt::Microsoft::UI::Xaml::FrameworkElement>();
            accountSecurityStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.AccountPageRoot(), L"accountSecurityStatus_");
            systemServiceStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.SettingsPageRoot(), L"systemServiceStatus_");
            newAccountEmail_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"newAccountEmail_");
            currentAccountPassword_ = FindControl<winrt::Osmium::UI::Xaml::Control::TogglePasswordBox>(window_.AccountPageRoot(), L"currentAccountPassword_");
            emailChangeCode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"emailChangeCode_");
            passwordConfirmEmail_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"passwordConfirmEmail_");
            passwordSetCode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"passwordSetCode_");
            newAccountPassword_ = FindControl<winrt::Osmium::UI::Xaml::Control::TogglePasswordBox>(window_.AccountPageRoot(), L"newAccountPassword_");
            recoveryEmail_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"recoveryEmail_");
            recoveryEmailCode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"recoveryEmailCode_");
            accountLockCode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"accountLockCode_");
            quickLaunchPath_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.QuickLaunchPageRoot(), L"quickLaunchPath_");
            quickLaunchItems_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ListView>(window_.QuickLaunchPageRoot(), L"quickLaunchItems_");
            quickLaunchStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.QuickLaunchPageRoot(), L"quickLaunchStatus_");

            workspaceRemotePath_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.FileTransferPageRoot(), L"workspaceRemotePath_");
            workspaceEntries_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ListView>(window_.FileTransferPageRoot(), L"workspaceEntries_");
            workspaceNewFolder_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.FileTransferPageRoot(), L"workspaceNewFolder_");
            workspaceUploadPath_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.FileTransferPageRoot(), L"workspaceUploadPath_");
            workspaceStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.FileTransferPageRoot(), L"workspaceStatus_");
            fileTransferQueue_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ListView>(window_.FileTransferPageRoot(), L"fileTransferQueue_");
            fileTransferQueueStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.FileTransferPageRoot(), L"fileTransferQueueStatus_");
            touchLayoutMode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ComboBox>(window_.TouchLayoutsPageRoot(), L"touchLayoutMode_");
            touchLayoutSearch_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.TouchLayoutsPageRoot(), L"touchLayoutSearch_");
            touchLayouts_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ListView>(window_.TouchLayoutsPageRoot(), L"touchLayouts_");
            touchLayoutStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.TouchLayoutsPageRoot(), L"touchLayoutStatus_");
            touchLayoutMode_.SelectionChanged([weak = get_weak()](auto&&, auto&&)
                                              {
                                                  if (auto self = weak.get()) self->LoadTouchLayouts(true);
                                              });

            panel_ = root;
            overviewViewModel_ = window_.OverviewViewModel();
            portMappingViewModel_ = window_.PortMappingViewModel();
            remoteConnectViewModel_ = window_.RemoteConnectViewModel();

            accountEmail_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"accountEmail_");
            recoveryChannel_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ComboBox>(window_.AccountPageRoot(), L"recoveryChannel_");
            confirmEmail_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"confirmEmail_");
            recoveryCode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"recoveryCode_");
            newPassword_ = FindControl<winrt::Osmium::UI::Xaml::Control::TogglePasswordBox>(window_.AccountPageRoot(), L"newPassword_");
            recoveryTokenStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.AccountPageRoot(), L"recoveryTokenStatus_");
            accountPassword_ = FindControl<winrt::Osmium::UI::Xaml::Control::TogglePasswordBox>(window_.AccountPageRoot(), L"accountPassword_");
            registrationUsername_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"registrationUsername_");
            registrationCode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"registrationCode_");
            loginKey_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"loginKey_");
            twoFaCode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"twoFaCode_");
            twoFaPassword_ = FindControl<winrt::Osmium::UI::Xaml::Control::TogglePasswordBox>(window_.AccountPageRoot(), L"twoFaPassword_");
            twoFaSetupCode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"twoFaSetupCode_");
            twoFaSetupInfo_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.AccountPageRoot(), L"twoFaSetupInfo_");
            loginKeyConfirmEmail_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"loginKeyConfirmEmail_");
            loginKeyCreateCode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"loginKeyCreateCode_");
            loginKeyCreateName_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"loginKeyCreateName_");
            newLoginKeyValue_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.AccountPageRoot(), L"newLoginKeyValue_");
            loginKeys_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ListView>(window_.AccountPageRoot(), L"loginKeys_");
            accountStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.AccountPageRoot(), L"accountStatus_");
            qrStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.AccountPageRoot(), L"qrStatus_");
            qrImage_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::Image>(window_.AccountPageRoot(), L"qrImage_");
            accountUsername_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.AccountPageRoot(), L"accountUsername_");
            quickLaunchAppDeviceId_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.QuickLaunchPageRoot(), L"quickLaunchAppDeviceId_");
            quickLaunchAppName_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.QuickLaunchPageRoot(), L"quickLaunchAppName_");
            quickLaunchAppPath_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.QuickLaunchPageRoot(), L"quickLaunchAppPath_");
            accountQuickLaunchApps_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ListView>(window_.QuickLaunchPageRoot(), L"accountQuickLaunchApps_");
            accountQuickLaunchStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.QuickLaunchPageRoot(), L"accountQuickLaunchStatus_");
            blacklist_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ListView>(window_.AccountPageRoot(), L"blacklist_");
            blacklistStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.AccountPageRoot(), L"blacklistStatus_");
            loginHistory_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ListView>(window_.AccountPageRoot(), L"loginHistory_");
            remoteHistory_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ListView>(window_.AccountPageRoot(), L"remoteHistory_");
            accountHistoryStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.AccountPageRoot(), L"accountHistoryStatus_");

            language_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ComboBox>(window_.SettingsPageRoot(), L"language_");
            theme_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ComboBox>(window_.SettingsPageRoot(), L"theme_");
            connectionMode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ComboBox>(window_.SettingsPageRoot(), L"connectionMode_");
            allowRemoteControl_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"allowRemoteControl_");
            closeToTray_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"closeToTray_");
            hideToTrayOnMinimize_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"hideToTrayOnMinimize_");
            autoStart_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"autoStart_");
            serviceAutoStart_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"serviceAutoStart_");
            requireApproval_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"requireApproval_");
            enableEncryption_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"enableEncryption_");
            hostAllowRemotePower_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"hostAllowRemotePower_");
            hostAllowQuickLaunch_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"hostAllowQuickLaunch_");
            hostAllowFileTransfer_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"hostAllowFileTransfer_");
            hostAllowVirtualKeyboard_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"hostAllowVirtualKeyboard_");
            hostUsePrivacyWallpaper_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"hostUsePrivacyWallpaper_");
            enableSharedClipboard_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"enableSharedClipboard_");
            sharedClipboardImages_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"sharedClipboardImages_");
            hostAllowPrivacyScreen_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"hostAllowPrivacyScreen_");
            hostMaxWidth_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.SettingsPageRoot(), L"hostMaxWidth_");
            hostMaxHeight_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.SettingsPageRoot(), L"hostMaxHeight_");
            hostMaxFps_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.SettingsPageRoot(), L"hostMaxFps_");
            hostMaxBitrate_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.SettingsPageRoot(), L"hostMaxBitrate_");
            oauthProvider_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ComboBox>(window_.AccountPageRoot(), L"oauthProvider_");
            fixedAccessCode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.SettingsPageRoot(), L"fixedAccessCode_");
            useFixedAccessCode_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::CheckBox>(window_.SettingsPageRoot(), L"useFixedAccessCode_");
            refreshPolicy_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::ComboBox>(window_.SettingsPageRoot(), L"refreshPolicy_");
            credentialDeviceId_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.SettingsPageRoot(), L"credentialDeviceId_");
            passphrase_ = FindControl<winrt::Osmium::UI::Xaml::Control::TogglePasswordBox>(window_.SettingsPageRoot(), L"passphrase_");
            credentialUsername_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.SettingsPageRoot(), L"credentialUsername_");
            credentialSecret_ = FindControl<winrt::Osmium::UI::Xaml::Control::TogglePasswordBox>(window_.SettingsPageRoot(), L"credentialSecret_");
            credentialPrivateKey_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.SettingsPageRoot(), L"credentialPrivateKey_");
            credentialHostKey_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.SettingsPageRoot(), L"credentialHostKey_");
            storedCredentials_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.SettingsPageRoot(), L"storedCredentials_");
            wallpaperDeviceId_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.SettingsPageRoot(), L"wallpaperDeviceId_");
            wallpaperPath_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.SettingsPageRoot(), L"wallpaperPath_");
            logStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.SettingsPageRoot(), L"logStatus_");
            wakeMac_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.SettingsPageRoot(), L"wakeMac_");
            wakeBroadcast_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBox>(window_.SettingsPageRoot(), L"wakeBroadcast_");
            wakeResult_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.SettingsPageRoot(), L"wakeResult_");
            profile_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.OverviewPageRoot(), L"profile_");
            status_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.OverviewPageRoot(), L"status_");
            updateStatus_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::TextBlock>(window_.SettingsPageRoot(), L"updateStatus_");
            updateInstallerLink_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton>(window_.SettingsPageRoot(), L"updateInstallerLink_");
            updatePortableLink_ = FindControl<winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton>(window_.SettingsPageRoot(), L"updatePortableLink_");
            announcementDialog_ = root.Resources().Lookup(winrt::box_value(L"announcementDialog")).as<winrt::Microsoft::UI::Xaml::Controls::ContentDialog>();
            announcementText_ = announcementDialog_.Content().as<winrt::Microsoft::UI::Xaml::Controls::TextBlock>();
            approvalDialog_ = root.Resources().Lookup(winrt::box_value(L"approvalDialog")).as<winrt::Microsoft::UI::Xaml::Controls::ContentDialog>();
            approvalText_ = approvalDialog_.Content().as<winrt::Microsoft::UI::Xaml::Controls::TextBlock>();
            portMappingApprovalDialog_ = root.Resources().Lookup(winrt::box_value(L"portMappingApprovalDialog")).as<winrt::Microsoft::UI::Xaml::Controls::ContentDialog>();
            portMappingApprovalText_ = portMappingApprovalDialog_.Content().as<winrt::Microsoft::UI::Xaml::Controls::TextBlock>();
            errorDialog_ = root.Resources().Lookup(winrt::box_value(L"errorDialog")).as<winrt::Microsoft::UI::Xaml::Controls::ContentDialog>();
            errorText_ = errorDialog_.Content().as<winrt::Microsoft::UI::Xaml::Controls::TextBlock>();
        }

        void OnLaunched(winrt::Microsoft::UI::Xaml::LaunchActivatedEventArgs const&)
        {
            Osmium::Core::StartupService::SyncExecutablePathIfEnabled();
            active_ = this;
            winrt::Microsoft::UI::Xaml::ResourceDictionary resources;
            resources.Source(winrt::Windows::Foundation::Uri(L"ms-appx:///Styles/AppResources.xaml"));
            Resources().MergedDictionaries().Append(resources);
            window_ = winrt::Osmium::UI::Xaml::View::Windows::MainWindow{};
            window_.Title(std::wstring(Osmium::AppRuntime::ProductName) + L" · v" + Osmium::Core::AppVersionInfo::Current());
            BindControls();
            window_.SettingsOpened([weak = get_weak()](auto const&, auto const&)
            {
                if (auto self = weak.get()) self->OnSettingsOpened();
            });
            window_.GamepadSettingsChanged([weak = get_weak()](auto const&, auto const&)
            {
                if (auto self = weak.get())
                {
                    const auto settings = Osmium::Core::SettingsService(Osmium::Core::ExecutableDirectory()).ReadSettings();
                    self->settingsModel_.MultiController = settings.MultiController;
                    self->settingsModel_.SwapFaceButtons = settings.SwapFaceButtons;
                    self->settingsModel_.GamepadMouse = settings.GamepadMouse;
                    self->settingsModel_.BackgroundGamepad = settings.BackgroundGamepad;
                    if (self->remoteSessions_) self->remoteSessions_->UpdateSettings(self->settingsModel_);
                }
            });
            captchaPresenter_ = std::make_unique<Osmium::UI::Xaml::View::Windows::AccountChallengePresenter>(
                winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread(), panel_);
            lastClipboardSequence_ = Osmium::Core::ClipboardService::SequenceNumber();
            clipboardSyncTimer_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
            clipboardSyncTimer_.Interval(std::chrono::milliseconds(500));
            clipboardSyncTimer_.IsRepeating(true);
            clipboardSyncTimer_.Tick([weak = get_weak()](auto&&, auto&&)
                                     {
                                         if (auto self = weak.get()) self->SynchronizeClipboard();
                                     });
            clipboardSyncTimer_.Start();
            auto root = window_.Content().as<winrt::Microsoft::UI::Xaml::FrameworkElement>();
            Osmium::Core::SetCustomTitleBar(window_, FindControl<winrt::Microsoft::UI::Xaml::UIElement>(root, L"AppTitleBar"));
            Osmium::UI::Shell::AttachPopupCornerBehavior(window_);
            for (auto const& textBlock : std::array{ profile_, accountStatus_, status_, updateStatus_, logStatus_, wakeResult_ })
            {
                auto tooltip = std::make_unique<Osmium::UI::Shell::TrimmedToolTipController>();
                tooltip->Enable(textBlock);
                trimmedToolTips_.push_back(std::move(tooltip));
            }
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.QuickLaunchPageRoot(), L"browseQuickLaunchButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                              {
                                                                                                                  if (auto self = weak.get()) self->BrowseQuickLaunchDirectory();
                                                                                                              });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.QuickLaunchPageRoot(), L"browseRemoteQuickLaunchButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                    {
                                                                                                                        if (auto self = weak.get()) self->BrowseRemoteQuickLaunchDirectory();
                                                                                                                    });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.QuickLaunchPageRoot(), L"validateRemoteQuickLaunchButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                      {
                                                                                                                          if (auto self = weak.get()) self->ValidateRemoteQuickLaunchPath();
                                                                                                                      });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.QuickLaunchPageRoot(), L"openQuickLaunchButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                            {
                                                                                                                if (auto self = weak.get()) self->OpenQuickLaunchSelection();
                                                                                                            });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.QuickLaunchPageRoot(), L"sendQuickLaunchButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                            {
                                                                                                                if (auto self = weak.get()) self->SendQuickLaunchSelection();
                                                                                                            });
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
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.FileTransferPageRoot(), L"listWorkspaceButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                          {
                                                                                                              if (auto self = weak.get()) self->RefreshWorkspace();
                                                                                                          });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.FileTransferPageRoot(), L"openWorkspaceSelectionButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                   {
                                                                                                                       if (auto self = weak.get()) self->OpenWorkspaceSelection();
                                                                                                                   });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.FileTransferPageRoot(), L"createWorkspaceFolderButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                  {
                                                                                                                      if (auto self = weak.get()) self->CreateWorkspaceFolder();
                                                                                                                  });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.FileTransferPageRoot(), L"uploadWorkspaceFileButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                {
                                                                                                                    if (auto self = weak.get()) self->UploadWorkspaceFile();
                                                                                                                });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.FileTransferPageRoot(), L"cancelFileTransfersButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                {
                                                                                                                    if (auto self = weak.get(); self && self->fileWorkspaceQueue_)
                                                                                                                    {
                                                                                                                        self->fileWorkspaceQueue_->Cancel(); self->RefreshFileWorkspaceQueue();
                                                                                                                    }
                                                                                                                });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.FileTransferPageRoot(), L"clearFileTransfersButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                               {
                                                                                                                   if (auto self = weak.get(); self && self->fileWorkspaceQueue_)
                                                                                                                   {
                                                                                                                       self->fileWorkspaceQueue_->ClearFinished(); self->RefreshFileWorkspaceQueue();
                                                                                                                   }
                                                                                                               });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"checkUpdateButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                        {
                                                                                                            if (auto self = weak.get()) self->CheckForUpdates();
                                                                                                        });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.OverviewPageRoot(), L"saveNameButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                     {
                                                                                                         if (auto self = weak.get()) self->SaveDeviceName();
                                                                                                     });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.OverviewPageRoot(), L"copyId_").Click([weak = get_weak()](auto&&, auto&&)
                                                                                              {
                                                                                                  if (auto self = weak.get()) self->CopyDeviceId();
                                                                                              });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"loginButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                  {
                                                                                                      if (auto self = weak.get()) self->SignIn();
                                                                                                  });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"sendRegistrationCodeButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                 {
                                                                                                                     if (auto self = weak.get()) self->SendRegistrationCode();
                                                                                                                 });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"completeRegistrationButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                 {
                                                                                                                     if (auto self = weak.get()) self->CompleteRegistration();
                                                                                                                 });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"loginWithKeyButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                         {
                                                                                                             if (auto self = weak.get()) self->SignInWithKey();
                                                                                                         });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"verifyTwoFaButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                        {
                                                                                                            if (auto self = weak.get()) self->VerifyTwoFa();
                                                                                                        });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"startTwoFaSetupButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                            {
                                                                                                                if (auto self = weak.get()) self->StartTwoFaSetup();
                                                                                                            });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"confirmTwoFaSetupButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                              {
                                                                                                                  if (auto self = weak.get()) self->ConfirmTwoFaSetup();
                                                                                                              });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"removeTwoFaButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                        {
                                                                                                            if (auto self = weak.get()) self->RemoveTwoFa();
                                                                                                        });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"sendLoginKeyCodeButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                             {
                                                                                                                 if (auto self = weak.get()) self->SendLoginKeyCreationCode();
                                                                                                             });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"createLoginKeyButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                           {
                                                                                                               if (auto self = weak.get()) self->CreateLoginKey();
                                                                                                           });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"deleteLoginKeyButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                           {
                                                                                                               if (auto self = weak.get()) self->DeleteLoginKey();
                                                                                                           });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"startQrLoginButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                         {
                                                                                                             if (auto self = weak.get()) self->StartQrLogin();
                                                                                                         });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"cancelQrLoginButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                          {
                                                                                                              if (auto self = weak.get()) self->CancelQrLogin();
                                                                                                          });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"lookupRecoveryButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                           {
                                                                                                               if (auto self = weak.get()) self->LookupRecovery();
                                                                                                           });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"sendResetCodeButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                          {
                                                                                                              if (auto self = weak.get()) self->SendPasswordResetCode();
                                                                                                          });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"sendRecoveryLoginCodeButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                  {
                                                                                                                      if (auto self = weak.get()) self->SendRecoveryLoginCode();
                                                                                                                  });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"confirmPasswordResetButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                 {
                                                                                                                     if (auto self = weak.get()) self->ConfirmPasswordReset();
                                                                                                                 });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"confirmRecoveryLoginButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                 {
                                                                                                                     if (auto self = weak.get()) self->ConfirmRecoveryLogin();
                                                                                                                 });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"logoutButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                   {
                                                                                                       if (auto self = weak.get()) self->SignOut();
                                                                                                   });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"saveAccountProfileButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                               {
                                                                                                                   if (auto app = weak.get()) app->UpdateAccountProfile();
                                                                                                               });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.QuickLaunchPageRoot(), L"refreshQuickLaunchAppsButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                   {
                                                                                                                       if (auto self = weak.get()) self->RefreshQuickLaunchApps();
                                                                                                                   });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.QuickLaunchPageRoot(), L"addQuickLaunchAppButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                              {
                                                                                                                  if (auto self = weak.get()) self->AddQuickLaunchApp();
                                                                                                              });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.QuickLaunchPageRoot(), L"deleteQuickLaunchAppButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                 {
                                                                                                                     if (auto self = weak.get()) self->DeleteQuickLaunchApp();
                                                                                                                 });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"refreshBlacklistButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                             {
                                                                                                                 if (auto self = weak.get()) self->RefreshBlacklist();
                                                                                                             });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"removeBlacklistButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                            {
                                                                                                                if (auto self = weak.get()) self->RemoveBlacklistUser();
                                                                                                            });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"refreshAccountHistoryButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                  {
                                                                                                                      if (auto self = weak.get()) self->RefreshAccountHistory();
                                                                                                                  });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.TouchLayoutsPageRoot(), L"refreshTouchLayoutsButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                {
                                                                                                                    if (auto self = weak.get()) self->LoadTouchLayouts(true);
                                                                                                                });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.TouchLayoutsPageRoot(), L"previousTouchLayoutsButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                 {
                                                                                                                     if (auto self = weak.get()) self->LoadTouchLayouts(false, false);
                                                                                                                 });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.TouchLayoutsPageRoot(), L"nextTouchLayoutsButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                             {
                                                                                                                 if (auto self = weak.get()) self->LoadTouchLayouts(false, true);
                                                                                                             });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.TouchLayoutsPageRoot(), L"importTouchLayoutButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                              {
                                                                                                                  if (auto self = weak.get()) self->ImportSelectedTouchLayout();
                                                                                                              });

            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"regenerateAccessCodeButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                 {
                                                                                                                     if (auto self = weak.get()) self->RegenerateAccessCode();
                                                                                                                 });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"installServiceButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                           {
                                                                                                               if (auto app = weak.get()) app->RunServiceInstaller(true);
                                                                                                           });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"uninstallServiceButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                             {
                                                                                                                 if (auto app = weak.get()) app->RunServiceInstaller(false);
                                                                                                             });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"choosePrivacyWallpaperButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                   {
                                                                                                                       if (auto app = weak.get()) app->ChoosePrivacyWallpaper();
                                                                                                                   });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"resetPrivacyWallpaperButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                  {
                                                                                                                      if (auto app = weak.get()) app->ResetPrivacyWallpaper();
                                                                                                                  });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"savePreferencesButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                            {
                                                                                                                if (auto self = weak.get()) self->SavePreferences();
                                                                                                            });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"refreshAccountStatusButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                 {
                                                                                                                     if (auto app = weak.get()) app->RefreshNativeAccountStatus();
                                                                                                                 });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"sendEmailCodeButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                          {
                                                                                                              if (auto app = weak.get()) app->SendEmailChangeCode();
                                                                                                          });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"confirmEmailChangeButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                               {
                                                                                                                   if (auto app = weak.get()) app->ConfirmEmailChange();
                                                                                                               });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"sendPasswordCodeButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                             {
                                                                                                                 if (auto app = weak.get()) app->SendPasswordSetupCode();
                                                                                                             });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"confirmPasswordButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                            {
                                                                                                                if (auto app = weak.get()) app->ConfirmPasswordSetup();
                                                                                                            });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"sendRecoveryEmailCodeButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                  {
                                                                                                                      if (auto app = weak.get()) app->SendRecoveryEmailCode();
                                                                                                                  });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"confirmRecoveryEmailButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                 {
                                                                                                                     if (auto app = weak.get()) app->ConfirmRecoveryEmail();
                                                                                                                 });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"removeRecoveryEmailButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                                {
                                                                                                                    if (auto app = weak.get()) app->RemoveRecoveryEmail();
                                                                                                                });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"sendLockCodeButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                         {
                                                                                                             if (auto app = weak.get()) app->SendAccountLockCode();
                                                                                                         });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"lockAccountButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                        {
                                                                                                            if (auto app = weak.get()) app->LockAccount();
                                                                                                        });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"unlockAccountButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                          {
                                                                                                              if (auto app = weak.get()) app->UnlockAccount();
                                                                                                          });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"bindOAuthButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                      {
                                                                                                          if (auto app = weak.get()) app->BindOAuthProvider();
                                                                                                      });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"unbindOAuthButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                        {
                                                                                                            if (auto app = weak.get()) app->UnbindOAuthProvider();
                                                                                                        });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"showWallpaperButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                          {
                                                                                                              if (auto self = weak.get()) self->ShowCachedWallpaper();
                                                                                                          });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"deleteWallpaperButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                            {
                                                                                                                if (auto self = weak.get()) self->DeleteCachedWallpaper();
                                                                                                            });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"saveCredentialButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                           {
                                                                                                               if (auto self = weak.get()) self->SaveShellCredential();
                                                                                                           });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"loadCredentialButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                           {
                                                                                                               if (auto self = weak.get()) self->LoadShellCredential();
                                                                                                           });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"clearLogsButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                      {
                                                                                                          if (auto self = weak.get()) self->ClearLogs();
                                                                                                      });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.SettingsPageRoot(), L"wakeButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                 {
                                                                                                     if (auto self = weak.get()) self->WakeDevice();
                                                                                                 });
            FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.OverviewPageRoot(), L"refreshButton").Click([weak = get_weak()](auto&&, auto&&)
                                                                                                    {
                                                                                                        if (auto self = weak.get()) self->Refresh();
                                                                                                    });
            const std::array<std::wstring, 3> providers{ L"google", L"qq", L"wechat" };
            oauthButtons_ = { FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"oauthGoogleButton"), FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"oauthQqButton"), FindControl<winrt::Microsoft::UI::Xaml::Controls::Button>(window_.AccountPageRoot(), L"oauthWechatButton") };
            for (std::size_t i = 0; i < oauthButtons_.size(); ++i)
                oauthButtons_[i].Click([weak = get_weak(), provider = providers[i]](auto&&, auto&&)
                                       {
                                           if (auto self = weak.get()) self->SignInWithOAuth(provider);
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
                                                    if (auto presenter = sender.Presenter().try_as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>();
                                                        presenter && presenter.State() == winrt::Microsoft::UI::Windowing::OverlappedPresenterState::Minimized)
                                                        sender.Hide();
                                                }
                                            }
                                        });
            Osmium::UI::Shell::TrayActions trayActions;
            trayActions.OpenWindow = [weak = get_weak()]
                {
                    if (auto app = weak.get())
                    {
                        app->window_.AppWindow().Show();
                        app->window_.Activate();
                    }
                };
            trayActions.SetAutoStart = [weak = get_weak()](bool enabled)
                {
                    if (auto app = weak.get())
                    {
                        if (Osmium::Core::StartupService::SetAutoStartEnabled(enabled))
                            app->autoStart_.IsChecked(enabled);
                    }
                };
            trayActions.GetAutoStart = []
                {
                    return Osmium::Core::StartupService::IsAutoStartEnabled();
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
            trayIcon_ = std::make_unique<Osmium::UI::Shell::TrayIconController>(
                Osmium::Core::ExecutableDirectory() / L"osmium.ico", std::move(trayActions));
            trayIcon_->Show();
            Refresh();
            window_.Activate();
            Osmium::Core::ResizeWindowWithDpi(window_.AppWindow(), window_, 1360, 900);
            Osmium::Core::CenterWindowOnScreen(window_.AppWindow(), 1360, 900);
            const auto windowHandle = winrt::Microsoft::UI::GetWindowFromWindowId(window_.AppWindow().Id());
            const bool darkTheme = settingsModel_.UiTheme == Osmium::Core::AppThemePreference::Dark ||
                (settingsModel_.UiTheme == Osmium::Core::AppThemePreference::System &&
                 winrt::Microsoft::UI::Xaml::Application::Current().RequestedTheme() == winrt::Microsoft::UI::Xaml::ApplicationTheme::Dark);
            Osmium::Core::ApplyImmersiveWindowFrame(reinterpret_cast<void*>(windowHandle), darkTheme);
            Osmium::Core::InstallImmersiveWindowMessageBridge(reinterpret_cast<void*>(windowHandle), darkTheme);
            Osmium::Core::SyncContentBridges(reinterpret_cast<void*>(windowHandle));
            taskbarFlash_ = std::make_unique<Osmium::Core::TaskbarFlashController>(reinterpret_cast<std::uintptr_t>(windowHandle));
            window_.Activated([weak = get_weak(), windowHandle](auto const&, winrt::Microsoft::UI::Xaml::WindowActivatedEventArgs const& args)
                              {
                                  if (auto app = weak.get(); app && app->taskbarFlash_)
                                      app->taskbarFlash_->NotifyWindowActivated(reinterpret_cast<std::uintptr_t>(windowHandle),
                                                                                args.WindowActivationState() == winrt::Microsoft::UI::Xaml::WindowActivationState::PointerActivated);
                              });
            panel_.PointerPressed([weak = get_weak(), windowHandle](auto&&, auto&&)
                                  {
                                      if (auto app = weak.get(); app && app->taskbarFlash_)
                                          app->taskbarFlash_->Clear(reinterpret_cast<std::uintptr_t>(windowHandle));
                                  });
        }

    private:
        Osmium::Core::AccountApiResult ResolveCaptcha(Osmium::Core::AccountApiResult result, bool applyLoginSession = false)
        {
            if (!result.RequiresCaptcha()) return result;
            if (captchaPresenter_ && account_) return captchaPresenter_->Resolve(*account_, std::move(result), applyLoginSession);
            result.ok = false;
            result.code = Osmium::Core::OsmiumErrorCode::ClientCancelled;
            return result;
        }

        static std::wstring AccountError(int code, std::wstring_view prefix)
        {
            if (code == Osmium::Core::OsmiumErrorCode::ClientCancelled)
                return Osmium::Core::LocalizationService::GetString(L"Conn_CaptchaCancelled");
            return std::wstring(prefix) + std::to_wstring(code);
        }

        void InitializeAccount()
        {
            if (account_) return;
            const Osmium::Core::SettingsService settings(Osmium::Core::ExecutableDirectory());
            account_ = std::make_unique<Osmium::Core::AccountService>(settings);
        }

        void BrowseQuickLaunchDirectory()
        {
            const std::wstring requested(quickLaunchPath_.Text());
            const auto result = Osmium::Core::BrowseLocalDirectory(requested.empty() ? std::nullopt :
                                                                   std::optional<std::wstring_view>(requested));
            quickLaunchItems_.Items().Clear();
            if (!result.Ok)
            {
                quickLaunchStatus_.Text(result.Reason);
                return;
            }
            quickLaunchPath_.Text(result.CurrentPath);
            for (auto const& entry : result.Directories)
            {
                winrt::Microsoft::UI::Xaml::Controls::ListViewItem item;
                item.Content(winrt::box_value(L"📁 " + entry.Name));
                item.Tag(winrt::box_value(entry.Path));
                quickLaunchItems_.Items().Append(item);
            }
            for (auto const& entry : result.Executables)
            {
                winrt::Microsoft::UI::Xaml::Controls::ListViewItem item;
                item.Content(winrt::box_value(L"▶ " + entry.Name));
                item.Tag(winrt::box_value(entry.Path));
                quickLaunchItems_.Items().Append(item);
            }
            quickLaunchStatus_.Text(L"Found " + std::to_wstring(result.Directories.size()) + L" folders and " +
                                    std::to_wstring(result.Executables.size()) + L" applications.");
        }

        void SynchronizeClipboard()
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
            const auto sequence = Osmium::Core::ClipboardService::SequenceNumber();
            if (!sequence || sequence == lastClipboardSequence_ || sequence == remoteSessions_->LastRemoteClipboardSequence()) return;
            bool sent{};
            if (features->CanSendFiles() && Osmium::Core::ClipboardService::HasDropFiles())
            {
                if (auto files = Osmium::Core::ClipboardService::ReadDropFiles()) sent = remoteSessions_->SendFiles(*files);
            }
            else if (features->CanSendClipboard())
            {
                if (auto text = Osmium::Core::ClipboardService::ReadText())
                    sent = remoteSessions_->SendClipboardText(*text);
                else if (settingsModel_.SharedClipboardSyncImages && Osmium::Core::ClipboardService::HasDibImage())
                {
                    if (auto dib = Osmium::Core::ClipboardService::ReadDib(64 * 1024 * 1024))
                        sent = remoteSessions_->SendClipboardImage(*dib);
                }
            }
            if (sent) lastClipboardSequence_ = sequence;
        }

        void StartPortMapping(bool shell)
        {
            if (!remoteSessions_ || selectedAccountDevice_.empty())
            {
                portMappingViewModel_.Status(L"Sign in and select an online device first.");
                return;
            }
            Osmium::Core::PortMappingRule rule;
            if (FAILED(CoCreateGuid(&rule.Id)))
            {
                portMappingViewModel_.Status(L"Could not create a mapping identifier.");
                return;
            }
            rule.DeviceId = std::wstring(selectedAccountDevice_);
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
                    const Osmium::Core::SettingsService settings(Osmium::Core::ExecutableDirectory());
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
                                                                           if (error != Osmium::Core::PortMappingError::None)
                                                                           {
                                                                               self->portMappingViewModel_.Status(Osmium::Core::PortMappingErrorMessage(error));
                                                                               return;
                                                                           }
                                                                           self->portMappingViewModel_.AddMapping(rule.Id, winrt::hstring(rule.Name + L"  127.0.0.1:" + std::to_wstring(localPort) +
                                                                               L" → " + rule.TargetAddress + L":" + std::to_wstring(rule.TargetPort)));
                                                                           self->portMappingViewModel_.Status(L"Port mapping is active.");
                                                                       });
                                             });
        }

        void OpenShellAssistance()
        {
            if (!remoteSessions_ || selectedAccountDevice_.empty())
            {
                portMappingViewModel_.Status(L"Sign in and select an online device first.");
                return;
            }
            winrt::guid ruleId{};
            if (FAILED(CoCreateGuid(&ruleId))) { portMappingViewModel_.Status(L"Could not create an SSH tunnel identifier."); return; }
            Osmium::Core::PortMappingRule rule;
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
                    if (error != Osmium::Core::PortMappingError::None)
                    {
                        self->portMappingViewModel_.Status(Osmium::Core::PortMappingErrorMessage(error));
                        return;
                    }
                    winrt::Osmium::UI::Xaml::View::Windows::ShellAssistanceWindow window;
                    window.SetTunnel(localPort, winrt::hstring(deviceId));
                    window.Closed([weak, ruleId](auto&&, auto&&)
                    {
                        if (auto app = weak.get())
                        {
                            if (app->remoteSessions_) app->remoteSessions_->StopPortMapping(ruleId);
                            std::erase_if(app->shellWindows_, [ruleId](auto const& entry) { return entry.first == ruleId; });
                        }
                    });
                    self->shellWindows_.emplace_back(ruleId, window);
                    window.Activate();
                });
            });
        }

        void StopSelectedPortMapping()
        {
            auto selected = portMappingViewModel_.SelectedMapping();
            if (!selected) return;
            const auto id = selected.Id();
            if (remoteSessions_) remoteSessions_->StopPortMapping(id);
            portMappingViewModel_.RemoveMapping(id);
            portMappingViewModel_.Status(L"Port mapping stopped.");
        }

        static std::wstring WorkspaceChildPath(std::wstring_view parent, std::wstring_view child)
        {
            if (parent.empty()) return std::wstring(child);
            if (child.empty()) return std::wstring(parent);
            return std::wstring(parent) + L"/" + std::wstring(child);
        }

        void RefreshWorkspace()
        {
            if (!remoteSessions_)
            {
                workspaceStatus_.Text(L"Connect to a device first."); return;
            }
            const auto path = std::wstring(workspaceRemotePath_.Text());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            workspaceStatus_.Text(L"Loading remote folder…");
            std::thread([weak = get_weak(), dispatcher, path]
                        {
                            std::optional<Osmium::Core::WorkspaceFolderPage> page;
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
                                                                          app->workspaceEntries_.Items().Clear();
                                                                          app->workspaceEntryTypes_.clear();
                                                                          if (!page)
                                                                          {
                                                                              app->workspaceStatus_.Text(error.empty() ? L"Remote session ended." : error);
                                                                              return;
                                                                          }
                                                                          app->workspaceRemotePath_.Text(page->Path);
                                                                          for (auto const& entry : page->Entries)
                                                                          {
                                                                              app->workspaceEntryTypes_[entry.Name] = { entry.Directory, entry.Size };
                                                                              winrt::Microsoft::UI::Xaml::Controls::ListViewItem item;
                                                                              item.Content(winrt::box_value((entry.Directory ? L"📁 " : L"📄 ") + entry.Name));
                                                                              item.Tag(winrt::box_value(entry.Name));
                                                                              app->workspaceEntries_.Items().Append(item);
                                                                          }
                                                                          app->workspaceStatus_.Text(page->CanUpload || page->CanDownload
                                                                                                     ? L"Remote folder loaded." : L"File transfer is disabled for this session.");
                                                                      }
                                                                  });
                        }).detach();
        }

        void OpenWorkspaceSelection()
        {
            auto item = workspaceEntries_.SelectedItem().try_as<winrt::Microsoft::UI::Xaml::Controls::ListViewItem>();
            if (!item) return;
            const auto name = std::wstring(winrt::unbox_value<winrt::hstring>(item.Tag()));
            const auto found = workspaceEntryTypes_.find(name);
            if (found == workspaceEntryTypes_.end()) return;
            if (found->second.first)
            {
                workspaceRemotePath_.Text(WorkspaceChildPath(workspaceRemotePath_.Text(), name));
                RefreshWorkspace();
                return;
            }
            if (!remoteSessions_) return;
            const auto destination = Osmium::Core::DefaultReceivedFilesDirectory();
            std::filesystem::create_directories(destination);
            Osmium::Core::WorkspaceEntry entry{name, false, found->second.second, 0};
            const std::array entries{entry};
            try
            {
                auto jobs = Osmium::Core::BuildWorkspaceDownloadPlan(entries, workspaceRemotePath_.Text(), destination,
                    static_cast<std::int64_t>(settingsModel_.FileTransferMaxSizeMb) * 1024 * 1024);
                if (!fileWorkspaceQueue_) throw std::runtime_error("File transfer queue is unavailable");
                fileWorkspaceQueue_->Enqueue(jobs);
                workspaceStatus_.Text(L"Queued download: " + name);
                RefreshFileWorkspaceQueue();
            }
            catch (std::exception const& error) { workspaceStatus_.Text(winrt::to_hstring(error.what())); }
        }

        void CreateWorkspaceFolder()
        {
            if (!remoteSessions_)
            {
                workspaceStatus_.Text(L"Connect to a device first."); return;
            }
            const auto path = WorkspaceChildPath(workspaceRemotePath_.Text(), workspaceNewFolder_.Text());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            workspaceStatus_.Text(L"Creating remote folder…");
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
                                                                          if (!error.empty()) app->workspaceStatus_.Text(error);
                                                                          else
                                                                          {
                                                                              app->workspaceNewFolder_.Text(L""); app->RefreshWorkspace();
                                                                          }
                                                                      }
                                                                  });
                        }).detach();
        }

        void UploadWorkspaceFile()
        {
            if (!remoteSessions_)
            {
                workspaceStatus_.Text(L"Connect to a device first."); return;
            }
            const auto source = std::filesystem::path(workspaceUploadPath_.Text().c_str());
            try
            {
                const std::array sources{source};
                auto jobs = Osmium::Core::BuildWorkspaceUploadPlan(sources, workspaceRemotePath_.Text(),
                    static_cast<std::int64_t>(settingsModel_.FileTransferMaxSizeMb) * 1024 * 1024);
                if (!fileWorkspaceQueue_) throw std::runtime_error("File transfer queue is unavailable");
                fileWorkspaceQueue_->Enqueue(jobs);
                workspaceStatus_.Text(L"Queued upload: " + source.filename().native());
                RefreshFileWorkspaceQueue();
            }
            catch (std::exception const& error) { workspaceStatus_.Text(winrt::to_hstring(error.what())); }
        }

        void RefreshFileWorkspaceQueue()
        {
            if (!fileWorkspaceQueue_) return;
            const auto jobs = fileWorkspaceQueue_->Snapshot();
            fileTransferQueue_.Items().Clear();
            for (auto const& job : jobs)
            {
                std::wstring state;
                switch (job.State)
                {
                case Osmium::Core::FileJobState::Queued: state = L"queued"; break;
                case Osmium::Core::FileJobState::Transferring: state = L"transferring"; break;
                case Osmium::Core::FileJobState::Completed: state = L"completed"; break;
                case Osmium::Core::FileJobState::Failed: state = L"failed"; break;
                case Osmium::Core::FileJobState::Cancelled: state = L"cancelled"; break;
                }
                std::wstring line = std::wstring(job.Upload ? L"Upload · " : L"Download · ") + job.Name + L" · " + state +
                    L" · " + std::to_wstring(job.Bytes) + L" / " + std::to_wstring(job.Size) + L" bytes";
                if (job.Speed > 0) line += L" · " + std::to_wstring(static_cast<std::int64_t>(job.Speed / 1024.0)) + L" KiB/s";
                if (job.Error) line += L" · " + *job.Error;
                fileTransferQueue_.Items().Append(winrt::box_value(line));
            }
            fileTransferQueueStatus_.Text(jobs.empty() ? L"No file transfers" : std::to_wstring(jobs.size()) + L" file transfers");
        }

        void BrowseRemoteQuickLaunchDirectory()
        {
            if (!signaling_ || !signaling_->IsConnected() || selectedAccountDevice_.empty())
            {
                quickLaunchStatus_.Text(L"Sign in and select an online device first.");
                return;
            }
            GUID requestGuid{};
            if (FAILED(CoCreateGuid(&requestGuid)))
            {
                quickLaunchStatus_.Text(L"Could not create a browse request.");
                return;
            }
            wchar_t buffer[40]{};
            StringFromGUID2(requestGuid, buffer, static_cast<int>(std::size(buffer)));
            pendingQuickLaunchBrowseRequestId_ = std::wstring(buffer + 1, 36);
            signaling_->SendQuickLaunchBrowseRequest(pendingQuickLaunchBrowseRequestId_, selectedAccountDevice_, quickLaunchPath_.Text());
            quickLaunchStatus_.Text(L"Browsing the selected device…");
        }

        void ValidateRemoteQuickLaunchPath()
        {
            if (!signaling_ || !signaling_->IsConnected() || selectedAccountDevice_.empty())
            {
                quickLaunchStatus_.Text(L"Sign in and select an online device first.");
                return;
            }
            GUID requestGuid{};
            if (FAILED(CoCreateGuid(&requestGuid)))
            {
                quickLaunchStatus_.Text(L"Could not create an executable validation request.");
                return;
            }
            wchar_t buffer[40]{};
            StringFromGUID2(requestGuid, buffer, static_cast<int>(std::size(buffer)));
            pendingQuickLaunchValidateRequestId_ = std::wstring(buffer + 1, 36);
            signaling_->SendQuickLaunchValidateRequest(pendingQuickLaunchValidateRequestId_, selectedAccountDevice_, quickLaunchPath_.Text());
            quickLaunchStatus_.Text(L"Validating the selected device path…");
        }

        void HandleQuickLaunchBrowseResponse(winrt::Windows::Data::Json::JsonObject const& message)
        {
            if (message.GetNamedString(L"requestId", L"") != pendingQuickLaunchBrowseRequestId_) return;
            pendingQuickLaunchBrowseRequestId_.clear();
            quickLaunchItems_.Items().Clear();
            if (!message.GetNamedBoolean(L"ok", false))
            {
                quickLaunchStatus_.Text(message.GetNamedString(L"reason", L"Remote directory browsing failed."));
                return;
            }
            quickLaunchPath_.Text(message.GetNamedString(L"currentPath", L""));
            const auto appendEntries = [this, &message](std::wstring_view key, std::wstring_view marker)
                {
                    if (!message.HasKey(winrt::hstring(key))) return;
                    for (auto const& value : message.GetNamedArray(winrt::hstring(key)))
                    {
                        const auto entry = value.GetObject();
                        winrt::Microsoft::UI::Xaml::Controls::ListViewItem item;
                        item.Content(winrt::box_value(std::wstring(marker) + entry.GetNamedString(L"name", L"")));
                        item.Tag(winrt::box_value(entry.GetNamedString(L"path", L"")));
                        quickLaunchItems_.Items().Append(item);
                    }
                };
            appendEntries(L"directories", L"📁 ");
            appendEntries(L"executables", L"▶ ");
            quickLaunchStatus_.Text(L"Remote device directory loaded.");
        }

        void HandleQuickLaunchValidateResponse(winrt::Windows::Data::Json::JsonObject const& message)
        {
            if (message.GetNamedString(L"requestId", L"") != pendingQuickLaunchValidateRequestId_) return;
            pendingQuickLaunchValidateRequestId_.clear();
            if (!message.GetNamedBoolean(L"ok", false))
            {
                quickLaunchStatus_.Text(message.GetNamedString(L"reason", L"Remote path validation failed."));
                return;
            }
            if (message.GetNamedBoolean(L"needsExeSelection", false))
            {
                quickLaunchItems_.Items().Clear();
                if (message.HasKey(L"candidates"))
                    for (auto const& value : message.GetNamedArray(L"candidates"))
                    {
                        const auto entry = value.GetObject();
                        winrt::Microsoft::UI::Xaml::Controls::ListViewItem item;
                        item.Content(winrt::box_value(entry.GetNamedString(L"name", L"")));
                        item.Tag(winrt::box_value(entry.GetNamedString(L"path", L"")));
                        quickLaunchItems_.Items().Append(item);
                    }
                quickLaunchStatus_.Text(L"Choose an executable on the selected device.");
                return;
            }
            quickLaunchPath_.Text(message.GetNamedString(L"resolvedExePath", L""));
            quickLaunchStatus_.Text(L"Validated: " + message.GetNamedString(L"suggestedName", L"Application"));
        }

        void OpenQuickLaunchSelection()
        {
            const auto selected = quickLaunchItems_.SelectedItem();
            if (!selected)
            {
                quickLaunchStatus_.Text(L"Select a folder or application first.");
                return;
            }
            const auto path = std::filesystem::path(winrt::unbox_value<winrt::hstring>(
                selected.as<winrt::Microsoft::UI::Xaml::Controls::ListViewItem>().Tag()).c_str());
            std::error_code error;
            if (std::filesystem::is_directory(path, error))
            {
                quickLaunchPath_.Text(path.native());
                BrowseQuickLaunchDirectory();
                return;
            }
            std::wstring launchError;
            if (!Osmium::Core::LaunchLocalExecutable(path.native(), nullptr, nullptr, &launchError))
                quickLaunchStatus_.Text(launchError == L"INVALID_EXECUTABLE" ? L"Selected item is not a Windows executable." : L"Could not launch the selected application.");
            else quickLaunchStatus_.Text(L"Application launched.");
        }

        void SendQuickLaunchSelection()
        {
            if (!signaling_ || !signaling_->IsConnected() || selectedAccountDevice_.empty())
            {
                quickLaunchStatus_.Text(L"Sign in, select an online device, and connect to signaling first.");
                return;
            }
            const auto selected = quickLaunchItems_.SelectedItem();
            if (!selected)
            {
                quickLaunchStatus_.Text(L"Select an executable first.");
                return;
            }
            const std::filesystem::path path(winrt::unbox_value<winrt::hstring>(
                selected.as<winrt::Microsoft::UI::Xaml::Controls::ListViewItem>().Tag()).c_str());
            const auto validation = Osmium::Core::ValidateLocalExecutablePath(path.native());
            if (!validation.Ok || validation.NeedsExeSelection)
            {
                quickLaunchStatus_.Text(validation.Reason.empty() ? L"Select an executable file, not a folder." : validation.Reason);
                return;
            }
            GUID requestGuid{};
            if (FAILED(CoCreateGuid(&requestGuid)))
            {
                quickLaunchStatus_.Text(L"Could not create a launch request.");
                return;
            }
            wchar_t requestBuffer[40]{};
            StringFromGUID2(requestGuid, requestBuffer, static_cast<int>(std::size(requestBuffer)));
            std::wstring requestId(requestBuffer + 1, 36);
            const auto appName = validation.SuggestedName.empty() ? path.stem().native() : validation.SuggestedName;
            signaling_->SendQuickLaunchStartRequest(requestId, selectedAccountDevice_, L"", validation.ResolvedExePath, appName);
            quickLaunchStatus_.Text(L"Quick Launch request sent.");
        }

        void CheckForUpdates()
        {
            if (checkingForUpdates_) return;
            checkingForUpdates_ = true;
            updateStatus_.Text(L"Checking for updates…");
            updateInstallerLink_.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
            updatePortableLink_.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);

            auto endpoint = settingsModel_.SignalingServerUrl();
            if (endpoint.starts_with(L"wss://")) endpoint.replace(0, 6, L"https://");
            else if (endpoint.starts_with(L"ws://")) endpoint.replace(0, 5, L"http://");
            while (!endpoint.empty() && endpoint.back() == L'/') endpoint.pop_back();
#if defined(_M_ARM64)
            constexpr std::wstring_view architecture = L"arm64";
#else
            constexpr std::wstring_view architecture = L"x64";
#endif
            const auto version = Osmium::Core::AppVersionInfo::Current();
            const std::wstring architectureValue(architecture);
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            std::thread([weak = get_weak(), dispatcher, endpoint = std::move(endpoint), version, architectureValue]
                        {
                            std::optional<Osmium::Update::WindowsRelease> release;
                            std::wstring failure;
                            try
                            {
                                const auto envelope = Osmium::Update::CheckForWindowsUpdate(endpoint, architectureValue, version);
                                if (envelope)
                                {
                                    release = Osmium::Update::VerifyEnvelope(*envelope, architectureValue);
                                    const auto installedVersion = Osmium::Core::AppVersionInfo::ParseFourPart(version);
                                    const auto availableVersion = Osmium::Core::AppVersionInfo::ParseFourPart(release->Version);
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
                                                              self->updateStatus_.Text(failure);
                                                              return;
                                                          }
                                                          if (!release)
                                                          {
                                                              self->updateStatus_.Text(L"Osmium is up to date.");
                                                              return;
                                                          }

                                                          std::wstring status = L"Version " + release->Version + L" is available.";
                                                          if (!release->Build.empty()) status += L"\n" + release->Build;
                                                          self->updateStatus_.Text(status);
                                                          if (!release->Archive.Urls.empty())
                                                          {
                                                              self->updatePortableLink_.NavigateUri(winrt::Windows::Foundation::Uri(release->Archive.Urls.front()));
                                                              self->updatePortableLink_.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
                                                          }
                                                      }
                                                  });
                        }).detach();
        }

        void ConnectSelectedDevice()
        {
            if (remoteConnectViewModel_.IsConnecting()) return;
            if (!remoteSessions_)
            {
                remoteConnectViewModel_.Status(L"The signaling service is not ready.");
                return;
            }
            const auto target = Osmium::Core::DeviceIdentity::NormalizeDeviceId(remoteConnectViewModel_.TargetDeviceId());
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
                Osmium::Core::RemoteConnectResult result;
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
                catch (...) { result.message = L"Could not start the remote connection."; }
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

        void CancelClientConnect()
        {
            connectCancelRequested_ = true;
            remoteConnectViewModel_.Status(L"Cancelling connection...");
            if (remoteSessions_ && !activeConnectSessionId_.empty()) remoteSessions_->Cancel(activeConnectSessionId_);
            else connectWorker_.request_stop();
            CloseRemoteSessionWindow();
        }

        void RefreshRecentSessions()
        {
            auto entries = remoteConnectViewModel_.RecentSessions();
            entries.Clear();
            for (auto const& session : settingsModel_.RecentSessions)
                entries.Append(winrt::Osmium::ViewModels::RemoteDeviceEntry(session.DeviceId,
                    session.DisplayName() + L" · " + session.FormattedId(), session.Remark.value_or(L""), false));
        }

        void RememberRemoteSession(std::wstring const& id)
        {
            try
            {
                const Osmium::Core::SettingsService service(Osmium::Core::ExecutableDirectory());
                auto preferences = service.ReadSettings();
                auto& sessions = preferences.RecentSessions;
                auto it = std::ranges::find(sessions, id, &Osmium::Core::RecentSessionRecord::DeviceId);
                Osmium::Core::RecentSessionRecord entry;
                if (it != sessions.end()) { entry = std::move(*it); sessions.erase(it); }
                entry.DeviceId = id;
                entry.LastConnectedAt = winrt::clock::now();
                for (auto const& device : remoteConnectViewModel_.AccountDevices())
                    if (device.DeviceId() == id) { entry.Alias = device.Name(); break; }
                sessions.insert(sessions.begin(), std::move(entry));
                if (sessions.size() > 50) sessions.resize(50);
                service.SaveSettings(preferences);
                settingsModel_.RecentSessions = std::move(sessions);
                RefreshRecentSessions();
            }
            catch (...) {}
        }

        void ModifyRecentSessions(winrt::hstring const& action)
        {
            try
            {
                const Osmium::Core::SettingsService service(Osmium::Core::ExecutableDirectory());
                auto preferences = service.ReadSettings();
                auto& sessions = preferences.RecentSessions;
                if (action == L"ClearRecent") sessions.clear();
                else
                {
                    auto selected = remoteConnectViewModel_.SelectedRecentSession();
                    if (!selected) return;
                    const std::wstring id(selected.DeviceId());
                    auto it = std::ranges::find(sessions, id, &Osmium::Core::RecentSessionRecord::DeviceId);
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
            catch (...) { remoteConnectViewModel_.Status(L"Could not save recent sessions."); }
        }

        void OnAccountAuthenticated()
        {
            if (signaling_ && account_) signaling_->UpdateAuthToken(account_->CurrentLtoken());
            if (account_ && account_->IsLoggedIn())
            {
                RefreshLoginKeys();
                RefreshQuickLaunchApps();
                RefreshBlacklist();
                RefreshAccountHistory();
            }
        }

        void CloseRemoteSessionWindow() noexcept
        {
            if (remoteSessionWindow_)
            {
                try { remoteSessionWindow_.Close(); } catch (...) {}
                remoteSessionWindow_ = nullptr;
            }
        }

        void RequestExit()
        {
            if (exiting_) return;
            exiting_ = true;
            connectWorker_.request_stop();
            if (connectWorker_.joinable()) connectWorker_.join();
            CloseRemoteSessionWindow();
            if (remoteSessions_) remoteSessions_->StopClientSessions();
            if (captchaPresenter_) captchaPresenter_->CloseAll();
            if (clipboardSyncTimer_) clipboardSyncTimer_.Stop();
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
            if (trayIcon_) trayIcon_->Remove();
            if (taskbarFlash_) taskbarFlash_->Clear();
            {
                std::scoped_lock lock(quickLaunchProcessMutex_);
                for (auto const& [requestId, process] : quickLaunchProcesses_) CloseHandle(process.Process);
                quickLaunchProcesses_.clear();
            }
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

        void RequestServiceAutoStart(bool enabled, Osmium::Core::SettingsService const& settings)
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
                serviceAutoStart_.IsChecked(Osmium::Core::IsServiceAutoStartEnabled());
                accountStatus_.Text(L"Could not stage the account identity for the background host.");
                return;
            }
            const auto dataDirectory = settings.DataDirectory();
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(enabled ? L"Enabling the background host…" : L"Disabling the background host…");
            std::thread([weak = get_weak(), dispatcher, enabled, dataDirectory]
                        {
                            bool success = false;
                            try
                            {
                                success = enabled ? Osmium::Core::EnableServiceAutoStart(dataDirectory) :
                                    Osmium::Core::DisableServiceAutoStart();
                            }
                            catch (...)
                            {
                            }
                            if (dispatcher) dispatcher.TryEnqueue([weak, success, enabled]
                                                                  {
                                                                      if (auto app = weak.get())
                                                                      {
                                                                          const bool active = Osmium::Core::IsServiceAutoStartEnabled();
                                                                          app->serviceAutoStart_.IsChecked(active);
                                                                          app->accountStatus_.Text(success ? L"Background host setting updated" :
                                                                                                   L"Could not update the background host setting");
                                                                      }
                                                                  });
                        }).detach();
        }

        void StartQrLogin()
        {
            try
            {
                InitializeAccount();
            }
            catch (winrt::hresult_error const& error)
            {
                qrStatus_.Text(error.message()); return;
            }
            qrWorker_.request_stop();
            if (qrWorker_.joinable()) qrWorker_.join();
            qrId_.clear();
            qrPollSecret_.clear();
            qrImage_.Source(nullptr);
            qrImage_.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
            qrStatus_.Text(L"Creating a sign-in QR code…");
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
                                                                                           if (auto target = weak.get()) target->qrStatus_.Text(L"Could not create QR sign-in session (" + std::to_wstring(code) + L")");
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
                                                                                           if (auto target = weak.get()) target->qrStatus_.Text(L"The QR sign-in response was incomplete.");
                                                                                       });
                                                 return;
                                             }
                                             if (dispatcher) dispatcher.TryEnqueue([weak, qrUrl, qrId, pollSecret]
                                                                                   {
                                                                                       if (auto target = weak.get())
                                                                                       {
                                                                                           target->qrId_ = qrId;
                                                                                           target->qrPollSecret_ = pollSecret;
                                                                                           target->qrImage_.Source(Osmium::Core::CreateQrCodeBitmap(qrUrl, 416));
                                                                                           target->qrImage_.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
                                                                                           target->qrStatus_.Text(L"Scan this code with your phone to sign in.");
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
                                                 if (status.code == Osmium::Core::OsmiumErrorCode::NetworkError)
                                                 {
                                                     if (++networkErrors >= 6)
                                                     {
                                                         if (dispatcher) dispatcher.TryEnqueue([weak]
                                                                                               {
                                                                                                   if (auto target = weak.get()) target->qrStatus_.Text(L"QR sign-in expired after repeated network errors.");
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
                                                                                               if (auto target = weak.get()) target->qrStatus_.Text(L"QR sign-in expired (" + std::to_wstring(code) + L")");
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
                                                                                               if (auto target = weak.get()) target->qrStatus_.Text(message);
                                                                                           });
                                                 }
                                                 else if (state == L"confirmed")
                                                 {
                                                     const bool applied = app->account_->ApplyQrLoginSession(data);
                                                     if (dispatcher) dispatcher.TryEnqueue([weak, applied]
                                                                                           {
                                                                                               if (auto target = weak.get())
                                                                                               {
                                                                                                   target->qrStatus_.Text(applied ? L"QR sign-in succeeded." : L"QR sign-in returned an invalid session.");
                                                                                                   target->qrImage_.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
                                                                                                   target->qrId_.clear(); target->qrPollSecret_.clear();
                                                                                                   if (applied)
                                                                                                   {
                                                                                                       target->OnAccountAuthenticated(); target->RefreshAccountDevices();
                                                                                                   }
                                                                                               }
                                                                                           });
                                                     return;
                                                 }
                                                 else if (state == L"cancelled" || state == L"expired")
                                                 {
                                                     if (dispatcher) dispatcher.TryEnqueue([weak]
                                                                                           {
                                                                                               if (auto target = weak.get()) target->qrStatus_.Text(L"QR sign-in was cancelled or expired.");
                                                                                           });
                                                     return;
                                                 }
                                             }
                                             if (!stopToken.stop_requested() && dispatcher) dispatcher.TryEnqueue([weak]
                                                                                                                  {
                                                                                                                      if (auto target = weak.get()) target->qrStatus_.Text(L"QR sign-in expired.");
                                                                                                                  });
                                         }
                                         catch (std::exception const& error)
                                         {
                                             if (dispatcher) dispatcher.TryEnqueue([weak, message = std::string(error.what())]
                                                                                   {
                                                                                       if (auto target = weak.get()) target->qrStatus_.Text(winrt::to_hstring(message));
                                                                                   });
                                         }
                                     });
        }

        void CancelQrLogin()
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
            qrImage_.Source(nullptr);
            qrImage_.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
            qrStatus_.Text(L"QR sign-in cancelled.");
        }

        void RunServiceInstaller(bool install)
        {
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            systemServiceStatus_.Text(install ? L"Installing the Windows service…" : L"Removing the Windows service…");
            std::thread([weak = get_weak(), dispatcher, install]
                        {
                            const bool success = Osmium::Core::SystemServiceControl::RunElevatedCommand(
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
                                                                          app->systemServiceStatus_.Text(success
                                                                                                         ? (running ? L"Windows service is installed and running" : L"Windows service installation completed")
                                                                                                         : L"Windows service operation failed or was cancelled");
                                                                      }
                                                                  });
                        }).detach();
        }

        void HandleRemotePowerMessage(winrt::Windows::Data::Json::JsonObject const& message)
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
                Osmium::Core::RemotePowerCommand command;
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
                Osmium::Core::RemotePowerWolRelay relay;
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

        void QueueAnnouncements(std::vector<Osmium::Core::ServerAnnouncement> announcements)
        {
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            if (!dispatcher) return;
            dispatcher.TryEnqueue([weak = get_weak(), announcements = std::move(announcements)]() mutable
                                  {
                                      if (auto app = weak.get())
                                      {
                                          for (auto& announcement : announcements)
                                          {
                                              if (announcement.id.empty() || announcement.title.empty()) continue;
                                              const auto dismissed = std::find(app->settingsModel_.DismissedAnnouncementIds.begin(),
                                                                               app->settingsModel_.DismissedAnnouncementIds.end(), announcement.id);
                                              if (dismissed == app->settingsModel_.DismissedAnnouncementIds.end() &&
                                                  app->queuedAnnouncementIds_.insert(announcement.id).second)
                                                  app->pendingAnnouncements_.push_back(std::move(announcement));
                                          }
                                          app->ShowNextAnnouncement();
                                      }
                                  });
        }

        void HandleAnnouncementMessage(winrt::Windows::Data::Json::JsonObject const& message)
        {
            if (message.GetNamedString(L"type", L"") != L"announcement_push" || !message.HasKey(L"announcements") ||
                message.GetNamedValue(L"announcements").ValueType() != winrt::Windows::Data::Json::JsonValueType::Array) return;
            std::vector<Osmium::Core::ServerAnnouncement> announcements;
            for (auto const& value : message.GetNamedArray(L"announcements"))
                if (value.ValueType() == winrt::Windows::Data::Json::JsonValueType::Object)
                    announcements.push_back(Osmium::Core::ServerAnnouncement::FromJson(value.GetObject()));
            QueueAnnouncements(std::move(announcements));
        }

        void HandleQuickLaunchMessage(winrt::Windows::Data::Json::JsonObject const& message)
        {
            const auto type = message.GetNamedString(L"type", L"");
            if (type != L"quick_launch_browse_req" && type != L"quick_launch_validate_req" &&
                type != L"quick_launch_start_req" && type != L"quick_launch_cancel") return;
            const std::wstring requestId(message.GetNamedString(L"requestId", L""));
            const std::wstring requesterDeviceId(message.GetNamedString(L"requesterDeviceId", L""));
            if (type == L"quick_launch_cancel")
            {
                std::scoped_lock lock(quickLaunchProcessMutex_);
                if (const auto found = quickLaunchProcesses_.find(requestId); found != quickLaunchProcesses_.end())
                {
                    if (CompareStringOrdinal(found->second.RequesterDeviceId.c_str(), -1, requesterDeviceId.c_str(), -1, TRUE) == CSTR_EQUAL)
                    {
                        TerminateProcess(found->second.Process, ERROR_CANCELLED);
                        CloseHandle(found->second.Process);
                        quickLaunchProcesses_.erase(found);
                    }
                }
                return;
            }
            const std::wstring requesterUserId(message.GetNamedString(L"requesterUserId", L""));
            const std::wstring path(message.GetNamedString(L"path", L""));
            const bool authorized = settingsModel_.HostAllowQuickLaunch && account_ && account_->IsLoggedIn() &&
                !requesterUserId.empty() && CompareStringOrdinal(requesterUserId.c_str(), -1,
                                                                 account_->UserId().c_str(), -1, TRUE) == CSTR_EQUAL;

            if (type == L"quick_launch_start_req")
            {
                Osmium::Core::QuickLaunchStartResponse response;
                response.RequestId = requestId;
                response.HostDeviceId = deviceId_.c_str();
                response.Status = L"failed";
                if (!authorized)
                {
                    response.Code = settingsModel_.HostAllowQuickLaunch ? Osmium::Core::OsmiumErrorCode::Forbidden : Osmium::Core::OsmiumErrorCode::QuickLaunchDisabled;
                    response.Reason = settingsModel_.HostAllowQuickLaunch ? L"NOT_AUTHORIZED" : L"QUICK_LAUNCH_DISABLED";
                }
                else
                {
                    void* processHandle{};
                    std::uint32_t processId{};
                    std::wstring launchError;
                    if (!Osmium::Core::LaunchLocalExecutable(message.GetNamedString(L"exePath", L""),
                                                             &processHandle, &processId, &launchError))
                    {
                        response.Code = launchError == L"INVALID_EXECUTABLE" ? Osmium::Core::OsmiumErrorCode::InvalidInput : Osmium::Core::OsmiumErrorCode::InternalError;
                        response.Reason = std::move(launchError);
                    }
                    else
                    {
                        response.Ok = true;
                        response.Code = Osmium::Core::OsmiumErrorCode::Ok;
                        response.Status = L"launched";
                        response.ProcessId = processId;
                        if (processHandle)
                        {
                            std::scoped_lock lock(quickLaunchProcessMutex_);
                            for (auto it = quickLaunchProcesses_.begin(); it != quickLaunchProcesses_.end();)
                            {
                                if (WaitForSingleObject(it->second.Process, 0) == WAIT_OBJECT_0)
                                {
                                    CloseHandle(it->second.Process);
                                    it = quickLaunchProcesses_.erase(it);
                                }
                                else ++it;
                            }
                            quickLaunchProcesses_[requestId] = { static_cast<HANDLE>(processHandle), requesterDeviceId };
                        }
                    }
                }
                if (signaling_) signaling_->SendQuickLaunchStartResponse(requesterDeviceId, response);
                return;
            }

            if (type == L"quick_launch_browse_req")
            {
                auto result = authorized ? Osmium::Core::BrowseLocalDirectory(path) : Osmium::Core::QuickLaunchBrowseResult{};
                result.RequestId = requestId;
                result.HostDeviceId = deviceId_.c_str();
                if (!authorized)
                {
                    result.Code = settingsModel_.HostAllowQuickLaunch ? Osmium::Core::OsmiumErrorCode::Forbidden : Osmium::Core::OsmiumErrorCode::QuickLaunchDisabled;
                    result.Reason = settingsModel_.HostAllowQuickLaunch ? L"NOT_AUTHORIZED" : L"QUICK_LAUNCH_DISABLED";
                }
                if (signaling_) signaling_->SendQuickLaunchBrowseResponse(requesterDeviceId, result);
                return;
            }

            auto result = authorized ? Osmium::Core::ValidateLocalExecutablePath(path) : Osmium::Core::QuickLaunchValidateResult{};
            result.RequestId = requestId;
            result.HostDeviceId = deviceId_.c_str();
            if (!authorized)
            {
                result.Code = settingsModel_.HostAllowQuickLaunch ? Osmium::Core::OsmiumErrorCode::Forbidden : Osmium::Core::OsmiumErrorCode::QuickLaunchDisabled;
                result.Reason = settingsModel_.HostAllowQuickLaunch ? L"NOT_AUTHORIZED" : L"QUICK_LAUNCH_DISABLED";
            }
            if (signaling_) signaling_->SendQuickLaunchValidateResponse(requesterDeviceId, result);
        }

        void ShowNextAnnouncement()
        {
            if (announcementDialogActive_ || pendingAnnouncements_.empty()) return;
            announcementDialogActive_ = true;
            auto announcement = std::move(pendingAnnouncements_.front());
            pendingAnnouncements_.pop_front();
            ShowAnnouncementDialog(std::move(announcement));
        }

        winrt::fire_and_forget ShowAnnouncementDialog(Osmium::Core::ServerAnnouncement announcement)
        {
            auto self = get_strong();
            try
            {
                auto dialog = self->announcementDialog_;
                dialog.Title(winrt::box_value(announcement.title));
                self->announcementText_.Text(announcement.content);
                dialog.XamlRoot(self->panel_.XamlRoot());
                dialog.DefaultButton(announcement.important ? winrt::Microsoft::UI::Xaml::Controls::ContentDialogButton::Close : winrt::Microsoft::UI::Xaml::Controls::ContentDialogButton::None);
                co_await dialog.ShowAsync();
                self->settingsModel_.DismissedAnnouncementIds.push_back(announcement.id);
                const Osmium::Core::SettingsService settings(Osmium::Core::ExecutableDirectory());
                settings.SaveSettings(self->settingsModel_);
            }
            catch (...)
            {
            }
            self->queuedAnnouncementIds_.erase(announcement.id);
            self->announcementDialogActive_ = false;
            self->ShowNextAnnouncement();
        }

        winrt::fire_and_forget ShowIncomingSessionApproval(std::wstring deviceName, std::wstring deviceId,
                                                           std::shared_ptr<std::promise<bool>> result)
        {
            auto self = get_strong();
            bool accepted = false;
            try
            {
                self->window_.AppWindow().Show();
                self->window_.Activate();
                auto dialog = self->approvalDialog_;
                self->approvalText_.Text(L"Allow " + deviceName + L" (" + deviceId + L") to connect?");
                dialog.XamlRoot(self->panel_.XamlRoot());
                accepted = co_await dialog.ShowAsync() == winrt::Microsoft::UI::Xaml::Controls::ContentDialogResult::Primary;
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

        winrt::fire_and_forget ShowPortMappingApproval(std::wstring address, int port,
                                                       std::shared_ptr<std::promise<bool>> result)
        {
            auto self = get_strong();
            bool accepted = false;
            try
            {
                self->window_.AppWindow().Show();
                self->window_.Activate();
                self->portMappingApprovalText_.Text(L"Allow a remote peer to connect to " + address + L":" + std::to_wstring(port) + L" on this device?");
                self->portMappingApprovalDialog_.XamlRoot(self->panel_.XamlRoot());
                accepted = co_await self->portMappingApprovalDialog_.ShowAsync() ==
                    winrt::Microsoft::UI::Xaml::Controls::ContentDialogResult::Primary;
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

        void ShowErrorDialog(winrt::hstring const& message)
        {
            ShowErrorDialogAsync(std::wstring(message));
        }

        void ShowErrorDialog(wchar_t const* message)
        {
            ShowErrorDialogAsync(message ? std::wstring(message) : std::wstring{});
        }

        winrt::fire_and_forget ShowErrorDialogAsync(std::wstring message)
        {
            auto self = get_strong();
            try
            {
                self->errorText_.Text(message);
                self->errorDialog_.XamlRoot(self->panel_.XamlRoot());
                co_await self->errorDialog_.ShowAsync();
            }
            catch (...)
            {
            }
        }

        void FetchStartupAnnouncements()
        {
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            std::thread([weak = get_weak(), dispatcher]
                        {
                            std::vector<Osmium::Core::ServerAnnouncement> announcements;
                            try
                            {
                                const Osmium::Core::SettingsService settings(Osmium::Core::ExecutableDirectory());
                                announcements = Osmium::Core::AnnouncementService::FetchActive(settings);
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

        void RefreshOAuthProviders()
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
                                                                          for (std::size_t i = 0; i < app->oauthButtons_.size(); ++i)
                                                                              app->oauthButtons_[i].Visibility(available[i] ? winrt::Microsoft::UI::Xaml::Visibility::Visible : winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
                                                                  });
                        }).detach();
        }

        void RefreshAccountDevices()
        {
            try
            {
                InitializeAccount();
            }
            catch (winrt::hresult_error const& error)
            {
                accountStatus_.Text(error.message());
                return;
            }
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(L"Loading account devices…");
            std::thread([weak = get_weak(), dispatcher]
                        {
                            std::vector<Osmium::Core::AccountDevice> devices;
                            int errorCode = 0;
                            if (auto app = weak.get())
                            {
                                try
                                {
                                    const auto result = app->account_->RefreshDevices();
                                    errorCode = result.code;
                                    if (result.ok) devices = app->account_->Devices();
                                }
                                catch (...)
                                {
                                    errorCode = Osmium::Core::OsmiumErrorCode::NetworkError;
                                }
                            }
                            if (dispatcher) dispatcher.TryEnqueue([weak, devices = std::move(devices), errorCode]
                                                                  {
                                                                      if (auto app = weak.get())
                                                                      {
                                                                          auto entries = app->remoteConnectViewModel_.AccountDevices();
                                                                          entries.Clear();
                                                                          for (auto const& device : devices)
                                                                          {
                                                                              std::wstring text = device.deviceName + L" · " +
                                                                                  Osmium::Core::DeviceIdentity::FormatDeviceId(device.deviceId) + L" · " + device.osVersion;
                                                                              text += device.online ? L" · Online" : L" · Offline";
                                                                              entries.Append(winrt::Osmium::ViewModels::RemoteDeviceEntry(device.deviceId, text, device.deviceName, device.online));
                                                                          }
                                                                          app->remoteConnectViewModel_.Status(errorCode == 0 ?
                                                                              L"Loaded " + std::to_wstring(devices.size()) + L" account devices" :
                                                                              L"Could not load devices (" + std::to_wstring(errorCode) + L")");
                                                                      }
                                                                  });
                        }).detach();
        }

        void UpdateAccountProfile()
        {
            const std::wstring username(accountUsername_.Text());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(L"Updating account profile…");
            std::thread([weak = get_weak(), dispatcher, username]
                        {
                            bool ok = false;
                            int code = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                          app->accountStatus_.Text(ok ? L"Account profile updated" :
                                                                                                   L"Profile update failed (" + std::to_wstring(code) + L")");
                                                                          if (ok) app->accountUsername_.Text(app->account_->Username());
                                                                      }
                                                                  });
                        }).detach();
        }

        void SendRemotePower(std::wstring const& action)
        {
            if (selectedAccountDevice_.empty())
            {
                accountStatus_.Text(L"Select a device first.");
                return;
            }
            const auto deviceId = std::wstring(selectedAccountDevice_);
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(L"Sending " + action + L" request…");
            std::thread([weak = get_weak(), dispatcher, deviceId, action]
                        {
                            Osmium::Core::RemotePowerResult result{};
                            if (auto app = weak.get())
                            {
                                try
                                {
                                    result = app->account_->SendRemotePower(deviceId, action);
                                }
                                catch (...)
                                {
                                    result.errorCode = Osmium::Core::OsmiumErrorCode::NetworkError;
                                }
                            }
                            if (dispatcher) dispatcher.TryEnqueue([weak, action, result]
                                                                  {
                                                                      if (auto app = weak.get())
                                                                          app->accountStatus_.Text(result.ok ? L"Power request accepted · local WoL packets " +
                                                                                                   std::to_wstring(result.localPacketsSent) : L"Power request failed (" +
                                                                                                   std::to_wstring(result.errorCode) + L")");
                                                                  });
                        }).detach();
        }

        void RefreshQuickLaunchApps()
        {
            try
            {
                InitializeAccount();
            }
            catch (...)
            {
                accountQuickLaunchStatus_.Text(L"Could not initialize the account service."); return;
            }
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountQuickLaunchStatus_.Text(L"Loading saved quick-launch apps…");
            std::thread([weak = get_weak(), dispatcher]
                        {
                            std::vector<std::tuple<std::wstring, std::wstring, std::wstring>> apps;
                            int code{ Osmium::Core::OsmiumErrorCode::NetworkError };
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
                                            apps.emplace_back(std::wstring(item.GetNamedString(L"id", L"")),
                                                              std::wstring(item.GetNamedString(L"device_id", L"")),
                                                              std::wstring(item.GetNamedString(L"device_name", L"")) + L" · " +
                                                              std::wstring(item.GetNamedString(L"name", L"")) + L" · " +
                                                              std::wstring(item.GetNamedString(L"exe_path", L"")));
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
                                                                          app->accountQuickLaunchApps_.Items().Clear();
                                                                          for (auto const& [id, deviceId, description] : apps)
                                                                          {
                                                                              winrt::Microsoft::UI::Xaml::Controls::ListViewItem item;
                                                                              item.Content(winrt::box_value(description));
                                                                              item.Tag(winrt::box_value(id));
                                                                              app->accountQuickLaunchApps_.Items().Append(item);
                                                                          }
                                                                          app->accountQuickLaunchStatus_.Text(code == Osmium::Core::OsmiumErrorCode::Ok
                                                                                                              ? L"Saved applications refreshed." : L"Could not load saved apps (" + std::to_wstring(code) + L")");
                                                                      }
                                                                  });
                        }).detach();
        }

        void AddQuickLaunchApp()
        {
            auto deviceId = std::wstring(quickLaunchAppDeviceId_.Text());
            if (deviceId.empty()) deviceId = std::wstring(selectedAccountDevice_);
            const auto name = std::wstring(quickLaunchAppName_.Text());
            const auto path = std::wstring(quickLaunchAppPath_.Text());
            if (deviceId.empty() || name.empty() || path.empty())
            {
                accountQuickLaunchStatus_.Text(L"Enter a device ID, app name, and executable path.");
                return;
            }
            try
            {
                InitializeAccount();
            }
            catch (...)
            {
                accountQuickLaunchStatus_.Text(L"Could not initialize the account service."); return;
            }
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountQuickLaunchStatus_.Text(L"Saving quick-launch app…");
            std::thread([weak = get_weak(), dispatcher, deviceId, name, path]
                        {
                            bool ok{};
                            int code{ Osmium::Core::OsmiumErrorCode::NetworkError };
                            if (auto app = weak.get())
                            {
                                try
                                {
                                    const auto result = app->account_->AddQuickLaunchApp(deviceId, name, path);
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
                                                                          app->accountQuickLaunchStatus_.Text(ok ? L"Quick-launch app saved." : L"Could not save app (" + std::to_wstring(code) + L")");
                                                                          if (ok)
                                                                          {
                                                                              app->quickLaunchAppName_.Text(L""); app->quickLaunchAppPath_.Text(L""); app->RefreshQuickLaunchApps();
                                                                          }
                                                                      }
                                                                  });
                        }).detach();
        }

        void DeleteQuickLaunchApp()
        {
            auto item = accountQuickLaunchApps_.SelectedItem().try_as<winrt::Microsoft::UI::Xaml::Controls::ListViewItem>();
            if (!item) return;
            const auto id = std::wstring(winrt::unbox_value<winrt::hstring>(item.Tag()));
            try
            {
                InitializeAccount();
            }
            catch (...)
            {
                accountQuickLaunchStatus_.Text(L"Could not initialize the account service."); return;
            }
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            std::thread([weak = get_weak(), dispatcher, id]
                        {
                            bool ok{};
                            int code{ Osmium::Core::OsmiumErrorCode::NetworkError };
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
                                                                          app->accountQuickLaunchStatus_.Text(ok ? L"Quick-launch app deleted." : L"Could not delete app (" + std::to_wstring(code) + L")");
                                                                          if (ok) app->RefreshQuickLaunchApps();
                                                                      }
                                                                  });
                        }).detach();
        }

        void RefreshBlacklist()
        {
            try
            {
                InitializeAccount();
            }
            catch (...)
            {
                blacklistStatus_.Text(L"Could not initialize the account service."); return;
            }
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            std::thread([weak = get_weak(), dispatcher]
                        {
                            std::vector<std::pair<std::wstring, std::wstring>> blocked;
                            int code{ Osmium::Core::OsmiumErrorCode::NetworkError };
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
                                                                          app->blacklist_.Items().Clear();
                                                                          for (auto const& [id, name] : blocked)
                                                                          {
                                                                              winrt::Microsoft::UI::Xaml::Controls::ListViewItem item;
                                                                              item.Content(winrt::box_value(name));
                                                                              item.Tag(winrt::box_value(id));
                                                                              app->blacklist_.Items().Append(item);
                                                                          }
                                                                          app->blacklistStatus_.Text(code == Osmium::Core::OsmiumErrorCode::Ok
                                                                                                     ? L"Blocked accounts refreshed." : L"Could not load blocked accounts (" + std::to_wstring(code) + L")");
                                                                      }
                                                                  });
                        }).detach();
        }

        void RemoveBlacklistUser()
        {
            auto item = blacklist_.SelectedItem().try_as<winrt::Microsoft::UI::Xaml::Controls::ListViewItem>();
            if (!item) return;
            const auto id = std::wstring(winrt::unbox_value<winrt::hstring>(item.Tag()));
            try
            {
                InitializeAccount();
            }
            catch (...)
            {
                blacklistStatus_.Text(L"Could not initialize the account service."); return;
            }
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            std::thread([weak = get_weak(), dispatcher, id]
                        {
                            bool ok{};
                            int code{ Osmium::Core::OsmiumErrorCode::NetworkError };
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
                                                                          app->blacklistStatus_.Text(ok ? L"Account unblocked." : L"Could not unblock account (" + std::to_wstring(code) + L")");
                                                                          if (ok) app->RefreshBlacklist();
                                                                      }
                                                                  });
                        }).detach();
        }

        void RefreshAccountHistory()
        {
            try
            {
                InitializeAccount();
            }
            catch (...)
            {
                accountHistoryStatus_.Text(L"Could not initialize the account service."); return;
            }
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountHistoryStatus_.Text(L"Loading account history…");
            std::thread([weak = get_weak(), dispatcher]
                        {
                            std::vector<std::wstring> logins, remote;
                            int code{ Osmium::Core::OsmiumErrorCode::NetworkError };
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
                                                                          app->loginHistory_.Items().Clear();
                                                                          app->remoteHistory_.Items().Clear();
                                                                          for (auto const& record : logins) app->loginHistory_.Items().Append(winrt::box_value(record));
                                                                          for (auto const& record : remote) app->remoteHistory_.Items().Append(winrt::box_value(record));
                                                                          app->accountHistoryStatus_.Text(code == Osmium::Core::OsmiumErrorCode::Ok
                                                                                                          ? L"Account history refreshed." : L"Could not load all account history (" + std::to_wstring(code) + L")");
                                                                      }
                                                                  });
                        }).detach();
        }

        void LoadTouchLayouts(bool reset, bool next = false)
        {
            if (!account_ || !account_->IsLoggedIn())
            {
                touchLayoutStatus_.Text(L"Sign in to manage touch layouts.");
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
            const auto mode = touchLayoutMode_.SelectedIndex();
            const auto cursor = touchLayoutCursor_;
            auto query = std::wstring(touchLayoutSearch_.Text());
            while (!query.empty() && iswspace(query.front())) query.erase(query.begin());
            while (!query.empty() && iswspace(query.back())) query.pop_back();
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            touchLayoutStatus_.Text(L"Loading touch layouts…");
            std::thread([weak = get_weak(), dispatcher, mode, cursor, query = std::move(query)]
                        {
                            std::vector<std::tuple<std::wstring, std::wstring, std::wstring>> rows;
                            std::optional<std::wstring> nextCursor;
                            std::wstring error;
                            int code{ Osmium::Core::OsmiumErrorCode::NetworkError };
                            if (auto app = weak.get())
                            {
                                try
                                {
                                    Osmium::Core::AccountApiResult result;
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
                                                                          app->touchLayouts_.Items().Clear();
                                                                          for (auto const& [id, name, details] : rows)
                                                                          {
                                                                              winrt::Microsoft::UI::Xaml::Controls::ListViewItem item;
                                                                              item.Content(winrt::box_value(details.empty() ? name : name + L" · " + details));
                                                                              item.Tag(winrt::box_value(id));
                                                                              app->touchLayouts_.Items().Append(item);
                                                                          }
                                                                          app->touchLayoutCursor_ = cursor;
                                                                          app->touchLayoutNext_ = std::move(nextCursor);
                                                                          app->touchLayoutStatus_.Text(error.empty() ?
                                                                                                       (rows.empty() ? L"No touch layouts found." : L"Touch layouts loaded.") : error);
                                                                      }
                                                                  });
                        }).detach();
        }

        void ImportSelectedTouchLayout()
        {
            if (touchLayoutMode_.SelectedIndex() == 0) return;
            auto item = touchLayouts_.SelectedItem().try_as<winrt::Microsoft::UI::Xaml::Controls::ListViewItem>();
            if (!item) return;
            const auto id = std::wstring(winrt::unbox_value<winrt::hstring>(item.Tag()));
            const auto view = touchLayoutMode_.SelectedIndex() == 1 ? std::wstring(L"inbox") : std::wstring(L"market");
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            touchLayoutStatus_.Text(L"Importing touch layout…");
            std::thread([weak = get_weak(), dispatcher, id, view]
                        {
                            bool ok{};
                            int code{ Osmium::Core::OsmiumErrorCode::NetworkError };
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
                                                                          app->touchLayoutStatus_.Text(ok ? L"Touch layout imported." : L"Import failed (" + std::to_wstring(code) + L")");
                                                                          if (ok) app->LoadTouchLayouts(true);
                                                                      }
                                                                  });
                        }).detach();
        }

        void RenameAccountDevice()
        {
            const std::wstring customName(remoteConnectViewModel_.RenameName());
            RunDeviceMutation(L"Renaming device…", [customName](Osmium::Core::AccountService& account,
                                                                std::wstring const& deviceId)
                              {
                                  return account.RenameDevice(deviceId, customName);
                              });
        }

        void RemoveAccountDevice()
        {
            RunDeviceMutation(L"Removing device…", [](Osmium::Core::AccountService& account,
                                                      std::wstring const& deviceId)
                              {
                                  return account.RemoveDevice(deviceId);
                              });
        }

        template <typename Mutation>
        void RunDeviceMutation(std::wstring_view progress, Mutation mutation)
        {
            if (selectedAccountDevice_.empty())
            {
                accountStatus_.Text(L"Select a device first.");
                return;
            }
            const auto id = std::wstring(selectedAccountDevice_);
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(progress);
            std::thread([weak = get_weak(), dispatcher, id, mutation = std::move(mutation)]() mutable
                        {
                            int code = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                          app->accountStatus_.Text(ok ? L"Device updated" : L"Device request failed (" +
                                                                                                   std::to_wstring(code) + L")");
                                                                          if (ok) app->RefreshAccountDevices();
                                                                      }
                                                                  });
                        }).detach();
        }

        void SignIn()
        {
            try
            {
                InitializeAccount();
            }
            catch (winrt::hresult_error const& error)
            {
                accountStatus_.Text(error.message());
                return;
            }
            const std::wstring email(accountEmail_.Text());
            const std::wstring password(accountPassword_.Password());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(L"Signing in…");
            std::thread([weak = get_weak(), dispatcher, email, password]
                        {
                            bool succeeded = false;
                            int code = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                              self->accountPassword_.Password(L"");
                                                              if (code == Osmium::Core::OsmiumErrorCode::TwoFaRequired && !twoFaToken.empty())
                                                              {
                                                                  self->twoFaToken_ = twoFaToken;
                                                                  self->twoFaCode_.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
                                                                  self->accountStatus_.Text(L"Enter the two-factor authentication code.");
                                                                  return;
                                                              }
                                                              self->accountStatus_.Text(succeeded ? L"Signed in as " + accountName :
                                                                                        AccountError(code, L"Sign-in failed with code "));
                                                              if (succeeded) self->OnAccountAuthenticated();
                                                              if (succeeded)
                                                              {
                                                                  self->twoFaToken_.clear();
                                                                  self->twoFaCode_.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
                                                              }
                                                          }
                                                      });
                            }
                        }).detach();
        }

        void LookupRecovery()
        {
            try
            {
                InitializeAccount();
            }
            catch (winrt::hresult_error const& error)
            {
                accountStatus_.Text(error.message()); return;
            }
            const std::wstring email(accountEmail_.Text());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(L"Looking up recovery options…");
            std::thread([weak = get_weak(), dispatcher, email]
                        {
                            std::wstring token;
                            std::wstring options;
                            int code = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                          app->recoveryTokenStatus_.Text(token.empty() ?
                                                                                                         L"No recovery options returned. Error " + std::to_wstring(code) : options);
                                                                      }
                                                                  });
                        }).detach();
        }

        winrt::hstring SelectedRecoveryChannel() const
        {
            const auto item = recoveryChannel_.SelectedItem();
            return item ? winrt::unbox_value<winrt::hstring>(item.as<winrt::Microsoft::UI::Xaml::Controls::ComboBoxItem>().Tag()) : L"primary";
        }

        void SendPasswordResetCode()
        {
            if (recoveryToken_.empty())
            {
                accountStatus_.Text(L"Find recovery options first."); return;
            }
            SendRecoveryAction(false);
        }

        void SendRecoveryLoginCode()
        {
            if (recoveryToken_.empty())
            {
                accountStatus_.Text(L"Find recovery options first."); return;
            }
            SendRecoveryAction(true);
        }

        void SendRecoveryAction(bool login)
        {
            const auto token = std::wstring(recoveryToken_);
            const auto email = std::wstring(confirmEmail_.Text());
            const auto channel = std::wstring(SelectedRecoveryChannel());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(L"Sending recovery code…");
            std::thread([weak = get_weak(), dispatcher, token, email, channel, login]
                        {
                            int code = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                      if (auto app = weak.get()) app->accountStatus_.Text(ok ? L"Recovery code sent" :
                                                                                                                          L"Could not send recovery code (" + std::to_wstring(code) + L")");
                                                                  });
                        }).detach();
        }

        void ConfirmPasswordReset()
        {
            const auto token = std::wstring(recoveryToken_);
            const auto email = std::wstring(confirmEmail_.Text());
            const auto channel = std::wstring(SelectedRecoveryChannel());
            const std::wstring code(recoveryCode_.Text());
            const std::wstring password(newPassword_.Password());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            std::thread([weak = get_weak(), dispatcher, token, email, channel, code, password]
                        {
                            int resultCode = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                          app->accountStatus_.Text(ok ? L"Password reset" :
                                                                                                   L"Password reset failed (" + std::to_wstring(resultCode) + L")");
                                                                          if (ok) app->newPassword_.Password(L"");
                                                                      }
                                                                  });
                        }).detach();
        }

        void ConfirmRecoveryLogin()
        {
            const auto token = std::wstring(recoveryToken_);
            const auto email = std::wstring(confirmEmail_.Text());
            const std::wstring code(recoveryCode_.Text());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            std::thread([weak = get_weak(), dispatcher, token, email, code]
                        {
                            bool ok = false;
                            int resultCode = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                          app->accountStatus_.Text(ok ? L"Recovery login succeeded" : AccountError(resultCode, L"Recovery login failed with code "));
                                                                      }
                                                                  });
                        }).detach();
        }

        void SendRegistrationCode()
        {
            try
            {
                InitializeAccount();
            }
            catch (winrt::hresult_error const& error)
            {
                accountStatus_.Text(error.message());
                return;
            }
            const std::wstring email(accountEmail_.Text());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(L"Requesting verification code…");
            std::thread([weak = get_weak(), dispatcher, email]
                        {
                            int code = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                      if (auto app = weak.get()) app->accountStatus_.Text(ok ?
                                                                                                                          L"Verification code sent" : AccountError(code, L"Request failed with code "));
                                                                  });
                        }).detach();
        }

        void CompleteRegistration()
        {
            try
            {
                InitializeAccount();
            }
            catch (winrt::hresult_error const& error)
            {
                accountStatus_.Text(error.message());
                return;
            }
            const std::wstring email(accountEmail_.Text());
            const std::wstring username(registrationUsername_.Text());
            const std::wstring password(accountPassword_.Password());
            const std::wstring code(registrationCode_.Text());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(L"Creating account…");
            std::thread([weak = get_weak(), dispatcher, email, username, password, code]
                        {
                            int resultCode = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                          app->accountStatus_.Text(ok ? L"Account created and signed in as " + accountName :
                                                                                                   AccountError(resultCode, L"Registration failed with code "));
                                                                          if (ok)
                                                                          {
                                                                              app->OnAccountAuthenticated();
                                                                              app->accountPassword_.Password(L"");
                                                                              app->registrationCode_.Text(L"");
                                                                          }
                                                                      }
                                                                  });
                        }).detach();
        }

        void VerifyTwoFa()
        {
            if (twoFaToken_.empty())
            {
                accountStatus_.Text(L"Start sign-in first.");
                return;
            }
            const std::wstring token(twoFaToken_);
            const std::wstring code(twoFaCode_.Text());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(L"Verifying code…");
            std::thread([weak = get_weak(), dispatcher, token, code]
                        {
                            bool succeeded = false;
                            int resultCode = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                          if (succeeded || resultCode == Osmium::Core::OsmiumErrorCode::TwoFaExpired)
                                                                          {
                                                                              self->twoFaToken_.clear();
                                                                              self->twoFaCode_.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
                                                                          }
                                                                          if (succeeded) self->OnAccountAuthenticated();
                                                                          self->accountStatus_.Text(succeeded ? L"Two-factor verification succeeded" :
                                                                                                    AccountError(resultCode, L"Verification failed with code "));
                                                                      }
                                                                  });
                        }).detach();
        }

        void SignInWithKey()
        {
            try
            {
                InitializeAccount();
            }
            catch (winrt::hresult_error const& error)
            {
                accountStatus_.Text(error.message());
                return;
            }
            const std::wstring key(loginKey_.Text());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(L"Signing in with login key…");
            std::thread([weak = get_weak(), dispatcher, key]
                        {
                            bool succeeded = false;
                            int code = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                          if (code == Osmium::Core::OsmiumErrorCode::TwoFaRequired && !twoFaToken.empty())
                                                                          {
                                                                              app->twoFaToken_ = twoFaToken;
                                                                              app->twoFaCode_.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
                                                                              app->accountStatus_.Text(L"Enter the two-factor authentication code.");
                                                                              app->loginKey_.Text(L"");
                                                                              return;
                                                                          }
                                                                          app->accountStatus_.Text(succeeded ? L"Signed in as " + accountName :
                                                                                                   AccountError(code, L"Sign-in failed with code "));
                                                                          if (succeeded) app->OnAccountAuthenticated();
                                                                          if (succeeded) app->loginKey_.Text(L"");
                                                                      }
                                                                  });
                        }).detach();
        }

        void SignInWithOAuth(std::wstring const& provider)
        {
            try
            {
                InitializeAccount();
            }
            catch (winrt::hresult_error const& error)
            {
                accountStatus_.Text(error.message());
                return;
            }
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(L"Waiting for " + provider + L" authorization in your browser…");
            std::thread([weak = get_weak(), dispatcher, provider]
                        {
                            bool succeeded = false;
                            bool requiresTwoFa = false;
                            int code = Osmium::Core::OsmiumErrorCode::NetworkError;
                            std::wstring token;
                            std::wstring accountName;
                            if (auto app = weak.get())
                            {
                                try
                                {
                                    const auto result = app->account_->CompleteOAuthLogin(provider);
                                    succeeded = result.ok;
                                    requiresTwoFa = result.code == Osmium::Core::OsmiumErrorCode::TwoFaRequired;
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
                                                                              app->twoFaCode_.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
                                                                              app->accountStatus_.Text(L"Enter the two-factor authentication code.");
                                                                          }
                                                                          else
                                                                          {
                                                                              if (succeeded) app->OnAccountAuthenticated();
                                                                              app->accountStatus_.Text(succeeded ? L"Signed in as " + accountName :
                                                                                                       L"OAuth sign-in failed (" + std::to_wstring(code) + L")");
                                                                          }
                                                                      }
                                                                  });
                        }).detach();
        }

        std::wstring SelectedOAuthProvider() const
        {
            const auto item = oauthProvider_.SelectedItem();
            return item ? std::wstring(winrt::unbox_value<winrt::hstring>(item.as<winrt::Microsoft::UI::Xaml::Controls::ComboBoxItem>().Tag())) : L"google";
        }

        void BindOAuthProvider()
        {
            const auto provider = SelectedOAuthProvider();
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountStatus_.Text(L"Complete provider authorization in your browser…");
            std::thread([weak = get_weak(), dispatcher, provider]
                        {
                            bool ok = false;
                            int code = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                      if (auto app = weak.get()) app->accountStatus_.Text(ok ? L"Provider linked" :
                                                                                                                          L"Provider link failed (" + std::to_wstring(code) + L")");
                                                                  });
                        }).detach();
        }

        void UnbindOAuthProvider()
        {
            const auto provider = SelectedOAuthProvider();
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            std::thread([weak = get_weak(), dispatcher, provider]
                        {
                            bool ok = false;
                            int code = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                      if (auto app = weak.get()) app->accountStatus_.Text(ok ? L"Provider unlinked" :
                                                                                                                          L"Provider unlink failed (" + std::to_wstring(code) + L")");
                                                                  });
                        }).detach();
        }

        void SignOut()
        {
            RunAccountAction(L"Signing out…", L"Signed out",
                             [](Osmium::Core::AccountService& account)
                             {
                                 return account.LogoutRemote();
                             });
            accountStatus_.Text(L"Not signed in");
        }

        template<typename Operation>
        void RunAccountAction(std::wstring const& progress, std::wstring const& success, Operation&& operation)
        {
            try
            {
                InitializeAccount();
            }
            catch (winrt::hresult_error const& error)
            {
                accountSecurityStatus_.Text(error.message());
                return;
            }
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountSecurityStatus_.Text(progress);
            std::thread([weak = get_weak(), dispatcher, success, operation = std::forward<Operation>(operation)]() mutable
                        {
                            bool ok = false;
                            int code = Osmium::Core::OsmiumErrorCode::NetworkError;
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
                                                                          app->accountSecurityStatus_.Text(ok ? success :
                                                                                                           AccountError(code, L"Request failed with code "));
                                                                          if (ok)
                                                                          {
                                                                              app->accountSecurityStatus_.Text(success + L" · email " +
                                                                                                               (app->account_->HasEmail() ? L"set" : L"missing") + L" · password " +
                                                                                                               (app->account_->HasPassword() ? L"set" : L"missing") + L" · 2FA " +
                                                                                                               (app->account_->TwoFaEnabled() ? L"enabled" : L"disabled") + L" · recovery " +
                                                                                                               (app->account_->RecoveryEmail().empty() ? L"not set" : L"set"));
                                                                          }
                                                                      }
                                                                  });
                        }).detach();
        }

        void StartTwoFaSetup()
        {
            try
            {
                InitializeAccount();
            }
            catch (winrt::hresult_error const& error)
            {
                accountSecurityStatus_.Text(error.message()); return;
            }
            const auto password = std::wstring(twoFaPassword_.Password());
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountSecurityStatus_.Text(L"Starting two-factor setup…");
            std::thread([weak = get_weak(), dispatcher, password]
                        {
                            bool ok{};
                            int code{ Osmium::Core::OsmiumErrorCode::NetworkError };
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
                                                                          app->twoFaSetupInfo_.Text(ok ? L"Secret: " + secret + L"\n" + uri : L"2FA setup failed with code " + std::to_wstring(code));
                                                                          app->accountSecurityStatus_.Text(ok ? L"Scan the authenticator URI and enter its current code." : L"Two-factor setup failed.");
                                                                      }
                                                                  });
                        }).detach();
        }

        void ConfirmTwoFaSetup()
        {
            const auto token = twoFaSetupToken_;
            const auto code = std::wstring(twoFaSetupCode_.Text());
            if (token.empty())
            {
                accountSecurityStatus_.Text(L"Start 2FA setup first."); return;
            }
            RunAccountAction(L"Confirming two-factor authentication…", L"Two-factor authentication enabled",
                             [token, code](Osmium::Core::AccountService& account)
                             {
                                 return account.ConfirmTwoFaSetup(token, code);
                             });
        }

        void RemoveTwoFa()
        {
            const auto password = std::wstring(twoFaPassword_.Password());
            RunAccountAction(L"Removing two-factor authentication…", L"Two-factor authentication removed",
                             [password](Osmium::Core::AccountService& account)
                             {
                                 return account.RemoveTwoFa(password);
                             });
        }

        void SendLoginKeyCreationCode()
        {
            const auto email = std::wstring(loginKeyConfirmEmail_.Text());
            RunAccountAction(L"Sending login-key code…", L"Login-key verification code sent",
                             [email](Osmium::Core::AccountService& account)
                             {
                                 return account.StartCreateLoginKeySendCode(email);
                             });
        }

        void RefreshLoginKeys()
        {
            try
            {
                InitializeAccount();
            }
            catch (...)
            {
                accountSecurityStatus_.Text(L"Could not initialize the account service."); return;
            }
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            std::thread([weak = get_weak(), dispatcher]
                        {
                            int code{ Osmium::Core::OsmiumErrorCode::NetworkError };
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
                                                                          app->loginKeys_.Items().Clear();
                                                                          for (auto const& [id, name] : keys)
                                                                          {
                                                                              winrt::Microsoft::UI::Xaml::Controls::ListViewItem item;
                                                                              item.Content(winrt::box_value(name));
                                                                              item.Tag(winrt::box_value(id));
                                                                              app->loginKeys_.Items().Append(item);
                                                                          }
                                                                          if (keys.empty() && code != Osmium::Core::OsmiumErrorCode::Ok)
                                                                              app->accountSecurityStatus_.Text(L"Could not load login keys (" + std::to_wstring(code) + L")");
                                                                      }
                                                                  });
                        }).detach();
        }

        void CreateLoginKey()
        {
            const auto code = std::wstring(loginKeyCreateCode_.Text());
            const auto name = std::wstring(loginKeyCreateName_.Text());
            try
            {
                InitializeAccount();
            }
            catch (...)
            {
                accountSecurityStatus_.Text(L"Could not initialize the account service."); return;
            }
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountSecurityStatus_.Text(L"Creating login key…");
            std::thread([weak = get_weak(), dispatcher, code, name]
                        {
                            bool ok{};
                            int error{ Osmium::Core::OsmiumErrorCode::NetworkError };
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
                                                                          app->newLoginKeyValue_.Text(ok ? L"Copy this key now: " + key : L"Login-key creation failed with code " + std::to_wstring(error));
                                                                          app->accountSecurityStatus_.Text(ok ? L"Login key created." : L"Login-key creation failed.");
                                                                          if (ok) app->RefreshLoginKeys();
                                                                      }
                                                                  });
                        }).detach();
        }

        void DeleteLoginKey()
        {
            auto item = loginKeys_.SelectedItem().try_as<winrt::Microsoft::UI::Xaml::Controls::ListViewItem>();
            if (!item) return;
            const auto id = std::wstring(winrt::unbox_value<winrt::hstring>(item.Tag()));
            try
            {
                InitializeAccount();
            }
            catch (...)
            {
                accountSecurityStatus_.Text(L"Could not initialize the account service."); return;
            }
            const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            accountSecurityStatus_.Text(L"Deleting login key…");
            std::thread([weak = get_weak(), dispatcher, id]
                        {
                            bool ok{};
                            int code{ Osmium::Core::OsmiumErrorCode::NetworkError };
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
                                                                          app->accountSecurityStatus_.Text(ok ? L"Login key deleted" : L"Login-key deletion failed (" + std::to_wstring(code) + L")");
                                                                          if (ok) app->RefreshLoginKeys();
                                                                      }
                                                                  });
                        }).detach();
        }

        void RefreshNativeAccountStatus()
        {
            RunAccountAction(L"Loading account profile…", L"Account profile refreshed",
                             [](Osmium::Core::AccountService& account)
                             {
                                 return account.RefreshAccountStatus();
                             });
        }

        void SendEmailChangeCode()
        {
            const std::wstring password(currentAccountPassword_.Password());
            const std::wstring newEmail(newAccountEmail_.Text());
            RunAccountAction(L"Sending email verification code…", L"Email verification code sent",
                             [password, newEmail](Osmium::Core::AccountService& account)
                             {
                                 return account.SendEmailChangeCode(password, account.Email(), newEmail);
                             });
        }

        void ConfirmEmailChange()
        {
            const std::wstring password(currentAccountPassword_.Password());
            const std::wstring newEmail(newAccountEmail_.Text());
            const std::wstring code(emailChangeCode_.Text());
            RunAccountAction(L"Updating account email…", L"Account email updated",
                             [password, newEmail, code](Osmium::Core::AccountService& account)
                             {
                                 return account.ConfirmEmailChange(password, newEmail, code);
                             });
        }

        void SendPasswordSetupCode()
        {
            const std::wstring email(passwordConfirmEmail_.Text());
            RunAccountAction(L"Sending password setup code…", L"Password setup code sent",
                             [email](Osmium::Core::AccountService& account)
                             {
                                 return account.SendSetPasswordCode(email);
                             });
        }

        void ConfirmPasswordSetup()
        {
            const std::wstring code(passwordSetCode_.Text());
            const std::wstring password(newAccountPassword_.Password());
            RunAccountAction(L"Setting account password…", L"Account password set",
                             [code, password](Osmium::Core::AccountService& account)
                             {
                                 return account.ConfirmSetPassword(code, password);
                             });
        }

        void SendRecoveryEmailCode()
        {
            const std::wstring password(currentAccountPassword_.Password());
            const std::wstring email(recoveryEmail_.Text());
            RunAccountAction(L"Sending recovery email code…", L"Recovery email code sent",
                             [password, email](Osmium::Core::AccountService& account)
                             {
                                 return account.SendRecoveryEmailCode(password, account.Email(), email);
                             });
        }

        void ConfirmRecoveryEmail()
        {
            const std::wstring password(currentAccountPassword_.Password());
            const std::wstring email(recoveryEmail_.Text());
            const std::wstring code(recoveryEmailCode_.Text());
            RunAccountAction(L"Saving recovery email…", L"Recovery email saved",
                             [password, email, code](Osmium::Core::AccountService& account)
                             {
                                 return account.ConfirmRecoveryEmail(password, email, code);
                             });
        }

        void RemoveRecoveryEmail()
        {
            const std::wstring password(currentAccountPassword_.Password());
            const std::wstring code(recoveryEmailCode_.Text());
            RunAccountAction(L"Removing recovery email…", L"Recovery email removed",
                             [password, code](Osmium::Core::AccountService& account)
                             {
                                 return account.RemoveRecoveryEmail(password, code);
                             });
        }

        void SendAccountLockCode()
        {
            const std::wstring email(confirmEmail_.Text());
            RunAccountAction(L"Sending account lock code…", L"Account lock code sent",
                             [email](Osmium::Core::AccountService& account)
                             {
                                 return account.SendLockCode(email);
                             });
        }

        void LockAccount()
        {
            const std::wstring code(accountLockCode_.Text());
            RunAccountAction(L"Locking account…", L"Account locked",
                             [code](Osmium::Core::AccountService& account)
                             {
                                 return account.ConfirmLock(code);
                             });
        }

        void UnlockAccount()
        {
            const std::wstring code(accountLockCode_.Text());
            RunAccountAction(L"Unlocking account…", L"Account unlocked",
                             [code](Osmium::Core::AccountService& account)
                             {
                                 return account.ConfirmUnlock(code, L"primary");
                             });
        }

        Osmium::Core::ShellCredentialStore CredentialStore() const
        {
            PWSTR localAppData = nullptr;
            winrt::check_hresult(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &localAppData));
            const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> folder(localAppData, CoTaskMemFree);
            return Osmium::Core::ShellCredentialStore(folder.get());
        }

        void RefreshShellCredentialList()
        {
            try
            {
                const auto store = CredentialStore();
                std::wstring list = L"Saved device IDs";
                for (const auto& id : store.ListDevices()) list += L"\n" + id;
                storedCredentials_.Text(list);
            }
            catch (std::exception const& error)
            {
                storedCredentials_.Text(winrt::to_hstring(error.what()));
            }
        }

        winrt::fire_and_forget ChoosePrivacyWallpaper()
        {
            auto self = get_strong();
            try
            {
                auto picker = winrt::Microsoft::Windows::Storage::Pickers::FileOpenPicker::CreateForWindowId(
                    self->window_.AppWindow().Id());
                picker.FileTypeFilter().Append(L".jpg");
                picker.FileTypeFilter().Append(L".jpeg");
                picker.FileTypeFilter().Append(L".png");
                picker.FileTypeFilter().Append(L".bmp");
                const auto file = co_await picker.PickSingleFileAsync();
                if (!file) co_return;
                const auto jpeg = Osmium::Core::WindowsWallpaper::ReadPrivacyWallpaper(
                    std::filesystem::path(file.Path().c_str()));
                if (jpeg.empty())
                {
                    self->overviewViewModel_.Status(L"The selected privacy wallpaper could not be decoded.");
                    co_return;
                }
                const Osmium::Core::SettingsService settings(Osmium::Core::ExecutableDirectory());
                const auto path = settings.DataDirectory() / std::wstring(Osmium::Core::WindowsWallpaper::PrivacyWallpaperFileName);
                Osmium::Core::DpapiStorage::WriteBytesAtomic(path, std::as_bytes(std::span(jpeg)));
                Osmium::Core::ServiceAutoStart::SyncProfileFileToService(path, L"privacy-wallpaper.jpg");
                self->settingsModel_.HostUsePrivacyWallpaper = true;
                settings.SaveSettings(self->settingsModel_);
                self->hostUsePrivacyWallpaper_.IsChecked(true);
                if (self->remoteSessions_) self->remoteSessions_->UpdateProfile(settings.ReadLocalProfile());
                self->overviewViewModel_.Status(L"Privacy wallpaper saved.");
            }
            catch (winrt::hresult_error const& error)
            {
                self->overviewViewModel_.Status(error.message());
            }
            catch (std::exception const& error)
            {
                self->overviewViewModel_.Status(winrt::to_hstring(error.what()));
            }
        }

        void ResetPrivacyWallpaper()
        {
            try
            {
                const Osmium::Core::SettingsService settings(Osmium::Core::ExecutableDirectory());
                const auto path = settings.DataDirectory() / std::wstring(Osmium::Core::WindowsWallpaper::PrivacyWallpaperFileName);
                std::error_code ignored;
                std::filesystem::remove(path, ignored);
                if (Osmium::Core::IsServiceAutoStartEnabled())
                {
                    const auto servicePath = Osmium::Core::GetServiceProfileDirectory() /
                        std::wstring(Osmium::Core::WindowsWallpaper::PrivacyWallpaperFileName);
                    std::filesystem::remove(servicePath, ignored);
                }
                settingsModel_.HostUsePrivacyWallpaper = false;
                settings.SaveSettings(settingsModel_);
                hostUsePrivacyWallpaper_.IsChecked(false);
                if (remoteSessions_) remoteSessions_->UpdateProfile(settings.ReadLocalProfile());
                overviewViewModel_.Status(L"Privacy wallpaper reset.");
            }
            catch (std::exception const& error)
            {
                overviewViewModel_.Status(winrt::to_hstring(error.what()));
            }
        }

        void ShowCachedWallpaper()
        {
            try
            {
                EnsureWallpaperStore();
                const auto path = wallpapers_->GetWallpaperPath(wallpaperDeviceId_.Text().c_str());
                wallpaperPath_.Text(path.empty() ? L"No cached wallpaper." : path.native());
            }
            catch (std::exception const& error)
            {
                wallpaperPath_.Text(winrt::to_hstring(error.what()));
            }
        }

        void DeleteCachedWallpaper()
        {
            try
            {
                EnsureWallpaperStore();
                wallpapers_->RemoveWallpaper(wallpaperDeviceId_.Text().c_str());
                ShowCachedWallpaper();
            }
            catch (std::exception const& error)
            {
                wallpaperPath_.Text(winrt::to_hstring(error.what()));
            }
        }

        void EnsureWallpaperStore()
        {
            if (wallpapers_) return;
            const Osmium::Core::SettingsService settings(Osmium::Core::ExecutableDirectory());
            wallpapers_ = std::make_unique<Osmium::Core::DeviceWallpaperStore>(settings.DataDirectory(), logging_.get());
        }

        void ClearLogs()
        {
            try
            {
                const Osmium::Core::SettingsService settings(Osmium::Core::ExecutableDirectory());
                if (!logging_) logging_ = std::make_unique<Osmium::Core::LoggingService>(settings.DataDirectory());
                const auto result = logging_->ClearLogs();
                logStatus_.Text(L"Removed " + std::to_wstring(result.first) + L" files · " +
                                std::to_wstring(result.second / 1024) + L" KB freed");
            }
            catch (std::exception const& error)
            {
                logStatus_.Text(winrt::to_hstring(error.what()));
            }
        }

        void SaveShellCredential()
        {
            try
            {
                const auto store = CredentialStore();
                const auto id = Osmium::Core::ShellCredentialStore::DeviceId(credentialDeviceId_.Text().c_str());
                const Osmium::Core::ShellCredential value{
                    credentialUsername_.Text().c_str(), credentialSecret_.Password().c_str(),
                    credentialPrivateKey_.Text().c_str(), credentialHostKey_.Text().c_str() };
                const auto encrypted = store.Encrypt(id, passphrase_.Password().c_str(), value);
                store.Write(id, encrypted);
                passphrase_.Password(L"");
                credentialSecret_.Password(L"");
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

        void LoadShellCredential()
        {
            try
            {
                const auto id = Osmium::Core::ShellCredentialStore::DeviceId(credentialDeviceId_.Text().c_str());
                const auto store = CredentialStore();
                const auto envelope = store.Read(id);
                if (envelope.empty()) throw std::runtime_error("No shell credential is saved for this device.");
                const auto value = store.Decrypt(id, passphrase_.Password().c_str(), envelope);
                credentialUsername_.Text(value.username);
                credentialSecret_.Password(value.secret);
                credentialPrivateKey_.Text(value.privateKey);
                credentialHostKey_.Text(value.hostKey);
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

        void WakeDevice()
        {
            try
            {
                const auto result = Osmium::Core::SendMagicPackets(wakeMac_.Text(), wakeBroadcast_.Text());
                if (result.macsCount == 0)
                {
                    wakeResult_.Text(L"Enter a valid unicast MAC address.");
                    return;
                }
                wakeResult_.Text(L"Sent " + std::to_wstring(result.packetsSent) + L" magic packets.");
            }
            catch (winrt::hresult_error const& error)
            {
                wakeResult_.Text(error.message());
            }
        }

        void OnSettingsOpened()
        {
            RefreshShellCredentialList();
            wallpaperDeviceId_.Text(deviceId_);
            if (logging_)
            {
                const auto stats = logging_->StorageStats();
                logStatus_.Text(std::to_wstring(stats.first) + L" files · " +
                    std::to_wstring(stats.second / 1024) + L" KB");
            }
        }

        void SavePreferences()
        {
            try
            {
                const winrt::hstring language = language_.SelectedIndex() == 1 ? L"zh-CN" : L"en-US";
                const winrt::hstring theme = theme_.SelectedIndex() == 1 ? L"Dark" :
                    theme_.SelectedIndex() == 2 ? L"System" : L"Light";
                const Osmium::Core::SettingsService settings(Osmium::Core::ExecutableDirectory());
                settings.SavePreferences(language, theme);
                settingsModel_ = settings.ReadSettings();
                settingsModel_.Language = std::wstring(language);
                Osmium::Core::LocalizationService::ApplyLanguage(settingsModel_.Language);
                settingsModel_.UiTheme = theme_.SelectedIndex() == 1 ? Osmium::Core::AppThemePreference::Dark :
                    theme_.SelectedIndex() == 2 ? Osmium::Core::AppThemePreference::System : Osmium::Core::AppThemePreference::Light;
                settingsModel_.ConnectionMode = static_cast<Osmium::Core::RemoteConnectionMode>(std::clamp(connectionMode_.SelectedIndex(), 0, 3));
                settingsModel_.CloseToTray = closeToTray_.IsChecked().Value();
                settingsModel_.HideToTrayOnMinimize = hideToTrayOnMinimize_.IsChecked().Value();
                settingsModel_.AllowRemoteControl = allowRemoteControl_.IsChecked().Value();
                settingsModel_.RequireApprovalDialog = requireApproval_.IsChecked().Value();
                settingsModel_.EnableEncryption = enableEncryption_.IsChecked().Value();
                settingsModel_.HostAllowRemotePower = hostAllowRemotePower_.IsChecked().Value();
                settingsModel_.HostAllowQuickLaunch = hostAllowQuickLaunch_.IsChecked().Value();
                settingsModel_.HostAllowFileTransfer = hostAllowFileTransfer_.IsChecked().Value();
                settingsModel_.HostAllowVirtualKeyboard = hostAllowVirtualKeyboard_.IsChecked().Value();
                settingsModel_.HostUsePrivacyWallpaper = hostUsePrivacyWallpaper_.IsChecked().Value();
                settingsModel_.EnableSharedClipboard = enableSharedClipboard_.IsChecked().Value();
                settingsModel_.SharedClipboardSyncImages = sharedClipboardImages_.IsChecked().Value();
                settingsModel_.HostAllowPrivacyScreen = hostAllowPrivacyScreen_.IsChecked().Value();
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
                settingsModel_.HostMaxWidth = std::clamp(readNumber(hostMaxWidth_.Text(), settingsModel_.HostMaxWidth), 0, 8192);
                settingsModel_.HostMaxHeight = std::clamp(readNumber(hostMaxHeight_.Text(), settingsModel_.HostMaxHeight), 0, 4320);
                settingsModel_.HostMaxFps = std::clamp(readNumber(hostMaxFps_.Text(), settingsModel_.HostMaxFps), 10, 460);
                settingsModel_.HostMaxBitrateKbps = std::clamp(readNumber(hostMaxBitrate_.Text(), settingsModel_.HostMaxBitrateKbps), 1000, 500000);
                settings.SaveSettings(settingsModel_);
                if (remotePower_) remotePower_->UpdateSettings(settingsModel_);
                const winrt::hstring policy = refreshPolicy_.SelectedIndex() == 0 ? L"ManualOnly" :
                    refreshPolicy_.SelectedIndex() == 2 ? L"OnAppStartup" : L"AfterEachSession";
                settings.SaveAccessCodeSettings(fixedAccessCode_.Text(), useFixedAccessCode_.IsChecked().Value(), policy);
                Osmium::Core::StartupService::SetAutoStartEnabled(autoStart_.IsChecked().Value());
                if (remoteSessions_) remoteSessions_->UpdateProfile(settings.ReadLocalProfile());
                if (remoteSessions_) remoteSessions_->UpdateSettings(settingsModel_);
                if (signaling_)
                {
                    const auto profile = settings.ReadLocalProfile();
                    const auto power = Osmium::Core::CollectLocalPowerProfile(profile.hostAllowRemotePower);
                    signaling_->UpdateStatus(profile.allowRemoteControl, power.allowRemotePower, profile.hostAllowQuickLaunch,
                                             profile.deviceName, power.macAddresses, power.broadcastAddresses, power.wolReady);
                }
                if (serviceAutoStart_.IsChecked().Value() != Osmium::Core::IsServiceAutoStartEnabled())
                    RequestServiceAutoStart(serviceAutoStart_.IsChecked().Value(), settings);
                panel_.RequestedTheme(theme == L"Dark" ? winrt::Microsoft::UI::Xaml::ElementTheme::Dark :
                                      theme == L"Light" ? winrt::Microsoft::UI::Xaml::ElementTheme::Light : winrt::Microsoft::UI::Xaml::ElementTheme::Default);
                window_.NavigateTo(L"Overview");
                overviewViewModel_.Status(L"Settings saved");
            }
            catch (winrt::hresult_error const& error)
            {
                ShowErrorDialog(error.message());
            }
        }

        void CopyDeviceId()
        {
            if (!Osmium::Core::ClipboardService::WriteText(deviceId_))
                ShowErrorDialog(L"Could not write the device ID to the clipboard.");
        }

        void RegenerateAccessCode()
        {
            try
            {
                const Osmium::Core::SettingsService settings(Osmium::Core::ExecutableDirectory());
                settings.RegenerateTemporaryAccessCode();
                Refresh();
            }
            catch (winrt::hresult_error const& error)
            {
                ShowErrorDialog(error.message());
            }
        }

        void SaveDeviceName()
        {
            try
            {
                const Osmium::Core::SettingsService settings(Osmium::Core::ExecutableDirectory());
                settings.SaveDeviceName(overviewViewModel_.DeviceName());
                Refresh();
            }
            catch (winrt::hresult_error const& error)
            {
                ShowErrorDialog(error.message());
            }
        }

        void Refresh()
        {
            overviewViewModel_.HasDeviceId(false);
            deviceId_.clear();
            try
            {
                const Osmium::Core::SettingsService settings(Osmium::Core::ExecutableDirectory());
                if (!identityInitialized_)
                {
                    settings.EnsureIdentity();
                    identityInitialized_ = true;
                }
                if (!logging_) logging_ = std::make_unique<Osmium::Core::LoggingService>(settings.DataDirectory());
                const auto profile = settings.ReadLocalProfile();
                settingsModel_ = settings.ReadSettings();
                RefreshRecentSessions();
                Osmium::Core::LocalizationService::Initialize(settingsModel_.Language);
                InitializeAccount();
                RefreshOAuthProviders();
                StartLtokenRefresh();
                if (!signaling_)
                {
                    signaling_ = std::make_unique<Osmium::Core::SignalingClient>(*logging_);
                    const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
                    signaling_->SetMessageHandler([weak = get_weak(), dispatcher](
                        winrt::Windows::Data::Json::JsonObject const& message)
                        {
                            const auto type = message.GetNamedString(L"type", L"unknown");
                            if (auto app = weak.get()) app->HandleAnnouncementMessage(message);
                            if (auto app = weak.get()) app->HandleRemotePowerMessage(message);
                            if (auto app = weak.get()) app->HandleQuickLaunchMessage(message);
                            if (!dispatcher) return;
                            dispatcher.TryEnqueue([weak, type, message]
                                                  {
                                                      if (auto app = weak.get())
                                                      {
                                                          if (type == L"registered") app->accountStatus_.Text(L"Connected to signaling server");
                                                          else if (type == L"auth_updated") app->accountStatus_.Text(L"Account authentication updated");
                                                          else if (type == L"connect_challenge") app->accountStatus_.Text(L"Incoming remote connection challenge");
                                                          else if (type == L"connect_reject") app->accountStatus_.Text(L"Remote connection rejected");
                                                          else if (type == L"bridge_ready") app->accountStatus_.Text(L"Remote transport bridge ready");
                                                          else if (type == L"quick_launch_start_res")
                                                          {
                                                              const bool ok = message.GetNamedBoolean(L"ok", false);
                                                              const auto reason = message.GetNamedString(L"reason", L"");
                                                              app->quickLaunchStatus_.Text(ok ? L"Application launched on the selected device." :
                                                                                           reason.empty() ? L"Remote application launch failed." : reason);
                                                          }
                                                          else if (type == L"quick_launch_browse_res") app->HandleQuickLaunchBrowseResponse(message);
                                                          else if (type == L"quick_launch_validate_res") app->HandleQuickLaunchValidateResponse(message);
                                                      }
                                                  });
                        });
                    if (!engine_) engine_ = std::make_unique<Osmium::Core::Engine>(&LogNative);
                    remoteSessions_ = std::make_unique<Osmium::Core::RemoteSessionCoordinator>(
                        *engine_, *signaling_, *account_, settings, *logging_);
                    fileWorkspaceQueue_ = std::make_unique<Osmium::Core::FileWorkspaceQueue>(
                        [weak = get_weak()](Osmium::Core::FileJobInput const& input,
                                            std::function<void(std::int64_t)> const& progress,
                                            std::function<void(std::wstring)> const& destination, std::stop_token cancellation)
                        {
                            auto app = weak.get();
                            if (!app || !app->remoteSessions_) throw Osmium::Core::FileWorkspaceException("session");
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
                        }, std::clamp(settingsModel_.ParallelFileTransfers, 1, Osmium::Core::FileWorkspaceQueue::MaxParallelFiles));
                    const auto dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
                    remoteSessions_->SetClientWindowHandler([weak = get_weak(), dispatcher](std::wstring const& id)
                    {
                        return dispatcher && dispatcher.TryEnqueue([weak, id]
                        {
                            auto session = Osmium::Core::EmbeddedClientSession::Find(id);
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
                                            const auto preferences = Osmium::Core::SettingsService(Osmium::Core::ExecutableDirectory()).ReadSettings();
                                            owner->settingsModel_ = preferences;
                                            if (owner->remoteSessions_) owner->remoteSessions_->UpdateSettings(preferences);
                                        }
                                        catch (...) {}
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
                            if (auto app = weak.get(); app && app->activeConnectSessionId_ == id)
                            {
                                app->activeConnectSessionId_.clear();
                                app->remoteConnectViewModel_.IsConnecting(false);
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
                                                                                                       if (app->trayIcon_) app->trayIcon_->SetTooltip(L"Osmium · " + state);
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
                    remotePower_ = std::make_unique<Osmium::Core::RemotePowerService>(settingsModel_, *account_, *logging_,
                                                                                      [weak = get_weak()]
                                                                                      {
                                                                                          if (auto app = weak.get(); app && app->remoteSessions_) app->remoteSessions_->StopHostSessions();
                                                                                      });
                    signaling_->Start(settings, account_->CurrentLtoken());
                    FetchStartupAnnouncements();
                }
                else if (signaling_->IsConnected())
                {
                    const auto power = Osmium::Core::CollectLocalPowerProfile(profile.hostAllowRemotePower);
                    signaling_->UpdateStatus(profile.allowRemoteControl, power.allowRemotePower, profile.hostAllowQuickLaunch,
                                             profile.deviceName, power.macAddresses, power.broadcastAddresses, power.wolReady);
                }
                if (profile.theme == L"Dark") panel_.RequestedTheme(winrt::Microsoft::UI::Xaml::ElementTheme::Dark);
                else if (profile.theme == L"Light") panel_.RequestedTheme(winrt::Microsoft::UI::Xaml::ElementTheme::Light);
                else panel_.RequestedTheme(winrt::Microsoft::UI::Xaml::ElementTheme::Default);
                language_.SelectedIndex(profile.language == L"zh-CN" ? 1 : 0);
                theme_.SelectedIndex(profile.theme == L"Dark" ? 1 : profile.theme == L"System" ? 2 : 0);
                settingsModel_ = settings.ReadSettings();
                if (remotePower_) remotePower_->UpdateSettings(settingsModel_);
                if (remoteSessions_) remoteSessions_->UpdateSettings(settingsModel_);
                autoStart_.IsChecked(Osmium::Core::StartupService::IsAutoStartEnabled());
                serviceAutoStart_.IsChecked(Osmium::Core::IsServiceAutoStartEnabled());
                closeToTray_.IsChecked(settingsModel_.CloseToTray);
                hideToTrayOnMinimize_.IsChecked(settingsModel_.HideToTrayOnMinimize);
                connectionMode_.SelectedIndex(static_cast<int>(settingsModel_.ConnectionMode));
                allowRemoteControl_.IsChecked(settingsModel_.AllowRemoteControl);
                requireApproval_.IsChecked(settingsModel_.RequireApprovalDialog);
                enableEncryption_.IsChecked(settingsModel_.EnableEncryption);
                hostAllowRemotePower_.IsChecked(settingsModel_.HostAllowRemotePower);
                hostAllowQuickLaunch_.IsChecked(settingsModel_.HostAllowQuickLaunch);
                hostAllowFileTransfer_.IsChecked(settingsModel_.HostAllowFileTransfer);
                hostAllowVirtualKeyboard_.IsChecked(settingsModel_.HostAllowVirtualKeyboard);
                hostUsePrivacyWallpaper_.IsChecked(settingsModel_.HostUsePrivacyWallpaper);
                enableSharedClipboard_.IsChecked(settingsModel_.EnableSharedClipboard);
                sharedClipboardImages_.IsChecked(settingsModel_.SharedClipboardSyncImages);
                hostAllowPrivacyScreen_.IsChecked(settingsModel_.HostAllowPrivacyScreen);
                hostMaxWidth_.Text(std::to_wstring(settingsModel_.HostMaxWidth));
                hostMaxHeight_.Text(std::to_wstring(settingsModel_.HostMaxHeight));
                hostMaxFps_.Text(std::to_wstring(settingsModel_.HostMaxFps));
                hostMaxBitrate_.Text(std::to_wstring(settingsModel_.HostMaxBitrateKbps));
                fixedAccessCode_.Text(profile.fixedAccessCode);
                useFixedAccessCode_.IsChecked(profile.useFixedAccessCode);
                refreshPolicy_.SelectedIndex(profile.refreshPolicy == L"ManualOnly" ? 0 :
                                             profile.refreshPolicy == L"OnAppStartup" ? 2 : 1);
                std::wstring info(profile.deviceName);
                info += L"\nVersion " + Osmium::Core::AppVersionInfo::Current();
                info += L" · " + Osmium::Core::AppVersionInfo::BuildIdentifier();
                overviewViewModel_.DeviceName(profile.deviceName);
                if (!profile.deviceId.empty())
                {
                    deviceId_ = profile.deviceId;
                    info += profile.language == L"zh-CN" ? L"\n设备 ID  " : L"\nDevice ID  ";
                    info += profile.deviceId.c_str();
                    overviewViewModel_.HasDeviceId(true);
                }
                overviewViewModel_.AccessCode(profile.temporaryAccessCode);
                accountEmail_.Text(account_->Email());
                accountUsername_.Text(account_->Username());
                accountStatus_.Text(account_->IsLoggedIn()
                                    ? L"Signed in as " + (account_->Username().empty() ? account_->Email() : account_->Username())
                                    : L"Not signed in");
                overviewViewModel_.ProfileText(winrt::hstring(info));
            }
            catch (winrt::hresult_error const& error)
            {
                overviewViewModel_.ProfileText(L"Could not read the local profile. " + error.message());
            }
            catch (std::filesystem::filesystem_error const&)
            {
                overviewViewModel_.ProfileText(L"Could not read the local profile.");
            }

            try
            {
                if (!engine_) engine_ = std::make_unique<Osmium::Core::Engine>(&LogNative);
                overviewViewModel_.Status(engine_->DeviceSummary());
                systemServiceStatus_.Text(engine_->IsSystemServiceRunning()
                                          ? L"Windows service is installed and running" : L"Windows service is not running");
            }
            catch (winrt::hresult_error const& error)
            {
                overviewViewModel_.Status(L"Could not read local devices. " + error.message());
            }
        }

        void StartLtokenRefresh()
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
                                                                          self->accountStatus_.Text(refreshed ? L"Account session restored" : L"Sign in again to restore the account session");
                                                                      }
                                                                  });
                        }).detach();
        }

        std::unique_ptr<Osmium::Core::Engine> engine_;
        std::unique_ptr<Osmium::Core::AccountService> account_;
        std::unique_ptr<Osmium::UI::Xaml::View::Windows::AccountChallengePresenter> captchaPresenter_;
        std::unique_ptr<Osmium::Core::SignalingClient> signaling_;
        std::unique_ptr<Osmium::Core::RemoteSessionCoordinator> remoteSessions_;
        winrt::Osmium::UI::Xaml::View::Windows::RemoteSessionWindow remoteSessionWindow_{nullptr};
        std::unique_ptr<Osmium::Core::FileWorkspaceQueue> fileWorkspaceQueue_;
        winrt::Microsoft::UI::Xaml::Controls::TextBlock accountSecurityStatus_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock systemServiceStatus_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox newAccountEmail_{ nullptr };
        winrt::Osmium::UI::Xaml::Control::TogglePasswordBox currentAccountPassword_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox emailChangeCode_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox passwordConfirmEmail_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox passwordSetCode_{ nullptr };
        winrt::Osmium::UI::Xaml::Control::TogglePasswordBox newAccountPassword_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox recoveryEmail_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox recoveryEmailCode_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox accountLockCode_{ nullptr };
        std::unique_ptr<Osmium::Core::LoggingService> logging_;
        std::unique_ptr<Osmium::Core::DeviceWallpaperStore> wallpapers_;
        std::unique_ptr<Osmium::Core::RemotePowerService> remotePower_;
        std::unique_ptr<Osmium::Core::TaskbarFlashController> taskbarFlash_;
        std::vector<std::unique_ptr<Osmium::UI::Shell::TrimmedToolTipController>> trimmedToolTips_;
        std::unique_ptr<Osmium::UI::Shell::TrayIconController> trayIcon_;
        std::deque<Osmium::Core::ServerAnnouncement> pendingAnnouncements_;
        std::set<std::wstring, std::less<>> queuedAnnouncementIds_;
        winrt::Osmium::UI::Xaml::View::Windows::MainWindow window_{ nullptr };
        winrt::Microsoft::UI::Xaml::FrameworkElement panel_{ nullptr };
        winrt::Osmium::ViewModels::RemoteHomeViewModel overviewViewModel_{nullptr};
        winrt::Osmium::ViewModels::PortMappingViewModel portMappingViewModel_{nullptr};
        winrt::Osmium::ViewModels::RemoteConnectViewModel remoteConnectViewModel_{nullptr};
        std::jthread connectWorker_;
        std::wstring activeConnectSessionId_;
        bool connectCancelRequested_{};

        winrt::Microsoft::UI::Xaml::Controls::TextBox accountEmail_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox recoveryChannel_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox confirmEmail_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox recoveryCode_{ nullptr };
        winrt::Osmium::UI::Xaml::Control::TogglePasswordBox newPassword_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock recoveryTokenStatus_{ nullptr };
        winrt::Osmium::UI::Xaml::Control::TogglePasswordBox accountPassword_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox registrationUsername_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox registrationCode_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox loginKey_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox twoFaCode_{ nullptr };
        winrt::Osmium::UI::Xaml::Control::TogglePasswordBox twoFaPassword_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox twoFaSetupCode_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock twoFaSetupInfo_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox loginKeyConfirmEmail_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox loginKeyCreateCode_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox loginKeyCreateName_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock newLoginKeyValue_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ListView loginKeys_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock accountStatus_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock qrStatus_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Image qrImage_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox accountUsername_{ nullptr };
        std::vector<winrt::Microsoft::UI::Xaml::Controls::Button> oauthButtons_;
        winrt::Microsoft::UI::Xaml::Controls::TextBox quickLaunchAppDeviceId_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox quickLaunchAppName_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox quickLaunchAppPath_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ListView accountQuickLaunchApps_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock accountQuickLaunchStatus_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ListView blacklist_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock blacklistStatus_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ListView loginHistory_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ListView remoteHistory_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock accountHistoryStatus_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox touchLayoutMode_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox touchLayoutSearch_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ListView touchLayouts_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock touchLayoutStatus_{ nullptr };
        std::optional<std::wstring> touchLayoutCursor_, touchLayoutNext_;
        std::vector<std::optional<std::wstring>> touchLayoutHistory_;
        struct ActiveQuickLaunchProcess final
        {
            HANDLE Process{};
            std::wstring RequesterDeviceId;
        };
        std::mutex quickLaunchProcessMutex_;
        std::unordered_map<std::wstring, ActiveQuickLaunchProcess> quickLaunchProcesses_;
        winrt::hstring selectedAccountDevice_;
        std::wstring pendingQuickLaunchBrowseRequestId_;
        std::wstring pendingQuickLaunchValidateRequestId_;
        std::wstring twoFaToken_;
        std::wstring twoFaSetupToken_;
        std::wstring recoveryToken_;
        std::wstring qrId_;
        std::wstring qrPollSecret_;
        std::jthread qrWorker_;

        winrt::Microsoft::UI::Xaml::Controls::ComboBox language_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox theme_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox connectionMode_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox allowRemoteControl_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox closeToTray_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox hideToTrayOnMinimize_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox autoStart_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox serviceAutoStart_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox requireApproval_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox enableEncryption_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox hostAllowRemotePower_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox hostAllowQuickLaunch_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox hostAllowFileTransfer_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox hostAllowVirtualKeyboard_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox hostUsePrivacyWallpaper_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox enableSharedClipboard_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox sharedClipboardImages_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox hostAllowPrivacyScreen_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox hostMaxWidth_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox hostMaxHeight_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox hostMaxFps_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox hostMaxBitrate_{ nullptr };
        Osmium::Core::OsmiumSettings settingsModel_;
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer clipboardSyncTimer_{ nullptr };
        std::uint32_t lastClipboardSequence_{};
        std::uint32_t lastClipboardConfigSequence_{};
        winrt::Microsoft::UI::Xaml::Controls::ComboBox oauthProvider_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox fixedAccessCode_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox useFixedAccessCode_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox refreshPolicy_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox credentialDeviceId_{ nullptr };
        winrt::Osmium::UI::Xaml::Control::TogglePasswordBox passphrase_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox credentialUsername_{ nullptr };
        winrt::Osmium::UI::Xaml::Control::TogglePasswordBox credentialSecret_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox credentialPrivateKey_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox credentialHostKey_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock storedCredentials_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox wallpaperDeviceId_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock wallpaperPath_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock logStatus_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox wakeMac_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox wakeBroadcast_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock wakeResult_{ nullptr };
        winrt::hstring deviceId_;
        winrt::Microsoft::UI::Xaml::Controls::TextBlock profile_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock status_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox quickLaunchPath_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ListView quickLaunchItems_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock quickLaunchStatus_{ nullptr };

        winrt::Microsoft::UI::Xaml::Controls::TextBox workspaceRemotePath_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ListView workspaceEntries_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox workspaceNewFolder_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox workspaceUploadPath_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock workspaceStatus_{ nullptr };
        std::unordered_map<std::wstring, std::pair<bool, std::int64_t>> workspaceEntryTypes_;
        winrt::Microsoft::UI::Xaml::Controls::ListView fileTransferQueue_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock fileTransferQueueStatus_{ nullptr };
        std::vector<std::jthread> portMappingWorkers_;

        std::vector<std::pair<winrt::guid, winrt::Osmium::UI::Xaml::View::Windows::ShellAssistanceWindow>> shellWindows_;

        winrt::Microsoft::UI::Xaml::Controls::TextBlock updateStatus_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton updateInstallerLink_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton updatePortableLink_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ContentDialog announcementDialog_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock announcementText_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ContentDialog approvalDialog_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock approvalText_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ContentDialog portMappingApprovalDialog_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock portMappingApprovalText_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ContentDialog errorDialog_{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock errorText_{ nullptr };
        bool identityInitialized_{};
        bool ltokenRefreshStarted_{};
        bool oauthLookupStarted_{};
        bool announcementDialogActive_{};
        bool checkingForUpdates_{};
        bool exiting_{};
    };

    App* App::active_ = nullptr;
}

namespace Osmium::App
{
    void Start()
    {
        winrt::make<App>();
    }
}
