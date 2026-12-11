#include "XamlWorkaround.h"
#include "UI/Xaml/View/Pages/QuickLaunchPage.xaml.h"
#include "Generated Files/UI/Xaml/View/Pages/QuickLaunchPage.xaml.g.hpp"
#if __has_include("UI/Xaml/View/Pages/QuickLaunchPage.g.cpp")
#include "UI/Xaml/View/Pages/QuickLaunchPage.g.cpp"
#endif

import std;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml.Media;
import Osmium.UI.Xaml.Services.QuickLaunchIconService;

namespace winrt::Osmium::UI::Xaml::View::Pages::implementation
{
    using namespace Microsoft::UI::Xaml;
    using namespace Microsoft::UI::Xaml::Controls;

    namespace
    {
        winrt::hstring WizardVisualStateName(std::int32_t step)
        {
            if (step <= 0) return winrt::hstring{ L"WizardHost" };
            if (step == 1) return winrt::hstring{ L"WizardPath" };
            return winrt::hstring{ L"WizardConfirm" };
        }
    }

    void QuickLaunchPage::InitializeComponent()
    {
        QuickLaunchPageT::InitializeComponent();
    }

    QuickLaunchPage::QuickLaunchPage()
    {
        InitializeComponent();
        // App also owns this ViewModel, so revoke the page's weak listener during destruction.
        // App 也持有 ViewModel，因此页面销毁时要注销监听，避免留下无效订阅。
        m_viewModelPropertyChangedToken = m_viewModel.PropertyChanged([weak = get_weak()](auto const&, auto const& args)
        {
            if (auto self = weak.get()) self->OnViewModelPropertyChanged(args.PropertyName());
        });
        m_viewModelPropertyChangedSubscribed = true;
        ApplyInitialPresentation();
        StartValidatedIconLoad();
    }

    QuickLaunchPage::~QuickLaunchPage()
    {
        if (m_viewModelPropertyChangedSubscribed && m_viewModel)
            m_viewModel.PropertyChanged(m_viewModelPropertyChangedToken);
    }

    void QuickLaunchPage::OnViewModelPropertyChanged(hstring const& propertyName)
    {
        if (propertyName == L"ValidatedIconData") StartValidatedIconLoad();
        else if (propertyName == L"WizardStep")
        {
            const auto step = m_viewModel.WizardStep();
            if (m_isWizardOpen) TransitionWizardStep(step);
            else
            {
                m_displayedWizardStep = step;
            }
        }
        else if (propertyName == L"IsAddWizardOpen")
        {
            const bool open = m_viewModel.IsAddWizardOpen();
            if (open == m_isWizardOpen) return;
            m_isWizardOpen = open;
            m_displayedWizardStep = m_viewModel.WizardStep();
            TransitionPage(open);
        }
    }

    void QuickLaunchPage::ApplyInitialPresentation()
    {
        m_isWizardOpen = m_viewModel.IsAddWizardOpen();
        m_displayedWizardStep = m_viewModel.WizardStep();
        SetNavigationVisualState(m_isWizardOpen ? WizardVisualStateName(m_displayedWizardStep) : winrt::hstring{ L"Launcher" }, false);
    }

    void QuickLaunchPage::TransitionPage(bool open)
    {
        m_isWizardOpen = open;
        SetNavigationVisualState(open ? WizardVisualStateName(m_displayedWizardStep) : winrt::hstring{ L"Launcher" }, true);
    }

    void QuickLaunchPage::TransitionWizardStep(std::int32_t step)
    {
        step = std::clamp(step, 0, 2);
        if (step == m_displayedWizardStep) return;
        m_displayedWizardStep = step;
        if (m_isWizardOpen) SetNavigationVisualState(WizardVisualStateName(step), true);
    }

    void QuickLaunchPage::SetNavigationVisualState(winrt::hstring const& state, bool useTransitions)
    {
        // XAML owns the timelines; the state manager stops an interrupted transition before applying the next state.
        if (!VisualStateManager::GoToState(*this, state, useTransitions))
            winrt::throw_hresult(E_UNEXPECTED);
    }

    void QuickLaunchPage::AppIcon_Loaded(winrt::Windows::Foundation::IInspectable const& sender, RoutedEventArgs const&)
    {
        if (const auto image = sender.try_as<Image>()) StartIconLoad(image);
    }

    void QuickLaunchPage::AppIcon_DataContextChanged(FrameworkElement const& sender, DataContextChangedEventArgs const&)
    {
        if (const auto image = sender.try_as<Image>()) StartIconLoad(image);
    }

    void QuickLaunchPage::EligibleHosts_ItemClick(IInspectable const&, ItemClickEventArgs const& args)
    {
        if (const auto host = args.ClickedItem().try_as<winrt::Osmium::ViewModels::ListEntry>())
        {
            m_viewModel.SelectedEligibleHost(host);
            m_viewModel.RequestSelected();
        }
    }

    void QuickLaunchPage::StartIconLoad(Image const& image)
    {
        const auto entry = image.DataContext().try_as<winrt::Osmium::ViewModels::QuickLaunchEntry>();
        if (!entry || entry.IconData().empty() || entry.IconSource()) return;
        const bool grayscale = entry.IsCacheLost();
        const auto key = std::wstring(entry.IconData().c_str(), entry.IconData().size());
        auto& cache = grayscale ? m_grayscaleIconCache : m_iconCache;
        if (const auto cached = cache.find(key); cached != cache.end())
        {
            entry.IconSource(cached->second);
            return;
        }
        if (!m_pendingIconLoads.emplace(key, grayscale).second) return;
        LoadIconAsync(get_weak(), entry.IconData(), grayscale);
    }

