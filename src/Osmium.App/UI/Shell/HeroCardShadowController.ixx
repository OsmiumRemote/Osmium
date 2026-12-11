export module Osmium.UI.Shell.HeroCardShadowController;

import std;
import winrt.Microsoft.UI.Composition;
import winrt.Microsoft.UI.Xaml;

export namespace Osmium::UI::Shell
{
    class HeroCardShadowController final
    {
    public:
        void Update(winrt::Microsoft::UI::Xaml::UIElement const& host, double width, double height,
                    float cornerRadius, bool darkTheme) noexcept;

    private:
        winrt::Microsoft::UI::Xaml::UIElement m_host{ nullptr };
        winrt::Microsoft::UI::Composition::ContainerVisual m_rootVisual{ nullptr };
        winrt::Microsoft::UI::Composition::CompositionRoundedRectangleGeometry m_maskGeometry{ nullptr };
        winrt::Microsoft::UI::Composition::ShapeVisual m_maskVisual{ nullptr };
        winrt::Microsoft::UI::Composition::CompositionVisualSurface m_maskSurface{ nullptr };
        winrt::Microsoft::UI::Composition::SpriteVisual m_ambientVisual{ nullptr };
        winrt::Microsoft::UI::Composition::DropShadow m_ambientShadow{ nullptr };
        winrt::Microsoft::UI::Composition::SpriteVisual m_contactVisual{ nullptr };
        winrt::Microsoft::UI::Composition::DropShadow m_contactShadow{ nullptr };
    };
}
