module;

#include <windows.h>

module Osmium.UI.Shell.PopupCornerHelper;

import std;
import winrt.base;
import winrt.Microsoft.UI.Dispatching;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Microsoft.UI.Xaml.Media;

namespace Osmium::UI::Shell
{
    namespace
    {
        constexpr double PopupRadius = 8.0;
        std::mutex AttachedControlMutex;
        std::unordered_set<void*> AttachedComboBoxes;
        std::unordered_set<void*> AttachedFlyouts;

        void AttachComboBox(winrt::Microsoft::UI::Xaml::Controls::ComboBox const& combo)
        {
            {
                std::scoped_lock lock(AttachedControlMutex);
                if (!AttachedComboBoxes.insert(winrt::get_abi(combo)).second) return;
            }
            const auto root = combo.XamlRoot();
            const auto queue = combo.DispatcherQueue();
            combo.DropDownOpened([root, queue](auto&&, auto&&)
                                 {
                                     RoundOpenPopups(root);
                                     if (queue)
                                     {
                                         queue.TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::High,
                                                          [root]
                                                          {
                                                              RoundOpenPopups(root);
                                                          });
                                         queue.TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Normal,
                                                          [root]
                                                          {
                                                              RoundOpenPopups(root);
                                                          });
                                     }
                                 });
        }

        void ApplyPopupCorners(winrt::Microsoft::UI::Xaml::UIElement const& child)
        {
            const winrt::Microsoft::UI::Xaml::CornerRadius corner{ PopupRadius };
            if (auto border = child.try_as<winrt::Microsoft::UI::Xaml::Controls::Border>()) border.CornerRadius(corner);
            if (auto menu = child.try_as<winrt::Microsoft::UI::Xaml::Controls::Primitives::MenuFlyoutPresenter>()) menu.CornerRadius(corner);
            if (auto flyout = child.try_as<winrt::Microsoft::UI::Xaml::Controls::Primitives::FlyoutPresenter>()) flyout.CornerRadius(corner);

            std::vector<winrt::Microsoft::UI::Xaml::DependencyObject> pending{ child };
            while (!pending.empty())
            {
                auto current = std::move(pending.back());
                pending.pop_back();
                if (auto popupBorder = current.try_as<winrt::Microsoft::UI::Xaml::Controls::Border>();
                    popupBorder && popupBorder.Name() == L"PopupBorder") popupBorder.CornerRadius(corner);
                const auto count = winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper::GetChildrenCount(current);
                for (int index = 0; index < count; ++index)
                    pending.push_back(winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper::GetChild(current, index));
            }
        }
    }

    void RoundOpenPopups(winrt::Microsoft::UI::Xaml::XamlRoot const& root) noexcept
    {
        if (!root) return;
        try
        {
            for (auto const& popup : winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root))
                if (auto child = popup.Child()) ApplyPopupCorners(child);
        }
        catch (...)
        {
        }
    }

    void AttachMenuFlyoutCornerBehavior(winrt::Microsoft::UI::Xaml::Controls::MenuFlyout const& flyout,
                                        winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor)
    {
        if (!flyout || !anchor) return;
        {
            std::scoped_lock lock(AttachedControlMutex);
            if (!AttachedFlyouts.insert(winrt::get_abi(flyout)).second) return;
        }
        flyout.Opened([root = anchor.XamlRoot(), queue = anchor.DispatcherQueue()](auto&&, auto&&)
                      {
                          RoundOpenPopups(root);
                          if (queue)
                          {
                              queue.TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::High,
                                               [root]
                                               {
                                                   RoundOpenPopups(root);
                                               });
                              queue.TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Normal,
                                               [root]
                                               {
                                                   RoundOpenPopups(root);
                                               });
                          }
                      });
    }

    void AttachPopupCornerBehavior(winrt::Microsoft::UI::Xaml::Window const& window)
    {
        if (!window) return;
        auto root = window.Content().as<winrt::Microsoft::UI::Xaml::UIElement>();
        root.AddHandler(winrt::Microsoft::UI::Xaml::UIElement::PointerPressedEvent(),
                        winrt::Microsoft::UI::Xaml::Input::PointerEventHandler([xamlRoot = root.XamlRoot()](auto&&, auto&&)
                                                                               {
                                                                                   RoundOpenPopups(xamlRoot);
                                                                               }), true);
        root.AddHandler(winrt::Microsoft::UI::Xaml::UIElement::KeyDownEvent(),
                        winrt::Microsoft::UI::Xaml::Input::KeyEventHandler([xamlRoot = root.XamlRoot()](auto&&, auto&&)
                                                                           {
                                                                               RoundOpenPopups(xamlRoot);
                                                                           }), true);
        std::vector<winrt::Microsoft::UI::Xaml::DependencyObject> pending{ root };
        while (!pending.empty())
        {
            auto current = std::move(pending.back());
            pending.pop_back();
            if (auto combo = current.try_as<winrt::Microsoft::UI::Xaml::Controls::ComboBox>()) AttachComboBox(combo);
            const auto count = winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper::GetChildrenCount(current);
            for (int index = 0; index < count; ++index)
                pending.push_back(winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper::GetChild(current, index));
        }
        RoundOpenPopups(root.XamlRoot());
    }
}
