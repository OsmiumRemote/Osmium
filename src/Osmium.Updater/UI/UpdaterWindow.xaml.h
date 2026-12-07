#pragma once

#include "UI/UpdaterWindow.g.h"

namespace winrt::Osmium::Updater::UI::implementation
{
    struct UpdaterWindow : UpdaterWindowT<UpdaterWindow>
    {
        UpdaterWindow();
        void SetStatus(winrt::hstring const& value);
        void SetVersion(winrt::hstring const& value);
        void SetProgress(double value);
        void Finish(winrt::hstring const& value);
        void Fail(winrt::hstring const& value);
        void CancelButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void RetryButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
        void CloseButton_Click(winrt::Windows::Foundation::IInspectable const&, winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    };
}

namespace winrt::Osmium::Updater::UI::factory_implementation
{
    struct UpdaterWindow : UpdaterWindowT<UpdaterWindow, implementation::UpdaterWindow>
    {
    };
}
