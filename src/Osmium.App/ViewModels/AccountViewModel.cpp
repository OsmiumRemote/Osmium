#include "ViewModels/AccountViewModel.h"
#if __has_include("ViewModels/AccountViewModel.g.cpp")
#include "ViewModels/AccountViewModel.g.cpp"
#endif

namespace winrt::Osmium::ViewModels::implementation
{
    void AccountViewModel::SelectedLoginKeys(Entry const& value)
    {
        if (selectedLoginKeys_ == value) return;
        selectedLoginKeys_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SelectedLoginKeys"});
    }

    void AccountViewModel::SelectedBlacklist(Entry const& value)
    {
        if (selectedBlacklist_ == value) return;
        selectedBlacklist_ = value;
        propertyChanged_(*this, Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{L"SelectedBlacklist"});
    }
}
