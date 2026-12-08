#include "XamlWorkaround.h"
#include "ViewModels/RemoteSessionViewModel.h"
#if __has_include("ViewModels/RemoteSessionViewModel.g.cpp")
#include "ViewModels/RemoteSessionViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Data;

    void RemoteSessionViewModel::Notify(hstring const& name) { propertyChanged_(*this, PropertyChangedEventArgs{name}); }

    void RemoteSessionViewModel::StatusText(hstring const& value)
    {
        if (statusText_ == value) return;
        statusText_ = value;
        Notify(L"StatusText");
    }

    void RemoteSessionViewModel::StatsText(hstring const& value)
    {
        if (statsText_ == value) return;
        statsText_ = value;
        Notify(L"StatsText");
    }

    void RemoteSessionViewModel::SharedClipboard(bool value)
    {
        if (sharedClipboard_ == value) return;
        sharedClipboard_ = value;
        Notify(L"SharedClipboard");
    }

    void RemoteSessionViewModel::FileTransfer(bool value)
    {
        if (fileTransfer_ == value) return;
        fileTransfer_ = value;
        Notify(L"FileTransfer");
    }

    void RemoteSessionViewModel::TransferStatus(hstring const& value)
    {
        if (transferStatus_ == value) return;
        transferStatus_ = value;
        Notify(L"TransferStatus");
        Notify(L"TransferVisibility");
    }

    Visibility RemoteSessionViewModel::TransferVisibility() const noexcept
    {
        return transferStatus_.empty() ? Visibility::Collapsed : Visibility::Visible;
    }

    void RemoteSessionViewModel::MouseStatus(hstring const& value)
    {
        if (mouseStatus_ == value) return;
        mouseStatus_ = value;
        Notify(L"MouseStatus");
    }

    void RemoteSessionViewModel::HostTitle(hstring const& value)
    {
        if (hostTitle_ == value) return;
        hostTitle_ = value;
        Notify(L"HostTitle");
    }

    void RemoteSessionViewModel::VolumeLabel(hstring const& value)
    {
        if (volumeLabel_ == value) return;
        volumeLabel_ = value;
        Notify(L"VolumeLabel");
    }

    void RemoteSessionViewModel::SecureDesktopText(hstring const& value)
    {
        if (secureDesktopText_ == value) return;
        secureDesktopText_ = value;
        Notify(L"SecureDesktopText");
        Notify(L"SecureDesktopVisibility");
    }

    void RemoteSessionViewModel::HostNotice(hstring const& value)
    {
        if (hostNotice_ == value) return;
        hostNotice_ = value;
        Notify(L"HostNotice");
        Notify(L"HostNoticeVisibility");
    }

    void RemoteSessionViewModel::HostDisplayControlsEnabled(bool value)
    {
        if (hostDisplayControlsEnabled_ == value) return;
        hostDisplayControlsEnabled_ = value;
        Notify(L"HostDisplayControlsEnabled");
    }

    void RemoteSessionViewModel::DisplaySwitchEnabled(bool value)
    {
        if (displaySwitchEnabled_ == value) return;
        displaySwitchEnabled_ = value;
        Notify(L"DisplaySwitchEnabled");
    }

    void RemoteSessionViewModel::HostPrivacyAllowed(bool value)
    {
        if (hostPrivacyAllowed_ == value) return;
        hostPrivacyAllowed_ = value;
        Notify(L"HostPrivacyAllowed");
    }

    void RemoteSessionViewModel::HostPrivacyActive(bool value)
    {
        if (hostPrivacyActive_ == value) return;
        hostPrivacyActive_ = value;
        Notify(L"HostPrivacyActive");
    }

    void RemoteSessionViewModel::DriverManagementAllowed(bool value)
    {
        if (driverManagementAllowed_ == value) return;
        driverManagementAllowed_ = value;
        Notify(L"DriverManagementAllowed");
    }

    Visibility RemoteSessionViewModel::SecureDesktopVisibility() const noexcept { return secureDesktopText_.empty() ? Visibility::Collapsed : Visibility::Visible; }
    Visibility RemoteSessionViewModel::HostNoticeVisibility() const noexcept { return hostNotice_.empty() ? Visibility::Collapsed : Visibility::Visible; }

    void RemoteSessionViewModel::Waiting(bool value)
    {
        if (waiting_ == value) return;
        waiting_ = value;
        Notify(L"Waiting");
        Notify(L"WaitingVisibility");
    }

    void RemoteSessionViewModel::ShowStats(bool value)
    {
        if (showStats_ == value) return;
        showStats_ = value;
        Notify(L"ShowStats");
        Notify(L"StatsVisibility");
    }

    void RemoteSessionViewModel::Muted(bool value)
    {
        if (muted_ == value) return;
        muted_ = value;
        Notify(L"Muted");
    }

    void RemoteSessionViewModel::InputEnabled(bool value)
    {
        if (inputEnabled_ == value) return;
        inputEnabled_ = value;
        Notify(L"InputEnabled");
    }

    void RemoteSessionViewModel::Volume(double value)
    {
        value = std::clamp(value, 0.0, 100.0);
        if (volume_ == value) return;
        volume_ = value;
        Notify(L"Volume");
        VolumeLabel(to_hstring(static_cast<int>(value)) + L"%");
    }

    Visibility RemoteSessionViewModel::WaitingVisibility() const noexcept { return waiting_ ? Visibility::Visible : Visibility::Collapsed; }
    Visibility RemoteSessionViewModel::StatsVisibility() const noexcept { return showStats_ ? Visibility::Visible : Visibility::Collapsed; }
    event_token RemoteSessionViewModel::PropertyChanged(PropertyChangedEventHandler const& handler) { return propertyChanged_.add(handler); }
    void RemoteSessionViewModel::PropertyChanged(event_token const& token) noexcept { propertyChanged_.remove(token); }
}
