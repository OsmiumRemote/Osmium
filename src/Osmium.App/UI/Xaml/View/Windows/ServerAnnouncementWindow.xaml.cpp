#include "XamlWorkaround.h"
#include "UI/Xaml/View/Windows/ServerAnnouncementWindow.xaml.h"
#include "UI/Xaml/View/Windows/ServerAnnouncementWindow.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Windows/ServerAnnouncementWindow.g.cpp")
#include "UI/Xaml/View/Windows/ServerAnnouncementWindow.g.cpp"
#endif

import winrtplus.Microsoft.UI.Interop;
import Osmium.Core.ImmersiveWindowService;
import Osmium.Core.LocalizationService;
import Osmium.Core.WindowManagerService;

namespace winrt::Osmium::UI::Xaml::View::Windows::implementation
{
    using Microsoft::UI::Xaml::ElementTheme;
    using ::Osmium::Core::LocalizationService;
    using Clock = std::chrono::steady_clock;

    void ServerAnnouncementWindow::Configure(hstring const& title, hstring const& message, bool important, int32_t closeDelaySeconds, ElementTheme theme)
    {
        InitializeComponent();
        m_hadCountdown = important && closeDelaySeconds > 0;
        if (m_hadCountdown) m_deadline = Clock::now() + std::chrono::seconds(std::clamp(closeDelaySeconds, 1, 60));
        const auto label = LocalizationService::GetString(m_hadCountdown ? L"Announcement_Important" : L"Announcement_System");
        Title(LocalizationService::Format(L"Announcement_TitleFmt", std::array{ label }));
        Root().RequestedTheme(theme);
        Label().Text(label);
        Heading().Text(title);
        Message().Text(message);

        auto appWindow = AppWindow();
        if (auto presenter = appWindow.Presenter().try_as<Microsoft::UI::Windowing::OverlappedPresenter>())
        {
            presenter.IsMaximizable(false);
            presenter.IsMinimizable(!m_hadCountdown);
            presenter.IsResizable(false);
            presenter.IsAlwaysOnTop(m_hadCountdown);
        }
        ::Osmium::Core::ResizeWindowWithDpi(appWindow, *this, 500, 400);
        ::Osmium::Core::CenterWindowOnScreen(appWindow, 500, 400);
        ::Osmium::Core::ApplyImmersiveWindowFrame(Microsoft::UI::GetWindowFromWindowId(appWindow.Id()), theme == ElementTheme::Dark);

        appWindow.Closing([weak = get_weak()](auto const&, auto const& args)
        {
            if (auto self = weak.get(); self && !self->m_forceClosing)
            {
                if (self->RemainingSeconds() > 0) args.Cancel(true);
                else self->m_completedByUser = true;
            }
        });
        Closed([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get(); self && self->m_timer) self->m_timer.Stop();
        });

        UpdateCountdown();
        if (RemainingSeconds() > 0)
        {
            m_timer = DispatcherQueue().CreateTimer();
            m_timer.Interval(std::chrono::seconds(1));
            m_timer.IsRepeating(true);
            m_timer.Tick([weak = get_weak()](auto const&, auto const&)
            {
                if (auto self = weak.get()) self->UpdateCountdown();
            });
            m_timer.Start();
        }
    }

    int ServerAnnouncementWindow::RemainingSeconds() const noexcept
    {
        return static_cast<int>(std::max(std::chrono::seconds::zero(), std::chrono::ceil<std::chrono::seconds>(m_deadline - Clock::now())).count());
    }

    void ServerAnnouncementWindow::UpdateCountdown()
    {
        const int remaining = RemainingSeconds();
        CloseButton().IsEnabled(remaining == 0);
        if (remaining > 0)
        {
            const std::array arguments{ std::to_wstring(remaining) };
            CountdownHint().Text(LocalizationService::Format(L"Announcement_CountdownFmt", arguments));
            CloseButton().Content(box_value(hstring{ LocalizationService::Format(L"Announcement_CloseCountdownFmt", arguments) }));
            return;
        }

        if (m_timer) m_timer.Stop();
        if (m_hadCountdown) CountdownHint().Text(LocalizationService::GetString(L"Announcement_CountdownEnded"));
        CloseButton().Content(box_value(hstring{ LocalizationService::GetString(L"Announcement_Acknowledge") }));
    }

    bool ServerAnnouncementWindow::CompletedByUser() const noexcept { return m_completedByUser; }

    void ServerAnnouncementWindow::CloseButton_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        if (RemainingSeconds() > 0) return;
        m_completedByUser = true;
        Close();
    }

    void ServerAnnouncementWindow::ForceClose()
    {
        m_forceClosing = true;
        if (m_timer) m_timer.Stop();
        Close();
    }
}
