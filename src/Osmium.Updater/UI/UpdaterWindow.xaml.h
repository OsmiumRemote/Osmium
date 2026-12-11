#pragma once

#ifndef WINRT_IMPORT_MODULE
#define WINRT_IMPORT_MODULE
#endif

import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Markup;
#include "UI/UpdaterWindow.g.h"

namespace winrt::Osmium::Updater::UI::implementation
{
    struct UpdaterWindow : UpdaterWindowT<UpdaterWindow>
    {
        UpdaterWindow();
        winrt::event_token CancelRequested(winrt::Microsoft::UI::Xaml::RoutedEventHandler const& handler) { return cancelRequested_.add(handler); }
        void CancelRequested(winrt::event_token const& token) noexcept { cancelRequested_.remove(token); }
        winrt::event_token RetryRequested(winrt::Microsoft::UI::Xaml::RoutedEventHandler const& handler) { return retryRequested_.add(handler); }
        void RetryRequested(winrt::event_token const& token) noexcept { retryRequested_.remove(token); }

        void SetStatus(winrt::hstring const& value);
        void SetVersion(winrt::hstring const& value);
        void SetProgress(double value);
        void Finish(winrt::hstring const& value);
        void Fail(winrt::hstring const& value);
        void CancelButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void RetryButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void CloseButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    private:
        winrt::event<winrt::Microsoft::UI::Xaml::RoutedEventHandler> cancelRequested_, retryRequested_;
    };
}

namespace winrt::Osmium::Updater::UI::factory_implementation
{
    struct UpdaterWindow : UpdaterWindowT<UpdaterWindow, implementation::UpdaterWindow>
    {
    };
}
