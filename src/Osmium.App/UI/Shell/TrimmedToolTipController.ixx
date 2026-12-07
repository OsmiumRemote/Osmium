export module Osmium.UI.Shell.TrimmedToolTipController;

import std;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;

export namespace Osmium::UI::Shell
{
    class TrimmedToolTipController final
    {
    public:
        TrimmedToolTipController() = default;
        ~TrimmedToolTipController();
        TrimmedToolTipController(TrimmedToolTipController const&) = delete;
        TrimmedToolTipController& operator=(TrimmedToolTipController const&) = delete;

        void Enable(winrt::Microsoft::UI::Xaml::Controls::TextBlock const& textBlock);
        void Disable() noexcept;

    private:
        void Update();
        winrt::Microsoft::UI::Xaml::Controls::TextBlock textBlock_{ nullptr };
        winrt::event_token loadedToken_{};
        winrt::event_token sizeChangedToken_{};
        std::int64_t textChangedToken_{};
    };
}
