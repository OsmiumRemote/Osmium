#pragma once

import winrt_base;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/RemoteSessionViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct RemoteSessionViewModel : RemoteSessionViewModelT<RemoteSessionViewModel>
    {
        RemoteSessionViewModel() = default;
        hstring StatusText() const { return statusText_; }
        void StatusText(hstring const& value);
        hstring StatsText() const { return statsText_; }
        void StatsText(hstring const& value);
        bool SharedClipboard() const noexcept { return sharedClipboard_; }
        void SharedClipboard(bool value);
        bool FileTransfer() const noexcept { return fileTransfer_; }
        void FileTransfer(bool value);
        hstring TransferStatus() const { return transferStatus_; }
        void TransferStatus(hstring const& value);
        Microsoft::UI::Xaml::Visibility TransferVisibility() const noexcept;
        hstring MouseStatus() const { return mouseStatus_; }
        void MouseStatus(hstring const& value);
        hstring HostTitle() const { return hostTitle_; }
        void HostTitle(hstring const& value);
        hstring VolumeLabel() const { return volumeLabel_; }
        void VolumeLabel(hstring const& value);
        hstring SecureDesktopText() const { return secureDesktopText_; }
        void SecureDesktopText(hstring const& value);
        hstring HostNotice() const { return hostNotice_; }
        void HostNotice(hstring const& value);
        bool HostDisplayControlsEnabled() const noexcept { return hostDisplayControlsEnabled_; }
        void HostDisplayControlsEnabled(bool value);
        bool DisplaySwitchEnabled() const noexcept { return displaySwitchEnabled_; }
        void DisplaySwitchEnabled(bool value);
        bool HostPrivacyAllowed() const noexcept { return hostPrivacyAllowed_; }
        void HostPrivacyAllowed(bool value);
        bool HostPrivacyActive() const noexcept { return hostPrivacyActive_; }
        void HostPrivacyActive(bool value);
        bool DriverManagementAllowed() const noexcept { return driverManagementAllowed_; }
        void DriverManagementAllowed(bool value);
        Microsoft::UI::Xaml::Visibility SecureDesktopVisibility() const noexcept;
        Microsoft::UI::Xaml::Visibility HostNoticeVisibility() const noexcept;
        bool Waiting() const noexcept { return waiting_; }
        void Waiting(bool value);
        bool ShowStats() const noexcept { return showStats_; }
        void ShowStats(bool value);
        bool Muted() const noexcept { return muted_; }
        void Muted(bool value);
        bool InputEnabled() const noexcept { return inputEnabled_; }
        void InputEnabled(bool value);
        double Volume() const noexcept { return volume_; }
        void Volume(double value);
        Microsoft::UI::Xaml::Visibility WaitingVisibility() const noexcept;
        Microsoft::UI::Xaml::Visibility StatsVisibility() const noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void Notify(hstring const& name);
        hstring secureDesktopText_{};
        hstring hostNotice_{};
        bool hostDisplayControlsEnabled_{false};
        bool displaySwitchEnabled_{false};
        bool hostPrivacyAllowed_{false};
        bool hostPrivacyActive_{false};
        bool driverManagementAllowed_{false};
        hstring statusText_{L"Waiting for video"};
        hstring statsText_;
        hstring hostTitle_;
        hstring mouseStatus_;
        hstring transferStatus_;
        bool sharedClipboard_{}, fileTransfer_{};
        hstring volumeLabel_{L"100%"};
        bool waiting_{true};
        bool showStats_{true};
        bool muted_{false};
        bool inputEnabled_{true};
        double volume_{100};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteSessionViewModel : RemoteSessionViewModelT<RemoteSessionViewModel, implementation::RemoteSessionViewModel> {};
}
