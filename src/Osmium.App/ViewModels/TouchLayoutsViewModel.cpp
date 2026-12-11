#include "XamlWorkaround.h"
#include "ViewModels/TouchLayoutsViewModel.h"
#if __has_include("ViewModels/TouchLayoutsViewModel.g.cpp")
#include "ViewModels/TouchLayoutsViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    void TouchLayoutsViewModel::TouchLayoutModeIndex(int32_t value)
    {
        if (m_touchLayoutModeIndex == value) return;
        m_touchLayoutModeIndex = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TouchLayoutModeIndex"});
    }

    void TouchLayoutsViewModel::TouchLayoutSearch(hstring const& value)
    {
        if (m_touchLayoutSearch == value) return;
        m_touchLayoutSearch = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TouchLayoutSearch"});
    }

    void TouchLayoutsViewModel::TouchLayoutStatus(hstring const& value)
    {
        if (m_touchLayoutStatus == value) return;
        m_touchLayoutStatus = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TouchLayoutStatus"});
    }

    void TouchLayoutsViewModel::TouchLayoutName(hstring const& value)
    {
        if (m_touchLayoutName == value) return;
        m_touchLayoutName = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TouchLayoutName"});
    }

    void TouchLayoutsViewModel::SelectedLayouts(Entry const& value)
    {
        if (m_selectedLayouts == value) return;
        m_selectedLayouts = value;
        m_propertyChanged(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SelectedLayouts"});
    }
}
