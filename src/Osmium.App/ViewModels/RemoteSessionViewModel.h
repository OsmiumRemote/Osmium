#pragma once

import winrt.base;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Data;
#include "ViewModels/RemoteSessionViewModel.g.h"

namespace winrt::Osmium::ViewModels::implementation
{
    struct RemoteSessionViewModel : RemoteSessionViewModelT<RemoteSessionViewModel>
    {
        RemoteSessionViewModel() = default;
        hstring StatusText() const { return statusText_; }
        void StatusText(hstring const& value);
        hstring StatsText() const { return statsText_; }
        void StatsText(hstring const& value);
        hstring HostTitle() const { return hostTitle_; }
        void HostTitle(hstring const& value);
        hstring VolumeLabel() const { return volumeLabel_; }
        void VolumeLabel(hstring const& value);
        bool Waiting() const noexcept { return waiting_; }
        void Waiting(bool value);
        bool ShowStats() const noexcept { return showStats_; }
        void ShowStats(bool value);
        bool Muted() const noexcept { return muted_; }
        void Muted(bool value);
        bool InputEnabled() const noexcept { return inputEnabled_; }
        void InputEnabled(bool value);
        double Volume() const noexcept { return volume_; }
        void Volume(double value);
        Microsoft::UI::Xaml::Visibility WaitingVisibility() const noexcept;
        Microsoft::UI::Xaml::Visibility StatsVisibility() const noexcept;
        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void Notify(hstring const& name);
        hstring statusText_{L"Waiting for video"};
        hstring statsText_;
        hstring hostTitle_;
        hstring volumeLabel_{L"100%"};
        bool waiting_{true};
        bool showStats_{true};
        bool muted_{false};
        bool inputEnabled_{true};
        double volume_{100};
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> propertyChanged_;
    };
}

namespace winrt::Osmium::ViewModels::factory_implementation
{
    struct RemoteSessionViewModel : RemoteSessionViewModelT<RemoteSessionViewModel, implementation::RemoteSessionViewModel> {};
}
