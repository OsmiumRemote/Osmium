#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/CloudCaptchaWindow.xaml.h"
#include "Generated Files/UI/Xaml/View/Windows/CloudCaptchaWindow.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Windows/CloudCaptchaWindow.g.cpp")
#include "UI/Xaml/View/Windows/CloudCaptchaWindow.g.cpp"
#endif

import winrtplus.Microsoft.UI.Interop;
import winrt.Microsoft.UI;
import winrt.Microsoft.UI.Windowing;
import winrt.Microsoft.UI.Xaml.Media;
import winrt.Windows.System;
import Osmium.Core.Engine;
import Osmium.Core.ImmersiveWindowService;
import Osmium.Core.LocalizationService;
import Osmium.Core.WindowManagerService;

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Data;
    using namespace winrt::Windows::Foundation;

    namespace
    {
        std::wstring Lower(winrt::hstring const& value)
        {
            std::wstring result(value);
            std::ranges::transform(result, result.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
            return result;
        }

        bool SameOrigin(Uri const& left, Uri const& right)
        {
            return Lower(left.SchemeName()) == Lower(right.SchemeName()) &&
                Lower(left.Host()) == Lower(right.Host()) && left.Port() == right.Port();
        }
    }

    CloudCaptchaWindow::CloudCaptchaWindow()
        : status_(::Osmium::Core::LocalizationService::GetString(L"Acc_CaptchaHint"))
    {
        InitializeComponent();
        Title(Caption());
        Closed([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get()) self->closed_ = true;
        });
    }

    winrt::hstring CloudCaptchaWindow::Caption() const
    {
        return winrt::hstring(::Osmium::Core::LocalizationService::GetString(L"Acc_CaptchaWindowTitle"));
    }

    winrt::hstring CloudCaptchaWindow::StatusText() const { return status_; }

    winrt::hstring CloudCaptchaWindow::OpenBrowserText() const
    {
        return winrt::hstring(::Osmium::Core::LocalizationService::GetString(L"Acc_CaptchaOpenBrowser"));
    }

    bool CloudCaptchaWindow::IsLoading() const noexcept { return loading_; }
    ElementTheme CloudCaptchaWindow::WindowTheme() const noexcept { return theme_; }

    Visibility CloudCaptchaWindow::TitleBarVisibility() const
    {
        return ExtendsContentIntoTitleBar() ? Visibility::Visible : Visibility::Collapsed;
    }

    winrt::event_token CloudCaptchaWindow::PropertyChanged(PropertyChangedEventHandler const& handler)
    {
        return propertyChanged_.add(handler);
    }

    void CloudCaptchaWindow::PropertyChanged(winrt::event_token const& token) noexcept { propertyChanged_.remove(token); }

    winrt::event_token CloudCaptchaWindow::ResultNotification(EventHandler<IInspectable> const& handler)
    {
        return resultNotification_.add(handler);
    }

    void CloudCaptchaWindow::ResultNotification(winrt::event_token const& token) noexcept { resultNotification_.remove(token); }

    void CloudCaptchaWindow::Notify(winrt::hstring const& name)
    {
        propertyChanged_(*this, PropertyChangedEventArgs{name});
    }

    void CloudCaptchaWindow::SetStatus(std::wstring_view key, bool loading)
    {
        status_ = winrt::hstring(::Osmium::Core::LocalizationService::GetString(key));
        loading_ = loading;
        Notify(L"StatusText");
        Notify(L"IsLoading");
    }

    void CloudCaptchaWindow::Configure(Uri const& captchaUri, ElementTheme theme)
    {
        if (!captchaUri || Lower(captchaUri.SchemeName()) != L"https")
            throw winrt::hresult_invalid_argument(L"Captcha URL must use HTTPS");
        captchaUri_ = captchaUri;
        theme_ = theme;
        Notify(L"WindowTheme");

        ::Osmium::Core::SetCustomTitleBar(*this, AppTitleBar());
        Notify(L"TitleBarVisibility");
        const auto appWindow = AppWindow();
        const auto icon = ::Osmium::Core::ExecutableDirectory() / L"osmium.ico";
        if (std::filesystem::exists(icon)) appWindow.SetIcon(icon.native());
        ::Osmium::Core::ResizeWindowWithDpi(appWindow, *this, 480, 560);
        ::Osmium::Core::CenterWindowOnScreen(appWindow, 480, 560);
        try { SystemBackdrop(Media::MicaBackdrop{}); }
        catch (winrt::hresult_error const&) {}
        const bool dark = theme == ElementTheme::Dark ||
            (theme == ElementTheme::Default && Application::Current().RequestedTheme() == ApplicationTheme::Dark);
        const auto hwnd = Microsoft::UI::GetWindowFromWindowId(appWindow.Id());
        ::Osmium::Core::ApplyImmersiveWindowFrame(reinterpret_cast<void*>(hwnd), dark);
        if (CaptchaWebView().IsLoaded()) CaptchaWebView_Loaded(nullptr, nullptr);
    }

    void CloudCaptchaWindow::CaptchaWebView_Loaded(IInspectable const&, RoutedEventArgs const&)
    {
        if (initializationStarted_ || closed_ || !captchaUri_) return;
        initializationStarted_ = true;
        InitializeAsync();
    }

    winrt::fire_and_forget CloudCaptchaWindow::InitializeAsync()
    {
        auto lifetime = get_strong();
        try
        {
            co_await CaptchaWebView().EnsureCoreWebView2Async();
            if (closed_) co_return;
            auto core = CaptchaWebView().CoreWebView2();
            auto settings = core.Settings();
            settings.AreDefaultContextMenusEnabled(false);
            settings.IsStatusBarEnabled(false);
            settings.AreDevToolsEnabled(false);
            settings.AreBrowserAcceleratorKeysEnabled(false);
            core.NavigationStarting([weak = get_weak()](auto const&, auto const& args)
            {
                if (auto self = weak.get()) self->OnNavigationStarting(args);
            });
            core.NavigationCompleted([weak = get_weak()](auto const&, auto const&)
            {
                if (auto self = weak.get(); self && !self->closed_)
                {
                    self->loading_ = false;
                    self->Notify(L"IsLoading");
                }
            });
            CaptchaWebView().Source(captchaUri_);
        }
        catch (...)
        {
            if (!closed_) SetStatus(L"Acc_CaptchaLoadError", false);
        }
    }

    bool CloudCaptchaWindow::IsAllowedNavigationUri(Uri const& uri) const
    {
        if (!uri || !captchaUri_) return false;
        if (Lower(uri.AbsoluteUri()) == L"about:blank") return true;
        if (Lower(uri.SchemeName()) != L"https") return false;
        if (SameOrigin(uri, captchaUri_)) return true;
        const auto host = Lower(uri.Host());
        for (auto domain : {std::wstring_view(L"geetest.com"), std::wstring_view(L"geevisit.com"), std::wstring_view(L"gsensebot.com")})
            if (host == domain || (host.size() > domain.size() && host.ends_with(domain) && host[host.size() - domain.size() - 1] == L'.'))
                return true;
        return false;
    }

    void CloudCaptchaWindow::OnNavigationStarting(Microsoft::Web::WebView2::Core::CoreWebView2NavigationStartingEventArgs const& args)
    {
        Uri target{nullptr};
        try { target = Uri(args.Uri()); }
        catch (...) { args.Cancel(true); return; }
        if (!IsAllowedNavigationUri(target))
        {
            args.Cancel(true);
            return;
        }
        if (!SameOrigin(target, captchaUri_)) return;
        if (Lower(target.Path()).ends_with(L"/submit"))
        {
            SetStatus(L"Acc_CaptchaSubmitting", true);
            return;
        }
        if (target.Path() == L"/api/auth/result")
        {
            args.Cancel(true);
            SetStatus(L"Acc_CaptchaSubmitting", true);
            if (!notified_ && !closed_)
            {
                notified_ = true;
                resultNotification_(*this, nullptr);
            }
        }
    }

    winrt::fire_and_forget CloudCaptchaWindow::OnOpenInBrowserClick(IInspectable const&, RoutedEventArgs const&)
    {
        auto lifetime = get_strong();
        try
        {
            if (captchaUri_ && (co_await winrt::Windows::System::Launcher::LaunchUriAsync(captchaUri_)))
                if (!closed_) SetStatus(L"Acc_CaptchaBrowserOpened", loading_);
        }
        catch (...) {}
    }
}
