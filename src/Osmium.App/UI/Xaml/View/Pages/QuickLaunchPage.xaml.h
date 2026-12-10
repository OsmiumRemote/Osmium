#pragma once

import std;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Media.Animation;
import winrt.Microsoft.UI.Xaml.Media.Imaging;
import winrt.Windows.Foundation;
import winrt.Osmium.ViewModels;
#include "UI/Xaml/View/Pages/QuickLaunchPage.g.h"

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    struct QuickLaunchPage : QuickLaunchPageT<QuickLaunchPage>
    {
        QuickLaunchPage();
        ~QuickLaunchPage();
        // Class will be constructed in the template, use void InitializeComponent(); if you need override the init
        void InitializeComponent();
        Microsoft::UI::Xaml::Visibility StateVisibility(bool visible) const noexcept
        {
            return visible ? Microsoft::UI::Xaml::Visibility::Visible : Microsoft::UI::Xaml::Visibility::Collapsed;
        }
        double StepOpacity(bool active) const noexcept
        {
            return active ? 1.0 : 0.55;
        }
        void AppIcon_Loaded(winrt::Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void AppIcon_DataContextChanged(Microsoft::UI::Xaml::FrameworkElement const& sender, Microsoft::UI::Xaml::DataContextChangedEventArgs const& args);
        void EligibleHosts_ItemClick(winrt::Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::Controls::ItemClickEventArgs const& args);
        void SavedApps_ItemClick(winrt::Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::Controls::ItemClickEventArgs const& args);
        void SavedAppLaunch_Click(winrt::Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args);
        void SavedAppDelete_Click(winrt::Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const& args);
        winrt::Osmium::ViewModels::QuickLaunchViewModel ViewModel() const
        {
            return m_viewModel;
        }
    private:
        void OnViewModelPropertyChanged(winrt::hstring const& propertyName);
        void ApplyInitialPresentation();
        void TransitionPage(bool open);
        void TransitionWizardStep(std::int32_t step);
        void ResetPageTransforms();
        void ResetStepTransforms();
        static void StopStoryboard(winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard& storyboard);
        void StartIconLoad(Microsoft::UI::Xaml::Controls::Image const& image);
        static winrt::fire_and_forget LoadIconAsync(
            winrt::weak_ref<QuickLaunchPage> page, winrt::hstring expectedDataUri, bool grayscale);
        void StartValidatedIconLoad();
        static winrt::fire_and_forget LoadValidatedIconAsync(
            winrt::Osmium::ViewModels::QuickLaunchViewModel viewModel, winrt::hstring expectedDataUri);
        void HandleSavedAppMenuAction(winrt::Windows::Foundation::IInspectable const& sender, bool launch);
        winrt::Osmium::ViewModels::QuickLaunchViewModel m_viewModel;
        winrt::event_token m_viewModelPropertyChangedToken{};
        // Keep normal and cache-lost variants apart, as the previous page did, so host status refreshes never recolor an icon incorrectly.
        // 按图标数据和灰度状态分开缓存，避免主机在线状态刷新后把彩色图误复用为灰度图或反过来。
        std::unordered_map<std::wstring, winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage> m_iconCache;
        std::unordered_map<std::wstring, winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage> m_grayscaleIconCache;
        std::set<std::pair<std::wstring, bool>> m_pendingIconLoads;
        // Page and stage animations may overlap, so stopping one transition must not cancel the other.
        // 页面切换与向导步骤切换可短暂重叠，因此分别持有 Storyboard（动画时间线）。
        winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard m_pageTransition{ nullptr };
        winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard m_stepTransition{ nullptr };
        std::uint64_t m_pageTransitionGeneration{};
        std::uint64_t m_stepTransitionGeneration{};
        std::int32_t m_displayedWizardStep{};
        bool m_isWizardOpen{};
        bool m_viewModelPropertyChangedSubscribed{};
    };
}

namespace winrt::Osmium::UI::Xaml::View::Pages::factory_implementation
{
    struct QuickLaunchPage : QuickLaunchPageT<QuickLaunchPage, implementation::QuickLaunchPage>
    {
    };
}
