module;

#include <windows.h>

module Osmium.UI.Shell.TrimmedToolTipController;

import std;
import winrt.base;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;

namespace Osmium::UI::Shell
{
    TrimmedToolTipController::~TrimmedToolTipController()
    {
        Disable();
    }

    void TrimmedToolTipController::Enable(winrt::Microsoft::UI::Xaml::Controls::TextBlock const& textBlock)
    {
        if (textBlock_ == textBlock) return;
        Disable();
        if (!textBlock) return;
        textBlock_ = textBlock;
        textChangedToken_ = textBlock_.RegisterPropertyChangedCallback(
            winrt::Microsoft::UI::Xaml::Controls::TextBlock::TextProperty(),
            [this](auto&&, auto&&)
            {
                Update();
            });
        loadedToken_ = textBlock_.Loaded([this](auto&&, auto&&)
                                         {
                                             Update();
                                         });
        sizeChangedToken_ = textBlock_.SizeChanged([this](auto&&, auto&&)
                                                   {
                                                       Update();
                                                   });
        Update();
    }

    void TrimmedToolTipController::Disable() noexcept
    {
        if (!textBlock_) return;
        try
        {
            if (textChangedToken_) textBlock_.UnregisterPropertyChangedCallback(
                winrt::Microsoft::UI::Xaml::Controls::TextBlock::TextProperty(), textChangedToken_);
            if (loadedToken_.value) textBlock_.Loaded(loadedToken_);
            if (sizeChangedToken_.value) textBlock_.SizeChanged(sizeChangedToken_);
            winrt::Microsoft::UI::Xaml::Controls::ToolTipService::SetToolTip(textBlock_, nullptr);
        }
        catch (...)
        {
        }
        textChangedToken_ = 0;
        loadedToken_ = {};
        sizeChangedToken_ = {};
        textBlock_ = nullptr;
    }

    void TrimmedToolTipController::Update()
    {
        if (!textBlock_ || !textBlock_.IsLoaded() || textBlock_.Text().empty())
        {
            if (textBlock_) winrt::Microsoft::UI::Xaml::Controls::ToolTipService::SetToolTip(textBlock_, nullptr);
            return;
        }
        winrt::Microsoft::UI::Xaml::Controls::ToolTipService::SetToolTip(textBlock_,
                                                                         textBlock_.IsTextTrimmed() ? winrt::box_value(textBlock_.Text()) : nullptr);
    }
}
