#include "XamlWorkaround.h"
#include "ViewModels/QuickLaunchEntry.h"
#if __has_include("ViewModels/QuickLaunchEntry.g.cpp")
#include "ViewModels/QuickLaunchEntry.g.cpp"
#endif

import winrt.Microsoft.UI.Xaml.Data;
import std;

namespace winrt::Osmium::ViewModels::implementation
{
    void QuickLaunchEntry::Notify(hstring const& propertyName)
    {
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{ propertyName });
    }

    void QuickLaunchEntry::IconData(hstring const& value)
    {
        if (m_iconData == value) return;
        m_iconData = value;
        Notify(L"IconData");
    }

    void QuickLaunchEntry::DeviceLabel(hstring const& value)
    {
        if (m_deviceLabel == value) return;
        m_deviceLabel = value;
        Notify(L"DeviceLabel");
        Notify(L"ToolTipText");
    }

    void QuickLaunchEntry::IconSource(Microsoft::UI::Xaml::Media::ImageSource const& value)
    {
        if (m_iconSource == value) return;
        m_iconSource = value;
        Notify(L"IconSource");
    }

    hstring QuickLaunchEntry::ToolTipText() const
    {
        std::wstring text(m_name.c_str(), m_name.size());
        text += L'\n';
        text.append(m_deviceLabel.c_str(), m_deviceLabel.size());
        text += L'\n';
        text.append(m_path.c_str(), m_path.size());
        return hstring(text);
    }

    void QuickLaunchEntry::SetDeviceStatus(bool isLocal, bool isCached, bool isOnline, bool allowQuickLaunch, bool allowRemote, bool isBusy)
    {
        const auto wasLocal = m_isLocal;
        const auto wasCacheLost = IsCacheLost();
        const auto wasDimmed = IsDimmed();
        const auto wasUnavailable = UnavailableDotVisibility();
        const auto wasBusy = BusyDotVisibility();
        const auto wasReadyDot = ReadyDotVisibility();

        m_isLocal = isLocal;
        m_isCached = isCached;
        m_isOnline = isOnline;
        m_allowQuickLaunch = allowQuickLaunch;
        m_allowRemote = allowRemote;
        m_isBusy = isBusy;

        if (wasLocal != m_isLocal)
        {
            Notify(L"LocalLaunchMenuVisibility");
            Notify(L"RemoteLaunchMenuVisibility");
        }
        if (wasCacheLost != IsCacheLost()) Notify(L"IsCacheLost");
        if (wasDimmed != IsDimmed())
        {
            Notify(L"IsDimmed");
            Notify(L"TileOpacity");
        }
        if (wasUnavailable != UnavailableDotVisibility()) Notify(L"UnavailableDotVisibility");
        if (wasBusy != BusyDotVisibility()) Notify(L"BusyDotVisibility");
        if (wasReadyDot != ReadyDotVisibility()) Notify(L"ReadyDotVisibility");
    }

    event_token QuickLaunchEntry::PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler)
    {
        return m_propertyChanged.add(handler);
    }

    void QuickLaunchEntry::PropertyChanged(event_token const& token) noexcept
    {
        m_propertyChanged.remove(token);
    }
}

