#include "XamlWorkaround.h"
#include "ViewModels/FileTransferJobRow.h"
#if __has_include("ViewModels/FileTransferJobRow.g.cpp")
#include "ViewModels/FileTransferJobRow.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    FileTransferJobRow::FileTransferJobRow(int64_t id, hstring const& title)
        : m_id(id), m_title(title), m_cancelAction(L"CancelJob:" + std::to_wstring(id)) {}

    void FileTransferJobRow::Update(hstring const& paths, hstring const& metrics, double percent, hstring const& percentText, bool canCancel)
    {
        using Microsoft::UI::Xaml::Data::PropertyChangedEventArgs;
        const auto set = [this](auto& field, auto const& value, wchar_t const* name)
        {
            if (field == value) return;
            field = value;
            m_propertyChanged(*this, PropertyChangedEventArgs{name});
        };
        set(m_paths, paths, L"Paths");
        set(m_metrics, metrics, L"Metrics");
        set(m_percent, percent, L"Percent");
        set(m_percentText, percentText, L"PercentText");
        set(m_cancelVisibility, canCancel ? Microsoft::UI::Xaml::Visibility::Visible : Microsoft::UI::Xaml::Visibility::Collapsed, L"CancelVisibility");
    }
}
