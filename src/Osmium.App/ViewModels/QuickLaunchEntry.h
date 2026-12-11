#pragma once

import winrt_base;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
import winrt.Microsoft.UI.Xaml.Media;
#include "ViewModels/QuickLaunchEntry.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct QuickLaunchEntry : QuickLaunchEntryT<QuickLaunchEntry>
    {
        QuickLaunchEntry(hstring const& id, hstring const& deviceId, hstring const& name, hstring const& path, hstring const& displayText, bool directory)
            : m_id(id), m_deviceId(deviceId), m_name(name), m_path(path), m_displayText(displayText), m_directory(directory) {}
        hstring Id() const { return m_id; }
        hstring DeviceId() const { return m_deviceId; }
        hstring Name() const { return m_name; }
        hstring Path() const { return m_path; }
        hstring DisplayText() const { return m_displayText; }
        hstring IconData() const { return m_iconData; }
        void IconData(hstring const& value);
        hstring DeviceLabel() const { return m_deviceLabel; }
        void DeviceLabel(hstring const& value);
        Microsoft::UI::Xaml::Media::ImageSource IconSource() const { return m_iconSource; }
        void IconSource(Microsoft::UI::Xaml::Media::ImageSource const& value);
        bool IsCacheLost() const noexcept { return !m_isCached && !m_isOnline; }
        double TileOpacity() const noexcept { return IsDimmed() ? 0.68 : 1.0; }
        Microsoft::UI::Xaml::Visibility UnavailableDotVisibility() const noexcept
        {
            return !m_isOnline || !m_allowQuickLaunch ? Microsoft::UI::Xaml::Visibility::Visible : Microsoft::UI::Xaml::Visibility::Collapsed;
        }
        Microsoft::UI::Xaml::Visibility BusyDotVisibility() const noexcept
        {
            return m_isOnline && m_allowQuickLaunch && m_isBusy ? Microsoft::UI::Xaml::Visibility::Visible : Microsoft::UI::Xaml::Visibility::Collapsed;
        }
        Microsoft::UI::Xaml::Visibility ReadyDotVisibility() const noexcept
        {
            return m_isOnline && m_allowQuickLaunch && !m_isBusy ? Microsoft::UI::Xaml::Visibility::Visible : Microsoft::UI::Xaml::Visibility::Collapsed;
        }
        Microsoft::UI::Xaml::Visibility LocalLaunchMenuVisibility() const noexcept
        {
            return m_isLocal ? Microsoft::UI::Xaml::Visibility::Visible : Microsoft::UI::Xaml::Visibility::Collapsed;
        }
        Microsoft::UI::Xaml::Visibility RemoteLaunchMenuVisibility() const noexcept
        {
            return m_isLocal ? Microsoft::UI::Xaml::Visibility::Collapsed : Microsoft::UI::Xaml::Visibility::Visible;
        }
        hstring ToolTipText() const;
        void SetDeviceStatus(bool isLocal, bool isCached, bool isOnline, bool allowQuickLaunch, bool allowRemote, bool isBusy);
        bool IsDirectory() const noexcept { return m_directory; }
        Microsoft::UI::Xaml::Visibility FolderIconVisibility() const noexcept
        {
            return m_directory ? Microsoft::UI::Xaml::Visibility::Visible : Microsoft::UI::Xaml::Visibility::Collapsed;
        }
        Microsoft::UI::Xaml::Visibility ApplicationIconVisibility() const noexcept
        {
            return m_directory ? Microsoft::UI::Xaml::Visibility::Collapsed : Microsoft::UI::Xaml::Visibility::Visible;
        }
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;
    private:
        void Notify(hstring const& propertyName);
        // Keep the legacy cache-lost presentation separate from ordinary offline or busy dimming.
        // 缓存状态（cache state）和在线状态分别建模，离线且缓存丢失时仍需显示灰度图标。
        bool IsReady() const noexcept { return m_isOnline && m_allowQuickLaunch && (m_isLocal || (m_allowRemote && !m_isBusy)); }
        bool IsDimmed() const noexcept { return !IsCacheLost() && !IsReady(); }
        hstring m_id, m_deviceId, m_name, m_path, m_displayText, m_iconData, m_deviceLabel;
        Microsoft::UI::Xaml::Media::ImageSource m_iconSource{ nullptr };
        bool m_directory{}, m_isLocal{}, m_isCached{}, m_isOnline{}, m_allowQuickLaunch{}, m_allowRemote{}, m_isBusy{};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct QuickLaunchEntry : QuickLaunchEntryT<QuickLaunchEntry, implementation::QuickLaunchEntry> {};
}
