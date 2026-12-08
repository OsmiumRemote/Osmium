#include "XamlWorkaround.h"
#include "ViewModels/TouchLayoutsViewModel.h"
#if __has_include("ViewModels/TouchLayoutsViewModel.g.cpp")
#include "ViewModels/TouchLayoutsViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    void TouchLayoutsViewModel::TouchLayoutModeIndex(int32_t value)
    {
        if (touchLayoutModeIndex_ == value) return;
        touchLayoutModeIndex_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TouchLayoutModeIndex"});
    }

    void TouchLayoutsViewModel::TouchLayoutSearch(hstring const& value)
    {
        if (touchLayoutSearch_ == value) return;
        touchLayoutSearch_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TouchLayoutSearch"});
    }

    void TouchLayoutsViewModel::TouchLayoutStatus(hstring const& value)
    {
        if (touchLayoutStatus_ == value) return;
        touchLayoutStatus_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"TouchLayoutStatus"});
    }

    void TouchLayoutsViewModel::SelectedLayouts(Entry const& value)
    {
        if (selectedLayouts_ == value) return;
        selectedLayouts_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SelectedLayouts"});
    }
}
