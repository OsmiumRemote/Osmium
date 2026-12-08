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
        hadCountdown_ = important && closeDelaySeconds > 0;
        if (hadCountdown_) deadline_ = Clock::now() + std::chrono::seconds(std::clamp(closeDelaySeconds, 1, 60));
        const auto label = LocalizationService::GetString(hadCountdown_ ? L"Announcement_Important" : L"Announcement_System");
        Title(LocalizationService::Format(L"Announcement_TitleFmt", std::array{ label }));
        Root().RequestedTheme(theme);
        Label().Text(label);
        Heading().Text(title);
        Message().Text(message);

        auto appWindow = AppWindow();
        if (auto presenter = appWindow.Presenter().try_as<Microsoft::UI::Windowing::OverlappedPresenter>())
        {
            presenter.IsMaximizable(false);
            presenter.IsMinimizable(!hadCountdown_);
            presenter.IsResizable(false);
            presenter.IsAlwaysOnTop(hadCountdown_);
        }
        ::Osmium::Core::ResizeWindowWithDpi(appWindow, *this, 500, 400);
        ::Osmium::Core::CenterWindowOnScreen(appWindow, 500, 400);
        ::Osmium::Core::ApplyImmersiveWindowFrame(Microsoft::UI::GetWindowFromWindowId(appWindow.Id()), theme == ElementTheme::Dark);

        appWindow.Closing([weak = get_weak()](auto const&, auto const& args)
        {
            if (auto self = weak.get(); self && !self->forceClosing_)
            {
                if (self->RemainingSeconds() > 0) args.Cancel(true);
                else self->completedByUser_ = true;
            }
        });
        Closed([weak = get_weak()](auto const&, auto const&)
        {
            if (auto self = weak.get(); self && self->timer_) self->timer_.Stop();
        });

        UpdateCountdown();
        if (RemainingSeconds() > 0)
        {
            timer_ = DispatcherQueue().CreateTimer();
            timer_.Interval(std::chrono::seconds(1));
            timer_.IsRepeating(true);
            timer_.Tick([weak = get_weak()](auto const&, auto const&)
            {
                if (auto self = weak.get()) self->UpdateCountdown();
            });
            timer_.Start();
        }
    }

    int ServerAnnouncementWindow::RemainingSeconds() const noexcept
    {
        return static_cast<int>(std::max(std::chrono::seconds::zero(), std::chrono::ceil<std::chrono::seconds>(deadline_ - Clock::now())).count());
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

        if (timer_) timer_.Stop();
        if (hadCountdown_) CountdownHint().Text(LocalizationService::GetString(L"Announcement_CountdownEnded"));
        CloseButton().Content(box_value(hstring{ LocalizationService::GetString(L"Announcement_Acknowledge") }));
    }

    bool ServerAnnouncementWindow::CompletedByUser() const noexcept { return completedByUser_; }

    void ServerAnnouncementWindow::CloseButton_Click(winrt::Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&)
    {
        if (RemainingSeconds() > 0) return;
        completedByUser_ = true;
        Close();
    }

    void ServerAnnouncementWindow::ForceClose()
    {
        forceClosing_ = true;
        if (timer_) timer_.Stop();
        Close();
    }
}