    winrt::fire_and_forget QuickLaunchPage::LoadIconAsync(
        winrt::weak_ref<QuickLaunchPage> weakPage, winrt::hstring expectedDataUri, bool grayscale)
    {
        // The coroutine owns the URI and reacquires the page weakly after suspension.
        // 协程帧拥有 URI；挂起后弱引用重取页面，避免图标解码阻止页面释放。
        try
        {
            // WinRT async operations preserve the caller's UI apartment; create and publish the bitmap there.
            // WinRT 异步操作默认恢复调用方 Apartment，因此 BitmapImage 的创建和绑定更新仍在 UI 线程。
            auto bitmap = co_await ::Osmium::UI::Xaml::Services::DecodeQuickLaunchIcon(
                std::wstring(expectedDataUri.c_str(), expectedDataUri.size()), grayscale);
            if (auto page = weakPage.get())
            {
                const auto key = std::wstring(expectedDataUri.c_str(), expectedDataUri.size());
                page->m_pendingIconLoads.erase({ key, grayscale });
                auto& cache = grayscale ? page->m_grayscaleIconCache : page->m_iconCache;
                cache.insert_or_assign(key, bitmap);
                for (auto const& current : page->m_viewModel.SavedApps())
                {
                    if (current.IconData() == expectedDataUri && current.IsCacheLost() == grayscale && !current.IconSource())
                        current.IconSource(bitmap);
                }
            }
        }
        catch (winrt::hresult_error const& error)
        {
            if (auto page = weakPage.get())
                page->m_pendingIconLoads.erase({ std::wstring(expectedDataUri.c_str(), expectedDataUri.size()), grayscale });
            std::wstring message = L"Quick Launch icon could not be decoded: ";
            message.append(error.message().c_str(), error.message().size());
            message += L"\r\n";
            OutputDebugStringW(message.c_str());
        }
        catch (std::exception const& error)
        {
            if (auto page = weakPage.get())
                page->m_pendingIconLoads.erase({ std::wstring(expectedDataUri.c_str(), expectedDataUri.size()), grayscale });
            OutputDebugStringA((std::string("Quick Launch icon could not be decoded: ") + error.what() + "\r\n").c_str());
        }
        catch (...)
        {
            if (auto page = weakPage.get())
                page->m_pendingIconLoads.erase({ std::wstring(expectedDataUri.c_str(), expectedDataUri.size()), grayscale });
            OutputDebugStringW(L"Quick Launch icon decoding failed with an unknown error.\r\n");
        }
    }

    void QuickLaunchPage::StartValidatedIconLoad()
    {
        const auto data = m_viewModel.ValidatedIconData();
        if (!data.empty()) LoadValidatedIconAsync(m_viewModel, data);
    }

    winrt::fire_and_forget QuickLaunchPage::LoadValidatedIconAsync(
        winrt::Osmium::ViewModels::QuickLaunchViewModel viewModel, winrt::hstring expectedDataUri)
    {
        try
        {
            // The preview belongs to the validation result, not to the page's visual lifetime.
            // 预览源随验证结果更新；协程帧拥有 ViewModel 强引用，页面卸载不影响数据一致性。
            auto bitmap = co_await ::Osmium::UI::Xaml::Services::DecodeQuickLaunchIcon(
                std::wstring(expectedDataUri.c_str(), expectedDataUri.size()), false);
            if (viewModel.ValidatedIconData() == expectedDataUri && !viewModel.ValidatedIconSource())
                viewModel.ValidatedIconSource(bitmap);
        }
        catch (winrt::hresult_error const& error)
        {
            std::wstring message = L"Validated Quick Launch icon could not be decoded: ";
            message.append(error.message().c_str(), error.message().size());
            message += L"\r\n";
            OutputDebugStringW(message.c_str());
        }
        catch (std::exception const& error)
        {
            OutputDebugStringA((std::string("Validated Quick Launch icon could not be decoded: ") + error.what() + "\r\n").c_str());
        }
        catch (...)
        {
            OutputDebugStringW(L"Validated Quick Launch icon decoding failed with an unknown error.\r\n");
        }
    }

    void QuickLaunchPage::SavedApps_ItemClick(IInspectable const&, ItemClickEventArgs const& args)
    {
        if (const auto entry = args.ClickedItem().try_as<winrt::Osmium::ViewModels::QuickLaunchEntry>())
        {
            m_viewModel.SelectedApp(entry);
            m_viewModel.RequestLaunchSaved();
        }
    }

    void QuickLaunchPage::SavedAppLaunch_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        HandleSavedAppMenuAction(sender, true);
    }

    void QuickLaunchPage::SavedAppDelete_Click(IInspectable const& sender, RoutedEventArgs const&)
    {
        HandleSavedAppMenuAction(sender, false);
    }

    void QuickLaunchPage::HandleSavedAppMenuAction(IInspectable const& sender, bool launch)
    {
        const auto menuItem = sender.try_as<MenuFlyoutItem>();
        if (!menuItem || !menuItem.Tag()) return;
        const auto id = winrt::unbox_value<winrt::hstring>(menuItem.Tag());
        for (auto const& entry : m_viewModel.SavedApps())
        {
            if (entry.Id() != id) continue;
            m_viewModel.SelectedApp(entry);
            if (launch) m_viewModel.RequestLaunchSaved();
            else m_viewModel.RequestDelete();
            return;
        }
    }
}
