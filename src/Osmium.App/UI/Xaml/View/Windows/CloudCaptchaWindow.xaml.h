#pragma once

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Data;
import winrt.Microsoft.Web.WebView2.Core;

#include "UI/Xaml/View/Windows/CloudCaptchaWindow.g.h"

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    struct CloudCaptchaWindow : CloudCaptchaWindowT<CloudCaptchaWindow>
    {
        CloudCaptchaWindow();
        winrt::hstring Caption() const;
        winrt::hstring StatusText() const;
        winrt::hstring OpenBrowserText() const;
        bool IsLoading() const noexcept;
        Microsoft::UI::Xaml::ElementTheme WindowTheme() const noexcept;
        Microsoft::UI::Xaml::Visibility TitleBarVisibility() const;
        void Configure(winrt::Windows::Foundation::Uri const& captchaUri, Microsoft::UI::Xaml::ElementTheme theme);
        void UpdateTheme(Microsoft::UI::Xaml::ElementTheme theme);
        winrt::event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(winrt::event_token const& token) noexcept;
        winrt::event_token ResultNotification(winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable> const& handler);
        void ResultNotification(winrt::event_token const& token) noexcept;
        void CaptchaWebView_Loaded(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        winrt::fire_and_forget OnOpenInBrowserClick(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        winrt::fire_and_forget InitializeAsync();
        bool IsAllowedNavigationUri(winrt::Windows::Foundation::Uri const& uri) const;
        void OnNavigationStarting(Microsoft::Web::WebView2::Core::CoreWebView2NavigationStartingEventArgs const& args);
        void SetStatus(std::wstring_view key, bool loading);
        void UpdateImmersiveFrameTheme();
        void Notify(winrt::hstring const& name);
        winrt::Windows::Foundation::Uri m_captchaUri{nullptr};
        winrt::hstring m_status;
        Microsoft::UI::Xaml::ElementTheme m_theme{Microsoft::UI::Xaml::ElementTheme::Default};
        winrt::event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
        winrt::event<winrt::Windows::Foundation::EventHandler<winrt::Windows::Foundation::IInspectable>> m_resultNotification;
        bool m_initializationStarted{};
        bool m_loading{true};
        bool m_closed{};
        bool m_notified{};
    };
}

namespace winrt::Osmium::UI::Xaml::View::Windows::factory_implementation
{
    struct CloudCaptchaWindow : CloudCaptchaWindowT<CloudCaptchaWindow, implementation::CloudCaptchaWindow> {};
}
