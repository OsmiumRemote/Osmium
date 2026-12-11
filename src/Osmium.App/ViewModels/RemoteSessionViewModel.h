#pragma once

import winrt_base;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/RemoteSessionViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct RemoteSessionViewModel : RemoteSessionViewModelT<RemoteSessionViewModel>
    {
        using DisplayTab = winrt::Osmium::ViewModels::RemoteDisplayTabEntry;
        using DisplayTabsVector = winrt::Windows::Foundation::Collections::IObservableVector<DisplayTab>;
        RemoteSessionViewModel()
            : m_displayTabs(winrt::single_threaded_observable_vector<DisplayTab>())
        {
        }
        DisplayTabsVector DisplayTabs() const
        {
            return m_displayTabs;
        }
        hstring StatusText() const
        {
            return m_statusText;
        }
        void StatusText(hstring const& value);
        hstring StatsText() const
        {
            return m_statsText;
        }
        void StatsText(hstring const& value);
        bool SharedClipboard() const noexcept
        {
            return m_sharedClipboard;
        }
        void SharedClipboard(bool value);
        bool FileTransfer() const noexcept
        {
            return m_fileTransfer;
        }
        void FileTransfer(bool value);
        hstring TransferStatus() const
        {
            return m_transferStatus;
        }
        void TransferStatus(hstring const& value);
        Microsoft::UI::Xaml::Visibility TransferVisibility() const noexcept;
        hstring MouseStatus() const
        {
            return m_mouseStatus;
        }
        void MouseStatus(hstring const& value);
        hstring HostTitle() const
        {
            return m_hostTitle;
        }
        void HostTitle(hstring const& value);
        hstring VolumeLabel() const
        {
            return m_volumeLabel;
        }
        void VolumeLabel(hstring const& value);
        hstring SecureDesktopText() const
        {
            return m_secureDesktopText;
        }
        void SecureDesktopText(hstring const& value);
        hstring HostNotice() const
        {
            return m_hostNotice;
        }
        void HostNotice(hstring const& value);
        bool HostDisplayControlsEnabled() const noexcept
        {
            return m_hostDisplayControlsEnabled;
        }
        void HostDisplayControlsEnabled(bool value);
        bool DisplaySwitchEnabled() const noexcept
        {
            return m_displaySwitchEnabled;
        }
        void DisplaySwitchEnabled(bool value);
        bool HostPrivacyAllowed() const noexcept
        {
            return m_hostPrivacyAllowed;
        }
        void HostPrivacyAllowed(bool value);
        bool HostPrivacyActive() const noexcept
        {
            return m_hostPrivacyActive;
        }
        void HostPrivacyActive(bool value);
        bool DriverManagementAllowed() const noexcept
        {
            return m_driverManagementAllowed;
        }
        void DriverManagementAllowed(bool value);
        Microsoft::UI::Xaml::Visibility SecureDesktopVisibility() const noexcept;
        Microsoft::UI::Xaml::Visibility HostNoticeVisibility() const noexcept;
        bool Waiting() const noexcept
        {
            return m_waiting;
        }
        void Waiting(bool value);
        bool ShowStats() const noexcept
        {
            return m_showStats;
        }
        void ShowStats(bool value);
        bool Muted() const noexcept
        {
            return m_muted;
        }
        void Muted(bool value);
        bool InputEnabled() const noexcept
        {
            return m_inputEnabled;
        }
        void InputEnabled(bool value);
        hstring KeyboardText() const { return m_keyboardText; }
        void KeyboardText(hstring const& value);
        double Volume() const noexcept
        {
            return m_volume;
        }
        void Volume(double value);
        Microsoft::UI::Xaml::Visibility WaitingVisibility() const noexcept;
        Microsoft::UI::Xaml::Visibility StatsVisibility() const noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void Notify(hstring const& name);
        hstring m_secureDesktopText{};
        hstring m_hostNotice{};
        bool m_hostDisplayControlsEnabled{ false };
        bool m_displaySwitchEnabled{ false };
        bool m_hostPrivacyAllowed{ false };
        bool m_hostPrivacyActive{ false };
        bool m_driverManagementAllowed{ false };
        hstring m_statusText{ L"Waiting for video" };
        hstring m_statsText;
        hstring m_hostTitle;
        hstring m_mouseStatus;
        hstring m_transferStatus;
        bool m_sharedClipboard{}, m_fileTransfer{};
        hstring m_volumeLabel{ L"100%" };
        bool m_waiting{ true };
        bool m_showStats{ true };
        bool m_muted{ false };
        bool m_inputEnabled{ true };
        hstring m_keyboardText;
        double m_volume{ 100 };
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
        DisplayTabsVector m_displayTabs{ nullptr };
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteSessionViewModel : RemoteSessionViewModelT<RemoteSessionViewModel, implementation::RemoteSessionViewModel>
    {
    };
}
