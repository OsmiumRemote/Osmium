#pragma once

import std;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;

#include "UI/Xaml/View/Windows/ServerAnnouncementWindow.g.h"

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    struct ServerAnnouncementWindow : ServerAnnouncementWindowT<ServerAnnouncementWindow>
    {
        void Configure(hstring const& title, hstring const& message, bool important, int32_t closeDelaySeconds, Microsoft::UI::Xaml::ElementTheme theme);
        bool CompletedByUser() const noexcept;
        void ForceClose();
        void CloseButton_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        int RemainingSeconds() const noexcept;
        void UpdateCountdown();

        std::chrono::steady_clock::time_point deadline_{};
        Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{ nullptr };
        bool hadCountdown_{};
        bool completedByUser_{};
        bool forceClosing_{};
    };
}

namespace winrt::Osmium::UI::Xaml::View::Windows::factory_implementation
{
    struct ServerAnnouncementWindow : ServerAnnouncementWindowT<ServerAnnouncementWindow, implementation::ServerAnnouncementWindow> {};
}
