#include "XamlWorkaround.h"
#include "ViewModels/RemoteHomeViewModel.h"
#if __has_include("ViewModels/RemoteHomeViewModel.g.cpp")
#include "ViewModels/RemoteHomeViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Data;
    using namespace Windows::Foundation;

    void RemoteHomeViewModel::Notify(hstring const& name)
    {
        m_propertyChanged(*this, PropertyChangedEventArgs{name});
    }

    void RemoteHomeViewModel::ProfileText(hstring const& value)
    {
        if (m_profileText == value) return;
        m_profileText = value;
        Notify(L"ProfileText");
    }

    void RemoteHomeViewModel::DeviceName(hstring const& value)
    {
        if (m_deviceName == value) return;
        m_deviceName = value;
        Notify(L"DeviceName");
        if (m_effectiveDeviceName.empty()) Notify(L"EffectiveDeviceName");
    }

    void RemoteHomeViewModel::EffectiveDeviceName(hstring const& value)
    {
        if (m_effectiveDeviceName == value) return;
        m_effectiveDeviceName = value;
        Notify(L"EffectiveDeviceName");
    }

    void RemoteHomeViewModel::AccessCode(hstring const& value)
    {
        if (m_accessCode == value) return;
        m_accessCode = value;
        Notify(L"AccessCode");
        Notify(L"DisplayedAccessCode");
    }

    void RemoteHomeViewModel::DeviceId(hstring const& value)
    {
        if (m_deviceId == value) return;
        m_deviceId = value;
        Notify(L"DeviceId");
    }

    hstring RemoteHomeViewModel::DisplayedAccessCode() const
    {
        if (m_accessCode.empty()) return L"—";
        return m_accessCodeVisible && CanShareCredentials() ? m_accessCode : hstring{ L"••••••" };
    }

    void RemoteHomeViewModel::ToggleAccessCodeVisibility()
    {
        if (!CanShareCredentials()) return;
        m_accessCodeVisible = !m_accessCodeVisible;
        Notify(L"DisplayedAccessCode");
    }

    void RemoteHomeViewModel::UpdateHostControls(bool allowRemote, bool input, bool audio, int32_t verificationMethod)
    {
        if (std::exchange(m_allowRemote, allowRemote) != allowRemote) Notify(L"AllowRemoteControl");
        if (std::exchange(m_hostInput, input) != input) Notify(L"HostInputEnabled");
        if (std::exchange(m_hostAudio, audio) != audio) Notify(L"HostAudioEnabled");
        if (std::exchange(m_verificationMethod, verificationMethod) != verificationMethod) Notify(L"VerificationMethod");
    }

    void RemoteHomeViewModel::UpdateHostPresentation(hstring const& headline, hstring const& detail, hstring const& duration, bool canDisconnect, bool canBlacklist)
    {
        const auto set = [this](auto& field, auto const& value, wchar_t const* name)
        {
            if (field == value) return;
            field = value;
            Notify(name);
        };
        set(m_hostHeadline, headline, L"HostHeadline");
        set(m_hostDetail, detail, L"HostDetail");
        set(m_hostDuration, duration, L"HostDuration");
        set(m_canDisconnectHost, canDisconnect, L"CanDisconnectHost");
        set(m_canBlacklistHost, canBlacklist, L"CanBlacklistHost");
    }

    void RemoteHomeViewModel::UpdateHomeActions(bool serviceReady, bool serviceBusy, bool hasAccount, bool canRename, bool requiresApproval, bool canReconnect)
    {
        const bool wasVisible = ServicePromptVisible();
        const bool wasEnabled = CanInstallService();
        m_serviceKnown = true;
        m_serviceReady = serviceReady;
        m_serviceBusy = serviceBusy;
        if (wasVisible != ServicePromptVisible()) Notify(L"ServicePromptVisible");
        if (wasEnabled != CanInstallService()) Notify(L"CanInstallService");
        if (std::exchange(m_hasAccount, hasAccount) != hasAccount) Notify(L"HasAccount");
        if (std::exchange(m_canRenameDevice, canRename) != canRename) Notify(L"CanRenameDevice");
        if (std::exchange(m_requiresApproval, requiresApproval) != requiresApproval) Notify(L"RequiresApproval");
        if (std::exchange(m_canReconnect, canReconnect) != canReconnect) Notify(L"CanReconnect");
    }

    void RemoteHomeViewModel::UpdateExtendedDisplays(bool supported, bool needsDriver, bool busy, hstring const& status, hstring const& countText,
        Windows::Foundation::Collections::IVectorView<winrt::Osmium::ViewModels::ListEntry> const& displays)
    {
        const auto set = [this](auto& field, auto const& next, wchar_t const* name)
        {
            if (field == next) return;
            field = next;
            Notify(name);
        };
        set(m_extendedDisplaySupported, supported, L"ExtendedDisplaySupported");
        set(m_extendedDisplayNeedsDriver, needsDriver, L"ExtendedDisplayNeedsDriver");
        set(m_extendedDisplayBusy, busy, L"ExtendedDisplayBusy");
        set(m_extendedDisplayStatus, status, L"ExtendedDisplayStatus");
        if (m_extendedDisplayCountText != countText)
        {
            m_extendedDisplayCountText = countText;
            Notify(L"ExtendedDisplayCountText");
            Notify(L"ExtendedDisplayCountVisibility");
        }
        set(m_extendedDisplays, displays, L"ExtendedDisplays");
    }

    void RemoteHomeViewModel::DismissServicePrompt()
    {
        if (m_servicePromptDismissed) return;
        m_servicePromptDismissed = true;
        Notify(L"ServicePromptVisible");
        Notify(L"CanInstallService");
    }

    void RemoteHomeViewModel::UpdateHostState(bool connected, bool hosting)
    {
        if (std::exchange(m_isConnected, connected) != connected) Notify(L"IsConnected");
        if (std::exchange(m_isHosting, hosting) != hosting)
        {
            if (hosting) m_accessCodeVisible = false;
            Notify(L"IsHosting");
            Notify(L"CanInstallService");
            Notify(L"CanShareCredentials");
            Notify(L"DisplayedAccessCode");
        }
    }

    void RemoteHomeViewModel::Status(hstring const& value)
    {
        if (m_status == value) return;
        m_status = value;
        Notify(L"Status");
    }

    void RemoteHomeViewModel::HasDeviceId(bool value)
    {
        if (m_hasDeviceId == value) return;
        m_hasDeviceId = value;
        Notify(L"HasDeviceId");
        Notify(L"CopyIdVisibility");
        Notify(L"CanShareCredentials");
    }

    Visibility RemoteHomeViewModel::CopyIdVisibility() const noexcept
    {
        return m_hasDeviceId ? Visibility::Visible : Visibility::Collapsed;
    }

    void RemoteHomeViewModel::RequestSave() { m_actionRequested(*this, box_value(L"Save")); }
    void RemoteHomeViewModel::RequestCopyId() { m_actionRequested(*this, box_value(L"CopyId")); }
    void RemoteHomeViewModel::RequestRefresh() { m_actionRequested(*this, box_value(L"Refresh")); }
    void RemoteHomeViewModel::RequestHostAction(hstring const& action) { m_actionRequested(*this, box_value(action)); }

    event_token RemoteHomeViewModel::ActionRequested(EventHandler<IInspectable> const& handler)
    {
        return m_actionRequested.add(handler);
    }

    void RemoteHomeViewModel::ActionRequested(event_token const& token) noexcept
    {
        m_actionRequested.remove(token);
    }

    event_token RemoteHomeViewModel::PropertyChanged(PropertyChangedEventHandler const& handler)
    {
        return m_propertyChanged.add(handler);
    }

    void RemoteHomeViewModel::PropertyChanged(event_token const& token) noexcept
    {
        m_propertyChanged.remove(token);
    }
}
