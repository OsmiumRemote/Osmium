#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/TouchLayoutsViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct TouchLayoutsViewModel : TouchLayoutsViewModelT<TouchLayoutsViewModel>
    {
        using Entry = winrt::Osmium::ViewModels::ListEntry;
        using Entries = Windows::Foundation::Collections::IObservableVector<Entry>;
        using Strings = Windows::Foundation::Collections::IObservableVector<hstring>;

        TouchLayoutsViewModel() = default;
        int32_t TouchLayoutModeIndex() const { return touchLayoutModeIndex_; }
        void TouchLayoutModeIndex(int32_t value);
        hstring TouchLayoutSearch() const { return touchLayoutSearch_; }
        void TouchLayoutSearch(hstring const& value);
        hstring TouchLayoutStatus() const { return touchLayoutStatus_; }
        void TouchLayoutStatus(hstring const& value);
        Entries Layouts() const { return layouts_; }
        Entry SelectedLayouts() const { return selectedLayouts_; }
        void SelectedLayouts(Entry const& value);
        void RequestAction(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args)
        {
            actions_.RequestAction(sender, args);
        }
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler)
        {
            return actions_.ActionRequested(handler);
        }
        void ActionRequested(event_token const& token) noexcept { actions_.ActionRequested(token); }
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler) { return propertyChanged_.add(handler); }
        void PropertyChanged(event_token const& token) noexcept { propertyChanged_.remove(token); }

    private:
        int32_t touchLayoutModeIndex_{};
        hstring touchLayoutSearch_{};
        hstring touchLayoutStatus_{};
        winrt::Osmium::ViewModels::PageActionViewModel actions_;
        Entries layouts_{single_threaded_observable_vector<Entry>()};
        Entry selectedLayouts_{nullptr};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct TouchLayoutsViewModel : TouchLayoutsViewModelT<TouchLayoutsViewModel, implementation::TouchLayoutsViewModel> {};
}
