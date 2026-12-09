#include "XamlWorkaround.h"
#include "ViewModels/LanDevicesViewModel.h"
#if __has_include("ViewModels/LanDevicesViewModel.g.cpp")
#include "ViewModels/LanDevicesViewModel.g.cpp"
#endif

import std;
import Osmium.Core.Engine;
import Osmium.Core.LocalizationService;
import Osmium.Core.LanRemoteService;
import Osmium.Core.SettingsService;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Dispatching;

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml::Data;
    using namespace Windows::Foundation;
    using ::Osmium::Core::LocalizationService;

    LanDevicesViewModel::LanDevicesViewModel()
        : m_title(hstring(LocalizationService::GetString(L"Lan_Title"))),
          m_refreshLabel(hstring(LocalizationService::GetString(L"Lan_Refresh"))),
          m_status(hstring(LocalizationService::GetString(L"Lan_NoDevices")))
    {
        const SettingsService settings(::Osmium::Core::ExecutableDirectory());
        m_service = std::make_shared<::Osmium::Core::LanRemoteService>(settings.DataDirectory());
    }

    LanDevicesViewModel::~LanDevicesViewModel()
    {
        m_scan.request_stop();
    }

    IAsyncAction LanDevicesViewModel::RefreshAsync()
    {
        if (m_isBusy) co_return;

        const auto dispatcher = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        if (!dispatcher) co_return;

        m_scan = std::stop_source{};
        const auto cancellation = m_scan.get_token();
        const auto service = m_service;
        const auto weak = get_weak();
        const hstring searchFailed{LocalizationService::GetString(L"Lan_SearchFailed")};
        m_isBusy = true;
        Notify(L"IsBusy");
        SetStatus(hstring(LocalizationService::GetString(L"Lan_Searching")));

        std::vector<::Osmium::Core::LanPeer> peers;
        std::wstring failure;
        bool cancelled{};
        co_await winrt::resume_background();
        try
        {
            peers = service->RefreshDiscovery(cancellation);
        }
        catch (...)
        {
            cancelled = cancellation.stop_requested();
            if (!cancelled) failure = searchFailed.c_str();
        }

        try { co_await winrt::resume_foreground(dispatcher); }
        catch (...) { co_return; }
        auto self = weak.get();
        if (!self) co_return;
        if (cancelled)
        {
            if (self->m_devices.Size() == 0)
                self->SetStatus(hstring(LocalizationService::GetString(L"Lan_NoDevices")));
            else
            {
                const std::array arguments{std::to_wstring(self->m_devices.Size())};
                self->SetStatus(hstring(LocalizationService::Format(L"Lan_SearchCountFmt", arguments)));
            }
        }
        else
        {
            self->m_devices.Clear();
            for (auto const& peer : peers)
            {
                const auto paired = LocalizationService::GetString(peer.IsPaired ? L"Lan_Paired" : L"Lan_Unpaired");
                const auto presence = LocalizationService::GetString(peer.IsOnline ? L"Lan_Online" : L"Lan_Offline");
                self->m_devices.Append(hstring(std::format(L"{}\n{}:{} · {} · {} · {}", peer.Name, peer.Address,
                    peer.Port, paired, presence, peer.Fingerprint.substr(0, 16))));
            }
            if (!failure.empty()) self->SetStatus(hstring(failure));
            else if (peers.empty()) self->SetStatus(hstring(LocalizationService::GetString(L"Lan_NoDevices")));
            else
            {
                const std::array arguments{std::to_wstring(peers.size())};
                self->SetStatus(hstring(LocalizationService::Format(L"Lan_SearchCountFmt", arguments)));
            }
        }
        self->m_isBusy = false;
        self->Notify(L"IsBusy");
    }

    void LanDevicesViewModel::CancelRefresh() noexcept
    {
        m_scan.request_stop();
    }

    void LanDevicesViewModel::SetStatus(hstring const& value)
    {
        if (m_status == value) return;
        m_status = value;
        Notify(L"Status");
    }

    void LanDevicesViewModel::Notify(hstring const& name)
    {
        m_propertyChanged(*this, PropertyChangedEventArgs{name});
    }

    event_token LanDevicesViewModel::PropertyChanged(PropertyChangedEventHandler const& handler)
    {
        return m_propertyChanged.add(handler);
    }

    void LanDevicesViewModel::PropertyChanged(event_token const& token) noexcept
    {
        m_propertyChanged.remove(token);
    }
}
