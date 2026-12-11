module;

#include <windows.h>

module Osmium.UI.Shell.TrimmedToolTipController;

import std;
import winrt_base;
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
        if (m_textBlock == textBlock) return;
        Disable();
        if (!textBlock) return;
        m_textBlock = textBlock;
        m_textChangedToken = m_textBlock.RegisterPropertyChangedCallback(
            winrt::Microsoft::UI::Xaml::Controls::TextBlock::TextProperty(),
            [this](auto&&, auto&&)
            {
                Update();
            });
        m_loadedToken = m_textBlock.Loaded([this](auto&&, auto&&)
                                         {
                                             Update();
                                         });
        m_sizeChangedToken = m_textBlock.SizeChanged([this](auto&&, auto&&)
                                                   {
                                                       Update();
                                                   });
        Update();
    }

    void TrimmedToolTipController::Disable() noexcept
    {
        if (!m_textBlock) return;
        try
        {
            if (m_textChangedToken) m_textBlock.UnregisterPropertyChangedCallback(
                winrt::Microsoft::UI::Xaml::Controls::TextBlock::TextProperty(), m_textChangedToken);
            if (m_loadedToken.value) m_textBlock.Loaded(m_loadedToken);
            if (m_sizeChangedToken.value) m_textBlock.SizeChanged(m_sizeChangedToken);
            winrt::Microsoft::UI::Xaml::Controls::ToolTipService::SetToolTip(m_textBlock, nullptr);
        }
        catch (...)
        {
        }
        m_textChangedToken = 0;
        m_loadedToken = {};
        m_sizeChangedToken = {};
        m_textBlock = nullptr;
    }

    void TrimmedToolTipController::Update()
    {
        if (!m_textBlock || !m_textBlock.IsLoaded() || m_textBlock.Text().empty())
        {
            if (m_textBlock) winrt::Microsoft::UI::Xaml::Controls::ToolTipService::SetToolTip(m_textBlock, nullptr);
            return;
        }
        winrt::Microsoft::UI::Xaml::Controls::ToolTipService::SetToolTip(m_textBlock,
                                                                         m_textBlock.IsTextTrimmed() ? winrt::box_value(m_textBlock.Text()) : nullptr);
    }
}
