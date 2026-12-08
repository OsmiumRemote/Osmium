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
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_textBlock{ nullptr };
        winrt::event_token m_loadedToken{};
        winrt::event_token m_sizeChangedToken{};
        std::int64_t m_textChangedToken{};
    };
}
