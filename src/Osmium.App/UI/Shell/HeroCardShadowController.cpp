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
            if (m_host != host || !m_rootVisual)
            {
                const auto hostVisual = winrt::Microsoft::UI::Xaml::Hosting::ElementCompositionPreview::GetElementVisual(host);
                const auto compositor = hostVisual.Compositor();
                m_maskGeometry = compositor.CreateRoundedRectangleGeometry();
                m_maskGeometry.Size(size);
                m_maskGeometry.CornerRadius(radius);
                auto maskShape = compositor.CreateSpriteShape(m_maskGeometry);
                maskShape.FillBrush(compositor.CreateColorBrush(winrt::Microsoft::UI::Colors::White()));
                m_maskVisual = compositor.CreateShapeVisual();
                m_maskVisual.Size(size);
                m_maskVisual.Shapes().Append(maskShape);
                m_maskSurface = compositor.CreateVisualSurface();
                m_maskSurface.SourceVisual(m_maskVisual);
                m_maskSurface.SourceSize(size);
                auto maskBrush = compositor.CreateSurfaceBrush(m_maskSurface);
                maskBrush.Stretch(winrt::Microsoft::UI::Composition::CompositionStretch::Fill);

                m_ambientShadow = compositor.CreateDropShadow();
                m_ambientShadow.Color(winrt::Microsoft::UI::Colors::Black());
                m_ambientShadow.BlurRadius(18.0f);
                m_ambientShadow.Offset({ 0.0f, 4.0f, 0.0f });
                m_ambientShadow.Mask(maskBrush);
                m_ambientVisual = compositor.CreateSpriteVisual();
                m_ambientVisual.Size(size);
                m_ambientVisual.Shadow(m_ambientShadow);

                m_contactShadow = compositor.CreateDropShadow();
                m_contactShadow.Color(winrt::Microsoft::UI::Colors::Black());
                m_contactShadow.BlurRadius(4.0f);
                m_contactShadow.Offset({ 0.0f, 1.0f, 0.0f });
                m_contactShadow.Mask(maskBrush);
                m_contactVisual = compositor.CreateSpriteVisual();
                m_contactVisual.Size(size);
                m_contactVisual.Shadow(m_contactShadow);

                m_rootVisual = compositor.CreateContainerVisual();
                m_rootVisual.Size(size);
                m_rootVisual.Children().InsertAtBottom(m_ambientVisual);
                m_rootVisual.Children().InsertAtTop(m_contactVisual);
                winrt::Microsoft::UI::Xaml::Hosting::ElementCompositionPreview::SetElementChildVisual(host, m_rootVisual);
                m_host = host;
            }
            else
            {
                m_maskGeometry.Size(size);
                m_maskGeometry.CornerRadius(radius);
                m_maskVisual.Size(size);
                m_maskSurface.SourceSize(size);
                m_ambientVisual.Size(size);
                m_contactVisual.Size(size);
                m_rootVisual.Size(size);
            }

            m_ambientShadow.Opacity(darkTheme ? 0.22f : 0.085f);
            m_contactVisual.IsVisible(!darkTheme);
            m_contactShadow.Opacity(0.045f);
        }
        catch (...)
        {
        }
    }
}
