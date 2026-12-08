module;

#include <windows.h>

module Osmium.UI.Shell.HeroCardShadowController;

import std;
import winrt_numerics;
import winrt.Microsoft.UI;
import winrt.Microsoft.UI.Composition;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Hosting;

namespace Osmium::UI::Shell
{
    void HeroCardShadowController::Update(winrt::Microsoft::UI::Xaml::UIElement const& host,
                                          double width, double height, float cornerRadius, bool darkTheme) noexcept
    {
        if (!host || width <= 0 || height <= 0) return;
        try
        {
            const winrt::Windows::Foundation::Numerics::float2 size{ static_cast<float>(width), static_cast<float>(height) };
            const winrt::Windows::Foundation::Numerics::float2 radius{ cornerRadius, cornerRadius };
            if (host_ != host || !rootVisual_)
            {
                const auto hostVisual = winrt::Microsoft::UI::Xaml::Hosting::ElementCompositionPreview::GetElementVisual(host);
                const auto compositor = hostVisual.Compositor();
                maskGeometry_ = compositor.CreateRoundedRectangleGeometry();
                maskGeometry_.Size(size);
                maskGeometry_.CornerRadius(radius);
                auto maskShape = compositor.CreateSpriteShape(maskGeometry_);
                maskShape.FillBrush(compositor.CreateColorBrush(winrt::Microsoft::UI::Colors::White()));
                maskVisual_ = compositor.CreateShapeVisual();
                maskVisual_.Size(size);
                maskVisual_.Shapes().Append(maskShape);
                maskSurface_ = compositor.CreateVisualSurface();
                maskSurface_.SourceVisual(maskVisual_);
                maskSurface_.SourceSize(size);
                auto maskBrush = compositor.CreateSurfaceBrush(maskSurface_);
                maskBrush.Stretch(winrt::Microsoft::UI::Composition::CompositionStretch::Fill);

                ambientShadow_ = compositor.CreateDropShadow();
                ambientShadow_.Color(winrt::Microsoft::UI::Colors::Black());
                ambientShadow_.BlurRadius(18.0f);
                ambientShadow_.Offset({ 0.0f, 4.0f, 0.0f });
                ambientShadow_.Mask(maskBrush);
                ambientVisual_ = compositor.CreateSpriteVisual();
                ambientVisual_.Size(size);
                ambientVisual_.Shadow(ambientShadow_);

                contactShadow_ = compositor.CreateDropShadow();
                contactShadow_.Color(winrt::Microsoft::UI::Colors::Black());
                contactShadow_.BlurRadius(4.0f);
                contactShadow_.Offset({ 0.0f, 1.0f, 0.0f });
                contactShadow_.Mask(maskBrush);
                contactVisual_ = compositor.CreateSpriteVisual();
                contactVisual_.Size(size);
                contactVisual_.Shadow(contactShadow_);

                rootVisual_ = compositor.CreateContainerVisual();
                rootVisual_.Size(size);
                rootVisual_.Children().InsertAtBottom(ambientVisual_);
                rootVisual_.Children().InsertAtTop(contactVisual_);
                winrt::Microsoft::UI::Xaml::Hosting::ElementCompositionPreview::SetElementChildVisual(host, rootVisual_);
                host_ = host;
            }
            else
            {
                maskGeometry_.Size(size);
                maskGeometry_.CornerRadius(radius);
                maskVisual_.Size(size);
                maskSurface_.SourceSize(size);
                ambientVisual_.Size(size);
                contactVisual_.Size(size);
                rootVisual_.Size(size);
            }

            ambientShadow_.Opacity(darkTheme ? 0.22f : 0.085f);
            contactVisual_.IsVisible(!darkTheme);
            contactShadow_.Opacity(0.045f);
        }
        catch (...)
        {
        }
    }
}
