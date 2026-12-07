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
        winrt::Microsoft::UI::Xaml::UIElement host_{ nullptr };
        winrt::Microsoft::UI::Composition::ContainerVisual rootVisual_{ nullptr };
        winrt::Microsoft::UI::Composition::CompositionRoundedRectangleGeometry maskGeometry_{ nullptr };
        winrt::Microsoft::UI::Composition::ShapeVisual maskVisual_{ nullptr };
        winrt::Microsoft::UI::Composition::CompositionVisualSurface maskSurface_{ nullptr };
        winrt::Microsoft::UI::Composition::SpriteVisual ambientVisual_{ nullptr };
        winrt::Microsoft::UI::Composition::DropShadow ambientShadow_{ nullptr };
        winrt::Microsoft::UI::Composition::SpriteVisual contactVisual_{ nullptr };
        winrt::Microsoft::UI::Composition::DropShadow contactShadow_{ nullptr };
    };
}
