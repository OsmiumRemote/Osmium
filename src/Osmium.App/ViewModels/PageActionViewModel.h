#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
#include "ViewModels/PageActionViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct PageActionViewModel : PageActionViewModelT<PageActionViewModel>
    {
        PageActionViewModel() = default;
        void RequestAction(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void RequestNamedAction(hstring const& action);
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void ActionRequested(event_token const& token) noexcept;

    private:
        event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> m_actionRequested;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct PageActionViewModel : PageActionViewModelT<PageActionViewModel, implementation::PageActionViewModel> {};
}
