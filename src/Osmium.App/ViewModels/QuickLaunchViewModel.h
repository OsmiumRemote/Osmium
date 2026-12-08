#pragma once

import winrt.base;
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
        hstring TargetDeviceId() const { return targetDeviceId_; }
        void TargetDeviceId(hstring const& value);
        hstring Path() const { return path_; }
        void Path(hstring const& value);
        hstring ParentPath() const { return parentPath_; }
        void ParentPath(hstring const& value);
        hstring AppName() const { return appName_; }
        void AppName(hstring const& value);
        hstring Status() const { return status_; }
        void Status(hstring const& value);
        hstring SavedStatus() const { return savedStatus_; }
        void SavedStatus(hstring const& value);
        bool IsBusy() const noexcept { return isBusy_; }
        void IsBusy(bool value);
        bool CanEdit() const noexcept { return !isBusy_; }
        Entries BrowserEntries() const { return browserEntries_; }
        Entries SavedApps() const { return savedApps_; }
        Entry SelectedEntry() const { return selectedEntry_; }
        void SelectedEntry(Entry const& value);
        Entry SelectedApp() const { return selectedApp_; }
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
        hstring targetDeviceId_{};
        hstring path_{};
        hstring parentPath_{};
        hstring appName_{};
        hstring status_{};
        hstring savedStatus_{};
        bool isBusy_{};
        Entries browserEntries_{single_threaded_observable_vector<Entry>()};
        Entries savedApps_{single_threaded_observable_vector<Entry>()};
        Entry selectedEntry_{nullptr}, selectedApp_{nullptr};
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> actionRequested_;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct QuickLaunchViewModel : QuickLaunchViewModelT<QuickLaunchViewModel, implementation::QuickLaunchViewModel> {};
}
