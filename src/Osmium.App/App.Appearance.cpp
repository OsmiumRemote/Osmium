module;

#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/MainWindow.xaml.h"

module Osmium.App;

import std;
import winrt_base;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.Windows.AppLifecycle;
import winrt.WinUI3Package;
import winrt.Osmium.UI.Xaml.View.Windows;
import winrt.Osmium.UI.Shell;
import Osmium.Core.LocalizationService;
import Osmium.Core.OsmiumSettings;
import Osmium.Core.RemoteSessionCoordinator;
import Osmium.Core.SettingsService;
import Osmium.Helpers.ThemeHelper;
import Osmium.Helpers.WindowHelper;
import Osmium.UI.Xaml.Services.WindowThemeService;
import Osmium.UI.Xaml.View.Windows.AccountChallengePresenter;

namespace winrt::Osmium::implementation
{
    void App::RefreshLocalizedState()
    {
        using ::Osmium::Core::LocalizationService;
        // Compare the saved preference with the one applied before XAML loaded. Comparing resolved languages would
        // hide meaningful changes such as `auto` -> `zh-CN` when the current system language is already Chinese.
        // restart 提示比较偏好本身；即使当前显示语言相同，auto 与显式语言的后续行为也不同。
        m_settingsViewModel.LanguageRestartRequired(m_settingsModel.Language != m_languagePreferenceAtStartup);
        m_remoteConnectViewModel.DeviceDetailsButtonText(LocalizationService::GetString(L"Peer_DeviceDetails"));
        m_settingsViewModel.ShowSameAccountDevicesLabel(LocalizationService::GetString(L"Set_ShowSidebarDevices"));
        m_settingsViewModel.ShowLocalDeviceLabel(LocalizationService::GetString(L"Set_ShowLocalDevice"));
        RefreshConnectCooldown(true);
    }

    void App::SaveLanguagePreference()
    {
        if (!m_appearancePreferencesInitialized || m_exiting) return;
        const auto index = std::clamp(m_settingsViewModel.LanguageIndex(), 0, 2);
        const std::wstring language = index == 1 ? L"zh-CN" : index == 2 ? L"en-US" : L"auto";
        if (language == m_settingsModel.Language)
        {
            RefreshLocalizedState();
            return;
        }

        // Osmium is unpackaged: apply PrimaryLanguageOverride in wWinMain before XAML starts so x:Uid and
        // ResourceLoader share one qualifier. Persist a changed preference here and let a restart create
        // the consistently localized visual tree instead of mixing old and new controls in this process.
        // 非打包应用在重启后的 wWinMain 中设置语言，避免已创建控件和新控件显示不同语言。
        try
        {
            ::Osmium::Core::SettingsService(::Osmium::Core::ExecutableDirectory()).SaveLanguagePreference(winrt::hstring{ language });
        }
        catch (winrt::hresult_error const& error)
        {
            const auto currentIndex = m_settingsModel.Language == L"zh-CN" ? 1 : m_settingsModel.Language == L"en-US" ? 2 : 0;
            m_settingsViewModel.LanguageIndex(currentIndex);
            ShowErrorDialog(error.message());
            return;
        }
        catch (std::exception const& error)
        {
            const auto currentIndex = m_settingsModel.Language == L"zh-CN" ? 1 : m_settingsModel.Language == L"en-US" ? 2 : 0;
            m_settingsViewModel.LanguageIndex(currentIndex);
            ShowErrorDialog(winrt::to_hstring(error.what()));
            return;
        }

        m_settingsModel.Language = language;
        RefreshLocalizedState();
    }

