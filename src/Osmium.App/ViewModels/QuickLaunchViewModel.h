#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/QuickLaunchViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct QuickLaunchViewModel : QuickLaunchViewModelT<QuickLaunchViewModel>
    {
        using Entry = winrt::Osmium::ViewModels::QuickLaunchEntry;
        using Entries = Windows::Foundation::Collections::IObservableVector<Entry>;
        QuickLaunchViewModel() = default;
        hstring TargetDeviceId() const { return m_targetDeviceId; }
        void TargetDeviceId(hstring const& value);
        hstring Path() const { return m_path; }
        void Path(hstring const& value);
        hstring ParentPath() const { return m_parentPath; }
        void ParentPath(hstring const& value);
        hstring AppName() const { return m_appName; }
        void AppName(hstring const& value);
        hstring Status() const { return m_status; }
        void Status(hstring const& value);
        hstring SavedStatus() const { return m_savedStatus; }
        void SavedStatus(hstring const& value);
        bool IsBusy() const noexcept { return m_isBusy; }
        void IsBusy(bool value);
        bool CanEdit() const noexcept { return !m_isBusy; }
        bool HasAccount() const noexcept { return m_hasAccount; }
        bool NeedsAccount() const noexcept { return !m_hasAccount; }
        bool IsLoadingApps() const noexcept { return m_loadingApps; }
        bool AllowLocalQuickLaunch() const noexcept { return m_allowLocalQuickLaunch; }
        void AllowLocalQuickLaunch(bool value);
        bool CanChangeLocalPolicy() const noexcept { return m_canChangeLocalPolicy; }
        bool CanUseSavedApps() const noexcept { return m_hasAccount && !m_loadingApps && !m_isBusy; }
        bool CanUseSelectedApp() const noexcept { return CanUseSavedApps() && static_cast<bool>(m_selectedApp); }
        using Filter = winrt::Osmium::ViewModels::ListEntry;
        Windows::Foundation::Collections::IObservableVector<Filter> DeviceFilters() const { return m_deviceFilters; }
        Filter SelectedDeviceFilter() const { return m_selectedDeviceFilter; }
        void SelectedDeviceFilter(Filter const& value);
        void ReplaceSavedApps(Windows::Foundation::Collections::IVectorView<Entry> const& apps);
        void UpdatePageState(bool hasAccount, bool loading, bool allowLocal, bool canChangePolicy);
        void RequestSignIn();
        Entries BrowserEntries() const { return m_browserEntries; }
        Entries SavedApps() const { return m_savedApps; }
        Entry SelectedEntry() const { return m_selectedEntry; }
        void SelectedEntry(Entry const& value);
        Entry SelectedApp() const { return m_selectedApp; }
        void SelectedApp(Entry const& value);
        void RequestLocal();
        void RequestSelected();
        void RequestBrowse();
        void RequestUp();
        void RequestDrives();
        void RequestOpen();
        void RequestValidate();
        void RequestLaunch();
        void RequestSave();
        void RequestRefresh();
        void RequestLaunchSaved();
        void RequestDelete();
        void RequestCancel();
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void ActionRequested(event_token const& token) noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;
    private:
        void Notify(hstring const& name);
        void ApplyDeviceFilter();
        hstring m_targetDeviceId{};
        hstring m_path{};
        hstring m_parentPath{};
        hstring m_appName{};
        hstring m_status{};
        hstring m_savedStatus{};
        bool m_isBusy{};
        bool m_hasAccount{}, m_loadingApps{}, m_allowLocalQuickLaunch{}, m_canChangeLocalPolicy{}, m_updatingFilters{};
        std::vector<Entry> m_allSavedApps;
        Windows::Foundation::Collections::IObservableVector<Filter> m_deviceFilters{single_threaded_observable_vector<Filter>()};
        Filter m_selectedDeviceFilter{nullptr};
        Entries m_browserEntries{single_threaded_observable_vector<Entry>()};
        Entries m_savedApps{single_threaded_observable_vector<Entry>()};
        Entry m_selectedEntry{nullptr}, m_selectedApp{nullptr};
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> m_actionRequested;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct QuickLaunchViewModel : QuickLaunchViewModelT<QuickLaunchViewModel, implementation::QuickLaunchViewModel> {};
}
