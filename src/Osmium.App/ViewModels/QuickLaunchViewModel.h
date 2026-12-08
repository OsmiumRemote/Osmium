#pragma once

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
        hstring m_targetDeviceId{};
        hstring m_path{};
        hstring m_parentPath{};
        hstring m_appName{};
        hstring m_status{};
        hstring m_savedStatus{};
        bool m_isBusy{};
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
