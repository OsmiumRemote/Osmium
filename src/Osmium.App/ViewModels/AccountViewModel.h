#pragma once

import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Foundation.Collections;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/AccountViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct AccountViewModel : AccountViewModelT<AccountViewModel>
    {
        using Entry = winrt::Osmium::ViewModels::ListEntry;
        using Entries = Windows::Foundation::Collections::IObservableVector<Entry>;
        using Strings = Windows::Foundation::Collections::IObservableVector<hstring>;

        AccountViewModel() = default;
        Entries LoginKeys() const { return loginKeys_; }
        Entry SelectedLoginKeys() const { return selectedLoginKeys_; }
        void SelectedLoginKeys(Entry const& value);
        Entries Blacklist() const { return blacklist_; }
        Entry SelectedBlacklist() const { return selectedBlacklist_; }
        void SelectedBlacklist(Entry const& value);
        Strings LoginHistory() const { return loginHistory_; }
        Strings RemoteHistory() const { return remoteHistory_; }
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
        winrt::Osmium::ViewModels::PageActionViewModel actions_;
        Entries loginKeys_{single_threaded_observable_vector<Entry>()};
        Entry selectedLoginKeys_{nullptr};
        Entries blacklist_{single_threaded_observable_vector<Entry>()};
        Entry selectedBlacklist_{nullptr};
        Strings loginHistory_{single_threaded_observable_vector<hstring>()};
        Strings remoteHistory_{single_threaded_observable_vector<hstring>()};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct AccountViewModel : AccountViewModelT<AccountViewModel, implementation::AccountViewModel> {};
}
