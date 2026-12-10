module Osmium.UI.Xaml.View.Windows.AccountChallengePresenter;

import std;
import winrt_base;
import winrt.Windows.Foundation;
import winrt.Windows.Data.Json;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.WinUI3Package;
import winrt.Osmium.UI.Xaml.View.Windows;
import Osmium.Core.AccountModels;
import Osmium.Core.AccountService;

namespace Osmium::UI::Xaml::View::Windows
{
    namespace
    {
        using CaptchaWindow = winrt::Osmium::UI::Xaml::View::Windows::CloudCaptchaWindow;
        using Clock = std::chrono::steady_clock;
        using Core::AccountApiResult;
        using Core::OsmiumErrorCode;

        struct ChallengeWaitState final
        {
            std::mutex mutex;
            std::condition_variable changed;
            bool opened{};
            bool closed{};
            bool notified{};
        };

        void NotifyClosed(std::shared_ptr<ChallengeWaitState> const& wait)
        {
            {
                std::scoped_lock lock(wait->mutex);
                wait->closed = true;
            }
            wait->changed.notify_all();
        }

        AccountApiResult Failure(int code)
        {
            AccountApiResult result{};
            result.code = code;
            return result;
        }
    }

    struct AccountChallengePresenter::State final
    {
        winrt::Microsoft::UI::Dispatching::DispatcherQueue dispatcher{nullptr};
        winrt::weak_ref<winrt::Microsoft::UI::Xaml::FrameworkElement> themeRoot;
        // Accessed exclusively on the UI dispatcher.
        std::map<std::shared_ptr<ChallengeWaitState>, CaptchaWindow> windows;
        bool closing{};
    };

    AccountChallengePresenter::AccountChallengePresenter(winrt::WinUI3Package::WindowEx const& owner)
        : state_(std::make_shared<State>())
    {
        // WindowEx wraps the native XAML Window; dialogs still dispatch through that inner Window's queue.
        // WindowEx 是窗口壳层；对话框调度器仍从它持有的 XAML Window 获取。
        const auto window = owner.Window();
        state_->dispatcher = window.DispatcherQueue();
        state_->themeRoot = winrt::make_weak(owner.Content().as<winrt::Microsoft::UI::Xaml::FrameworkElement>());
    }

    AccountChallengePresenter::~AccountChallengePresenter() = default;

