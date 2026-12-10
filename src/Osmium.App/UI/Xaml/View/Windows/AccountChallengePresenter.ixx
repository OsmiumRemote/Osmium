export module Osmium.UI.Xaml.View.Windows.AccountChallengePresenter;

import std;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.WinUI3Package;
import Osmium.Core.AccountModels;
import Osmium.Core.AccountService;

export namespace Osmium::UI::Xaml::View::Windows
{
    class AccountChallengePresenter final
    {
    public:
        explicit AccountChallengePresenter(winrt::WinUI3Package::WindowEx const& owner);
        ~AccountChallengePresenter();
        AccountChallengePresenter(AccountChallengePresenter const&) = delete;
        AccountChallengePresenter& operator=(AccountChallengePresenter const&) = delete;

        // Called by account workers; only the presentation is dispatched to the UI thread.
        Osmium::Core::AccountApiResult Resolve(Osmium::Core::AccountService& account,
            Osmium::Core::AccountApiResult initial, bool applyLoginSession = false);
        // Keep active challenge windows aligned with an appearance preference change on the UI dispatcher.
        void UpdateTheme(winrt::Microsoft::UI::Xaml::ElementTheme theme);
        void CloseAll() noexcept;

    private:
        struct State;
        std::shared_ptr<State> state_;
    };
}
