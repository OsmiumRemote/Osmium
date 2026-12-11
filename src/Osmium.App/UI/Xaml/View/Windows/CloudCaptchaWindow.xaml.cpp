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
import Osmium.UI.Xaml.Services.WindowThemeService;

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
        : m_status(::Osmium::Core::LocalizationService::GetString(L"Acc_CaptchaHint"))
    {
        InitializeComponent();
        Title(Caption());
        RootGrid().ActualThemeChanged([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get()) self->UpdateImmersiveFrameTheme();
        });
        Closed([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get()) self->m_closed = true;
        });
    }

    winrt::hstring CloudCaptchaWindow::Caption() const
    {
        return winrt::hstring(::Osmium::Core::LocalizationService::GetString(L"Acc_CaptchaWindowTitle"));
    }

    winrt::hstring CloudCaptchaWindow::StatusText() const { return m_status; }

    winrt::hstring CloudCaptchaWindow::OpenBrowserText() const
    {
        return winrt::hstring(::Osmium::Core::LocalizationService::GetString(L"Acc_CaptchaOpenBrowser"));
    }

    bool CloudCaptchaWindow::IsLoading() const noexcept { return m_loading; }
    ElementTheme CloudCaptchaWindow::WindowTheme() const noexcept { return m_theme; }

    Visibility CloudCaptchaWindow::TitleBarVisibility() const
    {
        return ExtendsContentIntoTitleBar() ? Visibility::Visible : Visibility::Collapsed;
    }

    winrt::event_token CloudCaptchaWindow::PropertyChanged(PropertyChangedEventHandler const& handler)
    {
        return m_propertyChanged.add(handler);
    }

    void CloudCaptchaWindow::PropertyChanged(winrt::event_token const& token) noexcept { m_propertyChanged.remove(token); }

    winrt::event_token CloudCaptchaWindow::ResultNotification(EventHandler<IInspectable> const& handler)
    {
        return m_resultNotification.add(handler);
    }

    void CloudCaptchaWindow::ResultNotification(winrt::event_token const& token) noexcept { m_resultNotification.remove(token); }

    void CloudCaptchaWindow::Notify(winrt::hstring const& name)
    {
        m_propertyChanged(*this, PropertyChangedEventArgs{name});
    }

    void CloudCaptchaWindow::SetStatus(std::wstring_view key, bool loading)
    {
        m_status = winrt::hstring(::Osmium::Core::LocalizationService::GetString(key));
        m_loading = loading;
        Notify(L"StatusText");
        Notify(L"IsLoading");
    }

    void CloudCaptchaWindow::Configure(Uri const& captchaUri, ElementTheme theme)
    {
        if (!captchaUri || Lower(captchaUri.SchemeName()) != L"https")
            throw winrt::hresult_invalid_argument(L"Captcha URL must use HTTPS");
        m_captchaUri = captchaUri;
        ExtendsContentIntoTitleBar(true);
        SetTitleBar(AppTitleBar());
        Notify(L"TitleBarVisibility");
        const auto appWindow = AppWindow();
        const auto icon = ::Osmium::Core::ExecutableDirectory() / L"osmium.ico";
        if (std::filesystem::exists(icon)) appWindow.SetIcon(icon.native());
        ::Osmium::Core::ResizeWindowWithDpi(appWindow, *this, 480, 560);
        ::Osmium::Core::CenterWindowOnScreen(appWindow, 480, 560);
        try { SystemBackdrop(Media::MicaBackdrop{}); }
        catch (winrt::hresult_error const&) {}
        UpdateTheme(theme);
        if (CaptchaWebView().IsLoaded()) CaptchaWebView_Loaded(nullptr, nullptr);
    }

    void CloudCaptchaWindow::UpdateTheme(ElementTheme theme)
    {
        if (m_closed) return;
        m_theme = theme;
        Notify(L"WindowTheme");
        ::Osmium::UI::Xaml::Services::WindowThemeService::Apply(
            get_strong().as<winrt::Microsoft::UI::Xaml::Window>(), theme);
        UpdateImmersiveFrameTheme();
    }

    void CloudCaptchaWindow::UpdateImmersiveFrameTheme()
    {
        if (m_closed) return;
        const auto appWindow = AppWindow();
        if (!appWindow) return;
        const auto hwnd = Microsoft::UI::GetWindowFromWindowId(appWindow.Id());
        // ActualTheme is the resolved XAML theme; Application::RequestedTheme does not represent a per-window System choice.
        ::Osmium::Core::ApplyImmersiveWindowFrame(
            reinterpret_cast<void*>(hwnd), RootGrid().ActualTheme() == ElementTheme::Dark);
    }

    void CloudCaptchaWindow::CaptchaWebView_Loaded(IInspectable const&, RoutedEventArgs const&)
    {
        if (m_initializationStarted || m_closed || !m_captchaUri) return;
        m_initializationStarted = true;
        InitializeAsync();
    }

    winrt::fire_and_forget CloudCaptchaWindow::InitializeAsync()
    {
        auto lifetime = get_strong();
        try
        {
            co_await CaptchaWebView().EnsureCoreWebView2Async();
            if (m_closed) co_return;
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
                if (auto self = weak.get(); self && !self->m_closed)
                {
                    self->m_loading = false;
                    self->Notify(L"IsLoading");
                }
            });
            CaptchaWebView().Source(m_captchaUri);
        }
        catch (...)
        {
            if (!m_closed) SetStatus(L"Acc_CaptchaLoadError", false);
        }
    }

    bool CloudCaptchaWindow::IsAllowedNavigationUri(Uri const& uri) const
    {
        if (!uri || !m_captchaUri) return false;
        if (Lower(uri.AbsoluteUri()) == L"about:blank") return true;
        if (Lower(uri.SchemeName()) != L"https") return false;
        if (SameOrigin(uri, m_captchaUri)) return true;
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
        if (!SameOrigin(target, m_captchaUri)) return;
        if (Lower(target.Path()).ends_with(L"/submit"))
        {
            SetStatus(L"Acc_CaptchaSubmitting", true);
            return;
        }
        if (target.Path() == L"/api/auth/result")
        {
            args.Cancel(true);
            SetStatus(L"Acc_CaptchaSubmitting", true);
            if (!m_notified && !m_closed)
            {
                m_notified = true;
                m_resultNotification(*this, nullptr);
            }
        }
    }

    winrt::fire_and_forget CloudCaptchaWindow::OnOpenInBrowserClick(IInspectable const&, RoutedEventArgs const&)
    {
        auto lifetime = get_strong();
        try
        {
            if (m_captchaUri && (co_await winrt::Windows::System::Launcher::LaunchUriAsync(m_captchaUri)))
                if (!m_closed) SetStatus(L"Acc_CaptchaBrowserOpened", m_loading);
        }
        catch (...) {}
    }
}