    Core::AccountApiResult AccountChallengePresenter::Resolve(Core::AccountService& account,
        Core::AccountApiResult initial, bool applyLoginSession)
    {
        if (!initial.RequiresCaptcha()) return initial;
        if (!state_->dispatcher || state_->dispatcher.HasThreadAccess())
            return Failure(OsmiumErrorCode::InvalidInput);

        std::wstring captchaUrl, pollUrl, secret;
        int expiresIn = 300;
        try
        {
            const auto data = initial.challenge.GetObject();
            captchaUrl = account.ResolveServiceUrl(data.GetNamedString(L"captcha_url", L""));
            pollUrl = data.GetNamedString(L"poll_url", L"");
            secret = data.GetNamedString(L"challenge_secret", L"");
            const double expires = data.GetNamedNumber(L"expires_in", 300);
            if (std::isfinite(expires) && expires > 0) expiresIn = static_cast<int>(std::clamp(expires, 30.0, 1800.0));
            if (pollUrl.empty() || secret.empty()) return Failure(OsmiumErrorCode::InvalidResponse);
            // Validate the destination before a challenge secret is sent.
            account.ResolveServiceUrl(pollUrl);
        }
        catch (...) { return Failure(OsmiumErrorCode::InvalidResponse); }

        auto state = state_;
        auto wait = std::make_shared<ChallengeWaitState>();
        const auto deadline = Clock::now() + std::chrono::seconds(expiresIn + 30);
        const bool queued = state->dispatcher.TryEnqueue([state, wait, captchaUrl = std::move(captchaUrl)]
        {
            {
                std::scoped_lock lock(wait->mutex);
                if (wait->closed) return;
            }
            if (state->closing)
            {
                NotifyClosed(wait);
                return;
            }
            try
            {
                CaptchaWindow window;
                window.Closed([weak = std::weak_ptr<State>(state), wait](auto const&, auto const&)
                {
                    NotifyClosed(wait);
                    if (auto owner = weak.lock()) owner->windows.erase(wait);
                });
                window.ResultNotification([wait](auto const&, auto const&)
                {
                    {
                        std::scoped_lock lock(wait->mutex);
                        wait->notified = true;
                    }
                    wait->changed.notify_all();
                });
                state->windows.emplace(wait, window);
                const auto root = state->themeRoot.get();
                const auto theme = root ? root.RequestedTheme() : winrt::Microsoft::UI::Xaml::ElementTheme::Default;
                window.Configure(winrt::Windows::Foundation::Uri(captchaUrl), theme);
                window.Activate();
                {
                    std::scoped_lock lock(wait->mutex);
                    wait->opened = true;
                }
                wait->changed.notify_all();
            }
            catch (...)
            {
                NotifyClosed(wait);
                if (auto entry = state->windows.find(wait); entry != state->windows.end())
                {
                    auto window = entry->second;
                    state->windows.erase(entry);
                    try { window.Close(); }
                    catch (...) {}
                }
            }
        });
        if (!queued) return Failure(OsmiumErrorCode::ClientCancelled);

        const auto close = [state, wait]
        {
            NotifyClosed(wait);
            state->dispatcher.TryEnqueue([state, wait]
            {
                if (auto entry = state->windows.find(wait); entry != state->windows.end())
                {
                    auto window = entry->second;
                    state->windows.erase(entry);
                    try { window.Close(); }
                    catch (...) {}
                }
            });
        };
        AccountApiResult result = Failure(OsmiumErrorCode::ChallengeExpired);
        bool accepted{};
        try
        {
            std::unique_lock lock(wait->mutex);
            wait->changed.wait_until(lock, deadline, [&] { return wait->opened || wait->closed; });
            while (!wait->closed && wait->opened && Clock::now() < deadline)
            {
                lock.unlock();
                const auto started = Clock::now();
                auto current = account.PollChallenge(pollUrl, secret);
                const auto elapsed = Clock::now() - started;
                lock.lock();
                if (wait->closed) break;
                if (Clock::now() >= deadline) break;
                if (!current.IsPending() && current.httpStatusCode != 0)
                {
                    result = std::move(current);
                    accepted = true;
                    break;
                }
                const auto delay = current.IsPending() && elapsed >= std::chrono::seconds(11)
                    ? std::chrono::seconds(0) : std::chrono::seconds(5);
                wait->changed.wait_until(lock, std::min(deadline, Clock::now() + delay),
                    [&] { return wait->closed || wait->notified; });
                wait->notified = false;
            }
            if (wait->closed && !accepted) result = Failure(OsmiumErrorCode::ClientCancelled);
            lock.unlock();
            if (accepted && applyLoginSession && result.ok && !account.ApplyChallengeLoginSession(result))
            {
                result.ok = false;
                result.code = OsmiumErrorCode::InvalidResponse;
            }
        }
        catch (...) { result = Failure(OsmiumErrorCode::NetworkError); }
        close();
        return result;
    }

    void AccountChallengePresenter::UpdateTheme(winrt::Microsoft::UI::Xaml::ElementTheme theme)
    {
        if (!state_ || state_->closing || !state_->dispatcher || !state_->dispatcher.HasThreadAccess()) return;
        for (auto const& entry : state_->windows) entry.second.UpdateTheme(theme);
    }

    void AccountChallengePresenter::CloseAll() noexcept
    {
        if (!state_ || !state_->dispatcher || !state_->dispatcher.HasThreadAccess()) return;
        state_->closing = true;
        auto windows = std::move(state_->windows);
        for (auto const& [wait, window] : windows)
        {
            NotifyClosed(wait);
            try { window.Close(); }
            catch (...) {}
        }
    }
}
