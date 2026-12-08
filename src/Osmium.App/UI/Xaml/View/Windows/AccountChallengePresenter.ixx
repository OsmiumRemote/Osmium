export module Osmium.UI.Xaml.View.Windows.AccountChallengePresenter;

import std;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import Osmium.Core.AccountModels;
import Osmium.Core.AccountService;

export namespace Osmium::UI::Xaml::View::Windows
{
    class AccountChallengePresenter final
    {
    public:
        explicit AccountChallengePresenter(winrt::Microsoft::UI::Xaml::Window const& owner);
        ~AccountChallengePresenter();
        AccountChallengePresenter(AccountChallengePresenter const&) = delete;
        AccountChallengePresenter& operator=(AccountChallengePresenter const&) = delete;

        // Called by account workers; only the presentation is dispatched to the UI thread.
        Osmium::Core::AccountApiResult Resolve(Osmium::Core::AccountService& account,
            Osmium::Core::AccountApiResult initial, bool applyLoginSession = false);
        void CloseAll() noexcept;

    private:
        struct State;
        std::shared_ptr<State> state_;
    };
}
