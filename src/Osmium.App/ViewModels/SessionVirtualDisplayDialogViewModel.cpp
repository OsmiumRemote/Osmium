#include "XamlWorkaround.h"
#include "ViewModels/SessionVirtualDisplayDialogViewModel.h"
#if __has_include("ViewModels/SessionVirtualDisplayDialogViewModel.g.cpp")
#include "ViewModels/SessionVirtualDisplayDialogViewModel.g.cpp"
#endif

import std;

namespace winrt::Osmium::ViewModels::implementation
{
    SessionVirtualDisplayDialogViewModel::SessionVirtualDisplayDialogViewModel(
        std::int32_t width, std::int32_t height, std::int32_t refreshRate, bool showAdjustmentHint) noexcept
        : m_width(width), m_height(height), m_refreshRate(refreshRate), m_showAdjustmentHint(showAdjustmentHint)
    {
    }

    void SessionVirtualDisplayDialogViewModel::Notify(wchar_t const* propertyName)
    {
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{ propertyName });
    }

    void SessionVirtualDisplayDialogViewModel::Width(double value)
    {
        if (m_width == value || (std::isnan(m_width) && std::isnan(value))) return;
        m_width = value;
        Notify(L"Width");
        Notify(L"IsValid");
    }

    void SessionVirtualDisplayDialogViewModel::Height(double value)
    {
        if (m_height == value || (std::isnan(m_height) && std::isnan(value))) return;
        m_height = value;
        Notify(L"Height");
        Notify(L"IsValid");
    }

    void SessionVirtualDisplayDialogViewModel::RefreshRate(double value)
    {
        if (m_refreshRate == value || (std::isnan(m_refreshRate) && std::isnan(value))) return;
        m_refreshRate = value;
        Notify(L"RefreshRate");
        Notify(L"IsValid");
    }

    void SessionVirtualDisplayDialogViewModel::ShowValidationError(bool value)
    {
        if (m_showValidationError == value) return;
        m_showValidationError = value;
        Notify(L"ShowValidationError");
    }

    bool SessionVirtualDisplayDialogViewModel::IsValid() const noexcept
    {
        // Preserve the legacy virtual-display mode limits here so XAML only binds values and renders validation state.
        // 显示模式范围与偶数分辨率规则属于校验逻辑；XAML 只绑定值并显示错误提示。
        return std::isfinite(m_width) && std::isfinite(m_height) && std::isfinite(m_refreshRate) &&
            std::min(m_width, m_height) >= 320 && std::min(m_width, m_height) <= 2160 &&
            std::max(m_width, m_height) <= 3840 && std::fmod(m_width, 2.0) == 0 &&
            std::fmod(m_height, 2.0) == 0 && m_refreshRate >= 30 && m_refreshRate <= 240 &&
            std::trunc(m_refreshRate) == m_refreshRate;
    }

    Microsoft::UI::Xaml::Visibility SessionVirtualDisplayDialogViewModel::AdjustmentHintVisibility() const noexcept
    {
        return m_showAdjustmentHint ? Microsoft::UI::Xaml::Visibility::Visible : Microsoft::UI::Xaml::Visibility::Collapsed;
    }

    winrt::event_token SessionVirtualDisplayDialogViewModel::PropertyChanged(
        Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler)
    {
        return m_propertyChanged.add(handler);
    }

    void SessionVirtualDisplayDialogViewModel::PropertyChanged(winrt::event_token const& token) noexcept
    {
        m_propertyChanged.remove(token);
    }
}
