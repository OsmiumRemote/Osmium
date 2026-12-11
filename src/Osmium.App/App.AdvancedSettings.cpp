module;

#include "XamlWorkaround.h"

module Osmium.App;

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import Osmium.Core.CloudRelayTransport;
import Osmium.Core.Engine;
import Osmium.Core.LocalizationService;
import Osmium.Core.OsmiumSettings;
import Osmium.Core.RemoteSessionCoordinator;
import Osmium.Core.SettingsService;

namespace winrt::Osmium::implementation
{
    void App::LoadAdvancedSettingsViewModel()
    {
        m_advancedSettingsInitialized = false;
        const auto& settings = m_settingsModel;
        m_settingsViewModel.AdvancedSettingsUnlocked(settings.AdvancedSettingsUnlocked);
        m_settingsViewModel.AdvStunProbeTimeoutMs(settings.AdvStunProbeTimeoutMs);
        m_settingsViewModel.AdvP2pPunchTimeoutMs(settings.AdvP2pPunchTimeoutMs);
        m_settingsViewModel.AdvP2pMaxAttempts(settings.AdvP2pMaxAttempts);
        m_settingsViewModel.AdvKcpModeIndex(std::clamp(settings.AdvKcpMode, 0, 1));
        m_settingsViewModel.AdvKcpIntervalMs(settings.AdvKcpIntervalMs);
        m_settingsViewModel.AdvKcpMinRtoMs(settings.AdvKcpMinRtoMs);
        m_settingsViewModel.AdvKcpWndSize(settings.AdvKcpWndSize);
        m_settingsViewModel.AdvRelayAutoUpgradeP2p(settings.AdvRelayAutoUpgradeP2p);
        m_settingsViewModel.AdvRelayUpgradeInitialDelaySec(settings.AdvRelayUpgradeInitialDelaySec);
        m_settingsViewModel.AdvRelayUpgradeIntervalSec(settings.AdvRelayUpgradeIntervalSec);
        m_settingsViewModel.AdvRelayMaxVideoQueueKb(settings.AdvRelayMaxVideoQueueKb);
        m_settingsViewModel.AdvRelaySendWindowMaxKb(settings.AdvRelaySendWindowMaxKb);
        m_settingsViewModel.AdvRelayConnectTimeoutMs(settings.AdvRelayConnectTimeoutMs);
        m_settingsViewModel.AdvRelaySilenceTimeoutMs(settings.AdvRelaySilenceTimeoutMs);
        m_settingsViewModel.AdvRelayMaxBitrateKbps(settings.AdvRelayMaxBitrateKbps);
        m_settingsViewModel.AdvSwapChainBufferCountIndex(std::clamp(settings.AdvSwapChainBufferCount, 2, 3) - 2);
        m_settingsViewModel.AdvPresentSyncModeIndex(std::clamp(settings.AdvPresentSyncMode, 0, 2));
        m_settingsViewModel.AdvSwDecodeThreads(settings.AdvSwDecodeThreads);
        m_settingsViewModel.AdvHostGpuZeroCopyEncode(settings.AdvHostGpuZeroCopyEncode);
        m_settingsViewModel.AdvHostFecModeIndex(std::clamp(settings.AdvHostFecMode, 0, 1));
        m_settingsViewModel.AdvHostCaptureModeIndex(std::clamp(settings.AdvHostCaptureMode, 0, 1));
        m_advancedSettingsInitialized = true;
    }

    bool App::CommitAdvancedSettings(::Osmium::Core::OsmiumSettings settings)
    {
        try
        {
            ::Osmium::Core::SettingsService(::Osmium::Core::ExecutableDirectory()).SaveSettings(settings);
        }
        catch (winrt::hresult_error const& error)
        {
            ShowErrorDialog(error.message());
            return false;
        }
        catch (std::exception const& error)
        {
            ShowErrorDialog(winrt::to_hstring(error.what()));
            return false;
        }

        m_settingsModel = std::move(settings);
        if (m_remoteSessions)
        {
            try
            {
                m_remoteSessions->UpdateAdvancedSettings(m_settingsModel);
            }
            catch (winrt::hresult_error const& error)
            {
                if (m_logging) m_logging->Warn(std::string("Could not apply advanced settings to active sessions: ") + winrt::to_string(error.message()));
            }
            catch (std::exception const& error)
            {
                if (m_logging) m_logging->Warn(std::string("Could not apply advanced settings to active sessions: ") + error.what());
            }
        }
        else
        {
            if (m_engine && !m_engine->ApplyAdvancedTuning(m_settingsModel) && m_logging)
                m_logging->Warn("Could not apply native advanced settings");
            ::Osmium::Core::CloudRelayTransport::ConfigureAdvancedTuning(
                m_settingsModel.EffectiveRelayMaxVideoQueueKb(),
                m_settingsModel.EffectiveRelaySendWindowMaxKb(),
                m_settingsModel.EffectiveRelaySilenceTimeoutMs());
        }
        return true;
    }

