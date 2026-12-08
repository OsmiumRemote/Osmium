#include "XamlWorkaround.h"
#include "ViewModels/QuickLaunchViewModel.h"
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
    }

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
        if (m_isBusy) return;
        m_actionRequested(*this, box_value(L"LaunchSaved"));
    }

    void QuickLaunchViewModel::RequestDelete()
    {
        if (m_isBusy) return;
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
