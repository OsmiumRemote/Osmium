module;

#include "XamlWorkaround.h"

module Osmium.App;

import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Input;
import winrtplus.Microsoft.UI.Interop;
import Osmium.Core.SettingsService;
import winrt.Windows.System;
import Osmium.Core.LocalizationService;

namespace winrt::Osmium::implementation
{
    using ::Osmium::Core::BossKeyController;
    using ::Osmium::Core::LocalizationService;
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;
    using namespace Microsoft::UI::Xaml::Input;

    void App::InitializeBossKey()
    {
        if (!m_window) return;
        const auto hwnd = winrt::Microsoft::UI::GetWindowFromWindowId(m_window.AppWindow().Id());
        m_bossKey = std::make_unique<BossKeyController>(hwnd, this, &App::OnBossHotkey);
        if (!BossKeyController::IsValid(m_settingsModel.BossKeyModifiers, m_settingsModel.BossKeyVirtualKey))
        {
            m_settingsModel.BossKeyModifiers = 7;
            m_settingsModel.BossKeyVirtualKey = 0x42;
        }
        if (!m_bossKey->TryRegister(m_settingsModel.BossKeyModifiers, m_settingsModel.BossKeyVirtualKey) && m_logging)
            m_logging->Warn("The configured quick-hide key could not be registered");
    }

    void App::OnBossHotkey(void* context) noexcept
    {
        try
        {
            if (context) static_cast<App*>(context)->ToggleBossKey();
        }
        catch (...) {}
    }

    void App::ToggleBossKey()
    {
        if (m_bossKeyHidden)
        {
            for (const auto window : m_bossKeyWindows)
                if (IsWindow(window)) ShowWindow(window, SW_SHOWNA);
            m_bossKeyWindows.clear();
            m_bossKeyHidden = false;
            if (m_remoteSessionWindow) m_remoteSessionWindow.SetBossKeyHidden(false);
            DWORD processId{};
            if (m_bossKeyForegroundWindow && IsWindow(m_bossKeyForegroundWindow) &&
                GetWindowThreadProcessId(m_bossKeyForegroundWindow, &processId) != 0 &&
                processId == GetCurrentProcessId() && IsWindowVisible(m_bossKeyForegroundWindow))
                SetForegroundWindow(m_bossKeyForegroundWindow);
            else if (m_bossMainWasVisible && m_window)
                m_window.Activate();
            m_bossKeyForegroundWindow = nullptr;
            m_bossMainWasVisible = false;
            return;
        }

        const HWND foreground = GetForegroundWindow();
        DWORD foregroundProcess{};
        m_bossKeyForegroundWindow = foreground &&
            GetWindowThreadProcessId(foreground, &foregroundProcess) != 0 &&
            foregroundProcess == GetCurrentProcessId() ? foreground : nullptr;
        m_bossKeyWindows.clear();
        const auto mainWindow = m_window ?
            winrt::Microsoft::UI::GetWindowFromWindowId(m_window.AppWindow().Id()) : nullptr;
        m_bossMainWasVisible = mainWindow && IsWindowVisible(mainWindow);
        if (m_remoteSessionWindow) m_remoteSessionWindow.SetBossKeyHidden(true);

        EnumWindows([](HWND window, LPARAM parameter) -> BOOL
        {
            auto& visibleWindows = *reinterpret_cast<std::vector<HWND>*>(parameter);
            DWORD processId{};
            if (GetWindowThreadProcessId(window, &processId) == 0 ||
                processId != GetCurrentProcessId() || !IsWindowVisible(window)) return TRUE;
            visibleWindows.push_back(window);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&m_bossKeyWindows));
        for (const auto window : m_bossKeyWindows) ShowWindow(window, SW_HIDE);
        m_bossKeyHidden = !m_bossKeyWindows.empty();
    }

    winrt::fire_and_forget App::ConfigureBossKey()
    {
        auto lifetime = get_strong();
        if (!m_bossKey || m_exiting) co_return;
        const auto root = m_window.Content().XamlRoot();
        if (!root) co_return;

        std::uint32_t modifiers = m_settingsModel.BossKeyModifiers;
        std::uint32_t key = m_settingsModel.BossKeyVirtualKey;
        TextBox input;
        input.PlaceholderText(LocalizationService::GetString(L"Set_BossKeyPrompt"));
        input.IsReadOnly(true);
        input.Text(m_settingsViewModel.BossKeyText());
        input.KeyDown([&](auto const&, KeyRoutedEventArgs const& args)
        {
            const auto virtualKey = static_cast<std::uint32_t>(args.Key());
            if (virtualKey == VK_SHIFT || virtualKey == VK_CONTROL || virtualKey == VK_MENU ||
                virtualKey == VK_LWIN || virtualKey == VK_RWIN) return;
            const auto activeModifiers = BossKeyController::ReadModifiers();
            if (!BossKeyController::IsValid(activeModifiers, virtualKey)) return;
            modifiers = activeModifiers;
            key = virtualKey;
            input.Text(winrt::hstring(BossKeyController::Format(modifiers, key)));
            args.Handled(true);
        });

        ContentDialog dialog;
        dialog.XamlRoot(root);
        dialog.Title(box_value(hstring(LocalizationService::GetString(L"Set_BossKey"))));
        dialog.Content(input);
        dialog.PrimaryButtonText(LocalizationService::GetString(L"Acc_SaveBtn"));
        dialog.CloseButtonText(LocalizationService::GetString(L"Assist_CancelBtn"));
        dialog.DefaultButton(ContentDialogButton::Primary);
        if (co_await dialog.ShowAsync() != ContentDialogResult::Primary) co_return;
        if (!BossKeyController::IsValid(modifiers, key))
        {
            ShowErrorDialog(LocalizationService::GetString(L"Set_BossKeyInvalid"));
            co_return;
        }
        const auto oldModifiers = m_settingsModel.BossKeyModifiers;
        const auto oldKey = m_settingsModel.BossKeyVirtualKey;
        if (!m_bossKey->TryRegister(modifiers, key))
        {
            ShowErrorDialog(LocalizationService::GetString(L"Set_BossKeyUnavailable"));
            co_return;
        }
        try
        {
            ::Osmium::Core::SettingsService settings(::Osmium::Core::ExecutableDirectory());
            auto preferences = settings.ReadSettings();
            preferences.BossKeyModifiers = modifiers;
            preferences.BossKeyVirtualKey = key;
            settings.SaveSettings(preferences);
            m_settingsModel.BossKeyModifiers = modifiers;
            m_settingsModel.BossKeyVirtualKey = key;
            m_settingsViewModel.BossKeyText(hstring(BossKeyController::Format(modifiers, key)));
        }
        catch (...)
        {
            m_bossKey->TryRegister(oldModifiers, oldKey);
            ShowErrorDialog(LocalizationService::GetString(L"Set_BossKeySaveFailed"));
        }
    }
}
