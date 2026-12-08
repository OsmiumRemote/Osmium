#pragma once

import winrt_base;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/FileTransferJobRow.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct FileTransferJobRow : FileTransferJobRowT<FileTransferJobRow>
    {
        FileTransferJobRow(int64_t id, hstring const& title);
        int64_t Id() const noexcept { return m_id; }
        hstring Title() const { return m_title; }
        hstring CancelAction() const { return m_cancelAction; }
        hstring Paths() const { return m_paths; }
        hstring Metrics() const { return m_metrics; }
        double Percent() const noexcept { return m_percent; }
        hstring PercentText() const { return m_percentText; }
        Microsoft::UI::Xaml::Visibility CancelVisibility() const noexcept { return m_cancelVisibility; }
        void Update(hstring const& paths, hstring const& metrics, double percent, hstring const& percentText, bool canCancel);
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler) { return m_propertyChanged.add(handler); }
        void PropertyChanged(event_token const& token) noexcept { m_propertyChanged.remove(token); }

    private:
        int64_t m_id;
        hstring m_title, m_cancelAction, m_paths, m_metrics, m_percentText;
        double m_percent{};
        Microsoft::UI::Xaml::Visibility m_cancelVisibility{Microsoft::UI::Xaml::Visibility::Collapsed};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct FileTransferJobRow : FileTransferJobRowT<FileTransferJobRow, implementation::FileTransferJobRow> {};
}