    void App::SaveThemePreference()
    {
        if (!m_appearancePreferencesInitialized || m_exiting) return;
        const auto index = std::clamp(m_settingsViewModel.ThemeIndex(), 0, 2);
        const auto preference = index == 1 ? ::Osmium::Core::AppThemePreference::Dark :
            index == 2 ? ::Osmium::Core::AppThemePreference::System : ::Osmium::Core::AppThemePreference::Light;
        if (preference == m_settingsModel.UiTheme) return;
        const auto previous = m_settingsModel.UiTheme;
        const auto previousIndex = previous == ::Osmium::Core::AppThemePreference::Dark ? 1 :
            previous == ::Osmium::Core::AppThemePreference::System ? 2 : 0;
        try
        {
            ::Osmium::Helpers::ThemeHelper::RootTheme(
                ::Osmium::UI::Xaml::Services::WindowThemeService::ResolveTheme(preference));
        }
        catch (winrt::hresult_error const& error)
        {
            m_settingsViewModel.ThemeIndex(previousIndex);
            ShowErrorDialog(error.message());
            return;
        }
        catch (std::exception const& error)
        {
            m_settingsViewModel.ThemeIndex(previousIndex);
            ShowErrorDialog(winrt::to_hstring(error.what()));
            return;
        }

        // Persistence succeeded. Keep that choice selected even if a transient XAML window cannot refresh.
        m_settingsModel.UiTheme = preference;
        try
        {
            ::Osmium::Helpers::WinUIWindowHelper::WindowHelper::RefreshWindowThemes();
            // Theme is safe to apply in place; WindowThemeService updates the main window and each window
            // already owned by App, while System mode returns caption colors to Windows.
            ApplyThemeToManagedWindows();
        }
        catch (winrt::hresult_error const& error)
        {
            if (m_logging) m_logging->Warn(std::string("Theme was saved, but a window could not refresh: ") + winrt::to_string(error.message()));
        }
        catch (std::exception const& error)
        {
            if (m_logging) m_logging->Warn(std::string("Theme was saved, but a window could not refresh: ") + error.what());
        }
    }

    void App::ApplyThemeToWindow(winrt::Microsoft::UI::Xaml::Window const& window)
    {
        ::Osmium::Helpers::WinUIWindowHelper::WindowHelper::TrackWindow(window);
        ::Osmium::UI::Xaml::Services::WindowThemeService::Apply(
            window, ::Osmium::UI::Xaml::Services::WindowThemeService::ResolveTheme(m_settingsModel.UiTheme));
    }

    void App::ApplyThemeToManagedWindows()
    {
        const auto theme = ::Osmium::UI::Xaml::Services::WindowThemeService::ResolveTheme(m_settingsModel.UiTheme);
        if (m_window)
        {
            m_window.ApplyTheme(theme);
            ::Osmium::UI::Xaml::Services::WindowThemeService::Apply(m_window.Window(), theme);
        }
        if (m_captchaPresenter) m_captchaPresenter->UpdateTheme(theme);

        // App already owns these window projections; reusing those collections keeps theme refresh in sync with
        // window lifetime without introducing another registry of strong XAML references.
        // App 已持有这些窗口的生命周期；直接遍历现有集合，避免额外维护一份强引用窗口注册表。
        ApplyThemeToWindow(m_remoteSessionWindow);
        ApplyThemeToWindow(m_pendingRemoteConnectionWindow);
        for (auto const& [sessionId, window] : m_clientSessionWindows) ApplyThemeToWindow(window);
        ApplyThemeToWindow(m_announcementWindow);
        ApplyThemeToWindow(m_trayIcon);
        for (auto const& [ruleId, window] : m_shellWindows) ApplyThemeToWindow(window);
        for (auto const& [sessionId, window] : m_remoteTerminalWindows) ApplyThemeToWindow(window);
    }

    void App::RestartForLanguage()
    {
        if (m_exiting || !m_settingsViewModel.LanguageRestartRequired()) return;
        using ::Osmium::Core::LocalizationService;
        if (m_remoteConnectViewModel.IsConnecting() || (m_remoteSessions && m_remoteSessions->HasActiveSessions()))
        {
            ShowErrorDialog(hstring{ LocalizationService::GetString(L"Settings_LanguageRestartActiveSession") });
            return;
        }
        try
        {
            // The Windows App SDK restart API supports unpackaged Win32 apps and relaunches synchronously.
            // For this API, a returned value means restart failed; a successful restart ends the current process.
            // 非打包程序可用同一重启 API；成功时进程会退出，返回则按失败处理。
            winrt::Microsoft::Windows::AppLifecycle::AppInstance::Restart(L"");
            ShowErrorDialog(hstring{ LocalizationService::GetString(L"Settings_LanguageRestartFailed") });
        }
        catch (winrt::hresult_error const& error)
        {
            ShowErrorDialog(error.message());
        }
    }
}
