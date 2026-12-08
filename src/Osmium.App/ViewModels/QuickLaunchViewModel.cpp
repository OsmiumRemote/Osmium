#include "XamlWorkaround.h"
#include "ViewModels/QuickLaunchViewModel.h"
import Osmium.Core.LocalizationService;
#if __has_include("ViewModels/QuickLaunchViewModel.g.cpp")
#include "ViewModels/QuickLaunchViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml::Data;
    using namespace Windows::Foundation;

    void QuickLaunchViewModel::Notify(hstring const& name) { m_propertyChanged(*this, PropertyChangedEventArgs{name}); }
    void QuickLaunchViewModel::TargetDeviceId(hstring const& value)
    {
        if (m_targetDeviceId == value) return;
        m_targetDeviceId = value;
        SelectedEntry(nullptr);
        m_browserEntries.Clear();
        Path(L"");
        ParentPath(L"");
        Notify(L"TargetDeviceId");
    }

    void QuickLaunchViewModel::Path(hstring const& value)
    {
        if (m_path == value) return;
        m_path = value;
        Notify(L"Path");
    }

    void QuickLaunchViewModel::ParentPath(hstring const& value)
    {
        if (m_parentPath == value) return;
        m_parentPath = value;
        Notify(L"ParentPath");
    }

    void QuickLaunchViewModel::AppName(hstring const& value)
    {
        if (m_appName == value) return;
        m_appName = value;
        Notify(L"AppName");
    }

    void QuickLaunchViewModel::Status(hstring const& value)
    {
        if (m_status == value) return;
        m_status = value;
        Notify(L"Status");
    }

    void QuickLaunchViewModel::SavedStatus(hstring const& value)
    {
        if (m_savedStatus == value) return;
        m_savedStatus = value;
        Notify(L"SavedStatus");
    }

    void QuickLaunchViewModel::IsBusy(bool value)
    {
        if (m_isBusy == value) return;
        m_isBusy = value;
        Notify(L"IsBusy");
        Notify(L"CanEdit");
        Notify(L"CanUseSavedApps");
        Notify(L"CanUseSelectedApp");
    }

    void QuickLaunchViewModel::SelectedEntry(Entry const& value)
    {
        if (m_selectedEntry == value) return;
        m_selectedEntry = value;
        Notify(L"SelectedEntry");
        if (value)
        {
            Path(value.Path());
            if (!value.IsDirectory()) AppName(value.Name());
        }
    }

    void QuickLaunchViewModel::SelectedApp(Entry const& value)
    {
        if (m_selectedApp == value) return;
        m_selectedApp = value;
        Notify(L"SelectedApp");
        Notify(L"CanUseSelectedApp");
    }

    void QuickLaunchViewModel::AllowLocalQuickLaunch(bool value)
    {
        if (std::exchange(m_allowLocalQuickLaunch, value) != value) Notify(L"AllowLocalQuickLaunch");
    }

    void QuickLaunchViewModel::UpdatePageState(bool hasAccount, bool loading, bool allowLocal, bool canChangePolicy)
    {
        const auto wasAvailable = CanUseSavedApps();
        if (std::exchange(m_hasAccount, hasAccount) != hasAccount)
        {
            Notify(L"HasAccount");
            Notify(L"NeedsAccount");
        }
        if (std::exchange(m_loadingApps, loading) != loading) Notify(L"IsLoadingApps");
        AllowLocalQuickLaunch(allowLocal);
        if (std::exchange(m_canChangeLocalPolicy, canChangePolicy) != canChangePolicy) Notify(L"CanChangeLocalPolicy");
        if (wasAvailable != CanUseSavedApps())
        {
            Notify(L"CanUseSavedApps");
            Notify(L"CanUseSelectedApp");
        }
    }

    void QuickLaunchViewModel::ReplaceSavedApps(Windows::Foundation::Collections::IVectorView<Entry> const& apps)
    {
        using ::Osmium::Core::LocalizationService;
        const auto previous = m_selectedDeviceFilter ? m_selectedDeviceFilter.Id() : hstring{};
        m_allSavedApps.clear();
        std::vector<Filter> filters{Filter(L"", hstring(LocalizationService::GetString(L"QL_FilterAllDevices")))};
        std::set<std::wstring> ids;
        for (auto const& app : apps)
        {
            m_allSavedApps.push_back(app);
            if (ids.emplace(std::wstring(app.DeviceId())).second)
                filters.emplace_back(app.DeviceId(), app.DisplayText());
        }
        // Use a computer label, not the app-specific title. Saved entries encode the label before the separator.
        for (auto& filter : filters)
        {
            if (filter.Id().empty()) continue;
            const auto label = std::wstring(filter.DisplayText());
            const auto separator = label.find(L" · ");
            if (separator != std::wstring::npos)
                filter = Filter(filter.Id(), hstring(label.substr(0, separator)));
        }
        m_updatingFilters = true;
        m_deviceFilters.ReplaceAll(filters);
        auto selected = std::ranges::find_if(filters, [&](auto const& item) { return item.Id() == previous; });
        m_selectedDeviceFilter = selected == filters.end() ? filters.front() : *selected;
        m_updatingFilters = false;
        Notify(L"SelectedDeviceFilter");
        ApplyDeviceFilter();
    }

    void QuickLaunchViewModel::SelectedDeviceFilter(Filter const& value)
    {
        if (m_updatingFilters || m_selectedDeviceFilter == value) return;
        m_selectedDeviceFilter = value;
        Notify(L"SelectedDeviceFilter");
        ApplyDeviceFilter();
    }

    void QuickLaunchViewModel::ApplyDeviceFilter()
    {
        const auto previous = m_selectedApp ? m_selectedApp.Id() : hstring{};
        const auto id = m_selectedDeviceFilter ? m_selectedDeviceFilter.Id() : hstring{};
        std::vector<Entry> visible;
        Entry selected{nullptr};
        for (auto const& entry : m_allSavedApps)
        {
            if (!id.empty() && id != entry.DeviceId()) continue;
            visible.push_back(entry);
            if (entry.Id() == previous) selected = entry;
        }
        m_savedApps.ReplaceAll(visible);
        SelectedApp(selected);
    }

    void QuickLaunchViewModel::RequestSignIn() { m_actionRequested(*this, box_value(L"SignIn")); }

    void QuickLaunchViewModel::RequestLocal()
    {
        if (m_isBusy) return;
        m_actionRequested(*this, box_value(L"Local"));
    }

    void QuickLaunchViewModel::RequestSelected()
    {
        if (m_isBusy) return;
        m_actionRequested(*this, box_value(L"Selected"));
    }

    void QuickLaunchViewModel::RequestBrowse()
    {
        if (m_isBusy) return;
        m_actionRequested(*this, box_value(L"Browse"));
    }

    void QuickLaunchViewModel::RequestUp()
    {
        if (m_isBusy) return;
        m_actionRequested(*this, box_value(L"Up"));
    }

    void QuickLaunchViewModel::RequestDrives()
    {
        if (m_isBusy) return;
        m_actionRequested(*this, box_value(L"Drives"));
    }

    void QuickLaunchViewModel::RequestOpen()
    {
        if (m_isBusy) return;
        m_actionRequested(*this, box_value(L"Open"));
    }

    void QuickLaunchViewModel::RequestValidate()
    {
        if (m_isBusy) return;
        m_actionRequested(*this, box_value(L"Validate"));
    }

    void QuickLaunchViewModel::RequestLaunch()
    {
        if (m_isBusy) return;
        m_actionRequested(*this, box_value(L"Launch"));
    }

    void QuickLaunchViewModel::RequestSave()
    {
        if (m_isBusy) return;
        m_actionRequested(*this, box_value(L"Save"));
    }

    void QuickLaunchViewModel::RequestRefresh()
    {
        if (m_isBusy) return;
        m_actionRequested(*this, box_value(L"Refresh"));
    }

    void QuickLaunchViewModel::RequestLaunchSaved()
    {
        if (!CanUseSelectedApp()) return;
        m_actionRequested(*this, box_value(L"LaunchSaved"));
    }

    void QuickLaunchViewModel::RequestDelete()
    {
        if (!CanUseSelectedApp()) return;
        m_actionRequested(*this, box_value(L"Delete"));
    }

    void QuickLaunchViewModel::RequestCancel()
    {
        if (!m_isBusy) return;
        m_actionRequested(*this, box_value(L"Cancel"));
    }
    event_token QuickLaunchViewModel::ActionRequested(EventHandler<IInspectable> const& handler) { return m_actionRequested.add(handler); }
    void QuickLaunchViewModel::ActionRequested(event_token const& token) noexcept { m_actionRequested.remove(token); }
    event_token QuickLaunchViewModel::PropertyChanged(PropertyChangedEventHandler const& handler) { return m_propertyChanged.add(handler); }
    void QuickLaunchViewModel::PropertyChanged(event_token const& token) noexcept { m_propertyChanged.remove(token); }
}
