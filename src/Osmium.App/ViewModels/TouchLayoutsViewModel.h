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
        int32_t TouchLayoutModeIndex() const { return m_touchLayoutModeIndex; }
        void TouchLayoutModeIndex(int32_t value);
        hstring TouchLayoutSearch() const { return m_touchLayoutSearch; }
        void TouchLayoutSearch(hstring const& value);
        hstring TouchLayoutStatus() const { return m_touchLayoutStatus; }
        void TouchLayoutStatus(hstring const& value);
        hstring TouchLayoutName() const { return m_touchLayoutName; }
        void TouchLayoutName(hstring const& value);
        Entries Layouts() const { return m_layouts; }
        Entry SelectedLayouts() const { return m_selectedLayouts; }
        void SelectedLayouts(Entry const& value);
        void RequestAction(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args)
        {
            m_actions.RequestAction(sender, args);
        }
        event_token ActionRequested(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler)
        {
            return m_actions.ActionRequested(handler);
        }
        void ActionRequested(event_token const& token) noexcept { m_actions.ActionRequested(token); }
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler) { return m_propertyChanged.add(handler); }
        void PropertyChanged(event_token const& token) noexcept { m_propertyChanged.remove(token); }

    private:
        int32_t m_touchLayoutModeIndex{};
        hstring m_touchLayoutSearch{}, m_touchLayoutName{};
        hstring m_touchLayoutStatus{};
        winrt::Osmium::ViewModels::PageActionViewModel m_actions;
        Entries m_layouts{single_threaded_observable_vector<Entry>()};
        Entry m_selectedLayouts{nullptr};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct TouchLayoutsViewModel : TouchLayoutsViewModelT<TouchLayoutsViewModel, implementation::TouchLayoutsViewModel> {};
}
