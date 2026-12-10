#include "XamlWorkaround.h"
#include "ViewModels/RemoteSessionViewModel.h"
#if __has_include("ViewModels/RemoteSessionViewModel.g.cpp")
#include "ViewModels/RemoteSessionViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Data;

    void RemoteSessionViewModel::Notify(hstring const& name) { m_propertyChanged(*this, PropertyChangedEventArgs{name}); }

    void RemoteSessionViewModel::StatusText(hstring const& value)
    {
        if (m_statusText == value) return;
        m_statusText = value;
        Notify(L"StatusText");
    }

    void RemoteSessionViewModel::StatsText(hstring const& value)
    {
        if (m_statsText == value) return;
        m_statsText = value;
        Notify(L"StatsText");
    }

    void RemoteSessionViewModel::SharedClipboard(bool value)
    {
        if (m_sharedClipboard == value) return;
        m_sharedClipboard = value;
        Notify(L"SharedClipboard");
    }

    void RemoteSessionViewModel::FileTransfer(bool value)
    {
        if (m_fileTransfer == value) return;
        m_fileTransfer = value;
        Notify(L"FileTransfer");
    }

    void RemoteSessionViewModel::TransferStatus(hstring const& value)
    {
        if (m_transferStatus == value) return;
        m_transferStatus = value;
        Notify(L"TransferStatus");
        Notify(L"TransferVisibility");
    }

    Visibility RemoteSessionViewModel::TransferVisibility() const noexcept
    {
        return m_transferStatus.empty() ? Visibility::Collapsed : Visibility::Visible;
    }

    void RemoteSessionViewModel::MouseStatus(hstring const& value)
    {
        if (m_mouseStatus == value) return;
        m_mouseStatus = value;
        Notify(L"MouseStatus");
    }

    void RemoteSessionViewModel::HostTitle(hstring const& value)
    {
        if (m_hostTitle == value) return;
        m_hostTitle = value;
        Notify(L"HostTitle");
    }

    void RemoteSessionViewModel::VolumeLabel(hstring const& value)
    {
        if (m_volumeLabel == value) return;
        m_volumeLabel = value;
        Notify(L"VolumeLabel");
    }

    void RemoteSessionViewModel::SecureDesktopText(hstring const& value)
    {
        if (m_secureDesktopText == value) return;
        m_secureDesktopText = value;
        Notify(L"SecureDesktopText");
        Notify(L"SecureDesktopVisibility");
    }

    void RemoteSessionViewModel::HostNotice(hstring const& value)
    {
        if (m_hostNotice == value) return;
        m_hostNotice = value;
        Notify(L"HostNotice");
        Notify(L"HostNoticeVisibility");
    }

    void RemoteSessionViewModel::HostDisplayControlsEnabled(bool value)
    {
        if (m_hostDisplayControlsEnabled == value) return;
        m_hostDisplayControlsEnabled = value;
        Notify(L"HostDisplayControlsEnabled");
    }

    void RemoteSessionViewModel::DisplaySwitchEnabled(bool value)
    {
        if (m_displaySwitchEnabled == value) return;
        m_displaySwitchEnabled = value;
        Notify(L"DisplaySwitchEnabled");
    }

    void RemoteSessionViewModel::HostPrivacyAllowed(bool value)
    {
        if (m_hostPrivacyAllowed == value) return;
        m_hostPrivacyAllowed = value;
        Notify(L"HostPrivacyAllowed");
    }

    void RemoteSessionViewModel::HostPrivacyActive(bool value)
    {
        if (m_hostPrivacyActive == value) return;
        m_hostPrivacyActive = value;
        Notify(L"HostPrivacyActive");
    }

    void RemoteSessionViewModel::DriverManagementAllowed(bool value)
    {
        if (m_driverManagementAllowed == value) return;
        m_driverManagementAllowed = value;
        Notify(L"DriverManagementAllowed");
    }

    Visibility RemoteSessionViewModel::SecureDesktopVisibility() const noexcept { return m_secureDesktopText.empty() ? Visibility::Collapsed : Visibility::Visible; }
    Visibility RemoteSessionViewModel::HostNoticeVisibility() const noexcept { return m_hostNotice.empty() ? Visibility::Collapsed : Visibility::Visible; }

    void RemoteSessionViewModel::Waiting(bool value)
    {
        if (m_waiting == value) return;
        m_waiting = value;
        Notify(L"Waiting");
        Notify(L"WaitingVisibility");
    }

    void RemoteSessionViewModel::ShowStats(bool value)
    {
        if (m_showStats == value) return;
        m_showStats = value;
        Notify(L"ShowStats");
        Notify(L"StatsVisibility");
    }

    void RemoteSessionViewModel::Muted(bool value)
    {
        if (m_muted == value) return;
        m_muted = value;
        Notify(L"Muted");
    }

    void RemoteSessionViewModel::InputEnabled(bool value)
    {
        if (m_inputEnabled == value) return;
        m_inputEnabled = value;
        Notify(L"InputEnabled");
    }

    void RemoteSessionViewModel::KeyboardText(hstring const& value)
    {
        if (m_keyboardText == value) return;
        m_keyboardText = value;
        Notify(L"KeyboardText");
    }

    void RemoteSessionViewModel::Volume(double value)
    {
        value = std::clamp(value, 0.0, 100.0);
        if (m_volume == value) return;
        m_volume = value;
        Notify(L"Volume");
        VolumeLabel(to_hstring(static_cast<int>(value)) + L"%");
    }

    Visibility RemoteSessionViewModel::WaitingVisibility() const noexcept { return m_waiting ? Visibility::Visible : Visibility::Collapsed; }
    Visibility RemoteSessionViewModel::StatsVisibility() const noexcept { return m_showStats ? Visibility::Visible : Visibility::Collapsed; }
    event_token RemoteSessionViewModel::PropertyChanged(PropertyChangedEventHandler const& handler) { return m_propertyChanged.add(handler); }
    void RemoteSessionViewModel::PropertyChanged(event_token const& token) noexcept { m_propertyChanged.remove(token); }
}