    void App::SaveAdvancedSettings()
    {
        if (!m_advancedSettingsInitialized || !m_settingsModel.AdvancedSettingsUnlocked || m_exiting) return;

        auto settings = m_settingsModel;
        settings.AdvStunProbeTimeoutMs = static_cast<int>(m_settingsViewModel.AdvStunProbeTimeoutMs());
        settings.AdvP2pPunchTimeoutMs = static_cast<int>(m_settingsViewModel.AdvP2pPunchTimeoutMs());
        settings.AdvP2pMaxAttempts = static_cast<int>(m_settingsViewModel.AdvP2pMaxAttempts());
        settings.AdvKcpMode = m_settingsViewModel.AdvKcpModeIndex();
        settings.AdvKcpIntervalMs = static_cast<int>(m_settingsViewModel.AdvKcpIntervalMs());
        settings.AdvKcpMinRtoMs = static_cast<int>(m_settingsViewModel.AdvKcpMinRtoMs());
        settings.AdvKcpWndSize = static_cast<int>(m_settingsViewModel.AdvKcpWndSize());
        settings.AdvRelayAutoUpgradeP2p = m_settingsViewModel.AdvRelayAutoUpgradeP2p();
        settings.AdvRelayUpgradeInitialDelaySec = static_cast<int>(m_settingsViewModel.AdvRelayUpgradeInitialDelaySec());
        settings.AdvRelayUpgradeIntervalSec = static_cast<int>(m_settingsViewModel.AdvRelayUpgradeIntervalSec());
        settings.AdvRelayMaxVideoQueueKb = static_cast<int>(m_settingsViewModel.AdvRelayMaxVideoQueueKb());
        settings.AdvRelaySendWindowMaxKb = static_cast<int>(m_settingsViewModel.AdvRelaySendWindowMaxKb());
        settings.AdvRelayConnectTimeoutMs = static_cast<int>(m_settingsViewModel.AdvRelayConnectTimeoutMs());
        settings.AdvRelaySilenceTimeoutMs = static_cast<int>(m_settingsViewModel.AdvRelaySilenceTimeoutMs());
        settings.AdvRelayMaxBitrateKbps = static_cast<int>(m_settingsViewModel.AdvRelayMaxBitrateKbps());
        settings.AdvSwapChainBufferCount = m_settingsViewModel.AdvSwapChainBufferCountIndex() + 2;
        settings.AdvPresentSyncMode = m_settingsViewModel.AdvPresentSyncModeIndex();
        settings.AdvSwDecodeThreads = static_cast<int>(m_settingsViewModel.AdvSwDecodeThreads());
        settings.AdvHostGpuZeroCopyEncode = m_settingsViewModel.AdvHostGpuZeroCopyEncode();
        settings.AdvHostFecMode = m_settingsViewModel.AdvHostFecModeIndex();
        settings.AdvHostCaptureMode = m_settingsViewModel.AdvHostCaptureModeIndex();

        if (!CommitAdvancedSettings(std::move(settings))) LoadAdvancedSettingsViewModel();
    }

    void App::ResetAdvancedSettings()
    {
        if (m_exiting || !m_settingsModel.AdvancedSettingsUnlocked) return;
        auto settings = m_settingsModel;
        settings.ResetAdvancedSettingsToDefaults();
        CommitAdvancedSettings(std::move(settings));
        LoadAdvancedSettingsViewModel();
    }

