#include "XamlWorkaround.h"
#include "ViewModels/QuickLaunchViewModel.h"
#if __has_include("ViewModels/QuickLaunchViewModel.g.cpp")
#include "ViewModels/QuickLaunchViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    using namespace Microsoft::UI::Xaml::Data;
    using namespace Windows::Foundation;

    void QuickLaunchViewModel::Notify(hstring const& name) { propertyChanged_(*this, PropertyChangedEventArgs{name}); }
    void QuickLaunchViewModel::TargetDeviceId(hstring const& value)
    {
        if (targetDeviceId_ == value) return;
        targetDeviceId_ = value;
        SelectedEntry(nullptr);
        browserEntries_.Clear();
        Path(L"");
        ParentPath(L"");
        Notify(L"TargetDeviceId");
    }

    void QuickLaunchViewModel::Path(hstring const& value)
    {
        if (path_ == value) return;
        path_ = value;
        Notify(L"Path");
    }

    void QuickLaunchViewModel::ParentPath(hstring const& value)
    {
        if (parentPath_ == value) return;
        parentPath_ = value;
        Notify(L"ParentPath");
    }

    void QuickLaunchViewModel::AppName(hstring const& value)
    {
        if (appName_ == value) return;
        appName_ = value;
        Notify(L"AppName");
    }

    void QuickLaunchViewModel::Status(hstring const& value)
    {
        if (status_ == value) return;
        status_ = value;
        Notify(L"Status");
    }

    void QuickLaunchViewModel::SavedStatus(hstring const& value)
    {
        if (savedStatus_ == value) return;
        savedStatus_ = value;
        Notify(L"SavedStatus");
    }

    void QuickLaunchViewModel::IsBusy(bool value)
    {
        if (isBusy_ == value) return;
        isBusy_ = value;
        Notify(L"IsBusy");
        Notify(L"CanEdit");
    }

    void QuickLaunchViewModel::SelectedEntry(Entry const& value)
    {
        if (selectedEntry_ == value) return;
        selectedEntry_ = value;
        Notify(L"SelectedEntry");
        if (value)
        {
            Path(value.Path());
            if (!value.IsDirectory()) AppName(value.Name());
        }
    }

    void QuickLaunchViewModel::SelectedApp(Entry const& value)
    {
        if (selectedApp_ == value) return;
        selectedApp_ = value;
        Notify(L"SelectedApp");
    }

    void QuickLaunchViewModel::RequestLocal()
    {
        if (isBusy_) return;
        actionRequested_(*this, box_value(L"Local"));
    }

    void QuickLaunchViewModel::RequestSelected()
    {
        if (isBusy_) return;
        actionRequested_(*this, box_value(L"Selected"));
    }

    void QuickLaunchViewModel::RequestBrowse()
    {
        if (isBusy_) return;
        actionRequested_(*this, box_value(L"Browse"));
    }

    void QuickLaunchViewModel::RequestUp()
    {
        if (isBusy_) return;
        actionRequested_(*this, box_value(L"Up"));
    }

    void QuickLaunchViewModel::RequestDrives()
    {
        if (isBusy_) return;
        actionRequested_(*this, box_value(L"Drives"));
    }

    void QuickLaunchViewModel::RequestOpen()
    {
        if (isBusy_) return;
        actionRequested_(*this, box_value(L"Open"));
    }

    void QuickLaunchViewModel::RequestValidate()
    {
        if (isBusy_) return;
        actionRequested_(*this, box_value(L"Validate"));
    }

    void QuickLaunchViewModel::RequestLaunch()
    {
        if (isBusy_) return;
        actionRequested_(*this, box_value(L"Launch"));
    }

    void QuickLaunchViewModel::RequestSave()
    {
        if (isBusy_) return;
        actionRequested_(*this, box_value(L"Save"));
    }

    void QuickLaunchViewModel::RequestRefresh()
    {
        if (isBusy_) return;
        actionRequested_(*this, box_value(L"Refresh"));
    }

    void QuickLaunchViewModel::RequestLaunchSaved()
    {
        if (isBusy_) return;
        actionRequested_(*this, box_value(L"LaunchSaved"));
    }

    void QuickLaunchViewModel::RequestDelete()
    {
        if (isBusy_) return;
        actionRequested_(*this, box_value(L"Delete"));
    }

    void QuickLaunchViewModel::RequestCancel()
    {
        if (!isBusy_) return;
        actionRequested_(*this, box_value(L"Cancel"));
    }
    event_token QuickLaunchViewModel::ActionRequested(EventHandler<IInspectable> const& handler) { return actionRequested_.add(handler); }
    void QuickLaunchViewModel::ActionRequested(event_token const& token) noexcept { actionRequested_.remove(token); }
    event_token QuickLaunchViewModel::PropertyChanged(PropertyChangedEventHandler const& handler) { return propertyChanged_.add(handler); }
    void QuickLaunchViewModel::PropertyChanged(event_token const& token) noexcept { propertyChanged_.remove(token); }
}
