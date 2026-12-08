#include "ViewModels/TouchLayoutsViewModel.h"
#if __has_include("ViewModels/TouchLayoutsViewModel.g.cpp")
#include "ViewModels/TouchLayoutsViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    void TouchLayoutsViewModel::SelectedLayouts(Entry const& value)
    {
        if (selectedLayouts_ == value) return;
        selectedLayouts_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SelectedLayouts"});
    }
}