    winrt::fire_and_forget App::HandleAdvancedSettingsUnlockedChanged()
    {
        const auto lifetime = get_strong();
        if (!m_advancedSettingsInitialized || m_advancedSettingsToggleBusy || m_exiting) co_return;
        const bool requested = m_settingsViewModel.AdvancedSettingsUnlocked();
        if (requested == m_settingsModel.AdvancedSettingsUnlocked) co_return;

        if (!requested)
        {
            auto settings = m_settingsModel;
            settings.AdvancedSettingsUnlocked = false;
            settings.ResetAdvancedSettingsToDefaults();
            CommitAdvancedSettings(std::move(settings));
            LoadAdvancedSettingsViewModel();
            co_return;
        }

        m_advancedSettingsToggleBusy = true;
        m_settingsViewModel.AdvancedSettingsUnlocked(false);
        bool accepted{};
        try
        {
            accepted = co_await ShowAdvancedSettingsWarningAsync();
        }
        catch (winrt::hresult_error const& error)
        {
            if (m_logging) m_logging->Warn(std::string("Advanced settings warning failed: ") + winrt::to_string(error.message()));
        }
        catch (std::exception const& error)
        {
            if (m_logging) m_logging->Warn(std::string("Advanced settings warning failed: ") + error.what());
        }
        catch (...)
        {
            if (m_logging) m_logging->Warn("Advanced settings warning failed");
        }
        if (accepted && !m_exiting)
        {
            auto settings = m_settingsModel;
            settings.AdvancedSettingsUnlocked = true;
            CommitAdvancedSettings(std::move(settings));
        }
        LoadAdvancedSettingsViewModel();
        m_advancedSettingsToggleBusy = false;
    }

    winrt::Windows::Foundation::IAsyncOperation<bool> App::ShowAdvancedSettingsWarningAsync()
    {
        const auto lifetime = get_strong();
        const auto root = m_window.XamlRoot();
        if (!root) co_return false;

        using namespace winrt::Microsoft::UI::Xaml::Controls;
        ContentDialog dialog;
        dialog.XamlRoot(root);
        if (const auto content = m_window.Content().try_as<winrt::Microsoft::UI::Xaml::FrameworkElement>())
            dialog.RequestedTheme(content.ActualTheme());
        dialog.Title(box_value(hstring(::Osmium::Core::LocalizationService::GetString(L"Adv_WarnDialogTitle"))));
        dialog.Content(box_value(hstring{}));
        dialog.ContentTemplate(winrt::Microsoft::UI::Xaml::Application::Current().Resources().Lookup(
            box_value(hstring(L"AdvancedSettingsWarningTemplate"))).as<winrt::Microsoft::UI::Xaml::DataTemplate>());
        dialog.CloseButtonText(::Osmium::Core::LocalizationService::GetString(L"Dialog_Cancel"));
        dialog.DefaultButton(ContentDialogButton::Close);
        dialog.IsPrimaryButtonEnabled(false);

        int remainingSeconds = 3;
        const auto countdownText = [&remainingSeconds]
        {
            const std::array arguments{ std::to_wstring(remainingSeconds) };
            return hstring(::Osmium::Core::LocalizationService::Format(L"Adv_WarnConfirmCountdownFmt", arguments));
        };
        dialog.PrimaryButtonText(countdownText());

        const auto dispatcher = m_window.DispatcherQueue();
        if (!dispatcher) co_return false;
        auto timer = dispatcher.CreateTimer();
        timer.Interval(std::chrono::seconds(1));
        timer.IsRepeating(true);
        // ShowAsync keeps the coroutine frame alive; revoke the timer callback before return so it cannot outlive
        // remainingSeconds. 协程帧在对话框返回前保持有效，退出前撤销定时器回调以避免悬空引用。
        const auto tickToken = timer.Tick([dialog, &remainingSeconds](auto const& sender, auto const&)
        {
            if (remainingSeconds > 0) --remainingSeconds;
            if (remainingSeconds == 0)
            {
                sender.Stop();
                dialog.PrimaryButtonText(::Osmium::Core::LocalizationService::GetString(L"Adv_WarnConfirmReady"));
                dialog.IsPrimaryButtonEnabled(true);
                dialog.DefaultButton(ContentDialogButton::Primary);
                return;
            }
            const std::array arguments{ std::to_wstring(remainingSeconds) };
            dialog.PrimaryButtonText(::Osmium::Core::LocalizationService::Format(L"Adv_WarnConfirmCountdownFmt", arguments));
        });
        const auto closingToken = dialog.Closing([timer](auto const&, auto const&)
        {
            timer.Stop();
        });
        timer.Start();

        ContentDialogResult result{ ContentDialogResult::None };
        try
        {
            result = co_await dialog.ShowAsync();
        }
        catch (...)
        {
            timer.Stop();
            timer.Tick(tickToken);
            dialog.Closing(closingToken);
            throw;
        }
        timer.Stop();
        timer.Tick(tickToken);
        dialog.Closing(closingToken);
        co_return result == ContentDialogResult::Primary && remainingSeconds == 0;
    }
}
