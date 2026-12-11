#pragma once

import std;
import winrt_base;
import winrt.Microsoft.UI.Xaml.Controls;
#include "UI/Xaml/Control/Dialog/OperationProgressDialogContent.g.h"

namespace winrt::Osmium::UI::Xaml::Control::Dialog::implementation
{
    struct OperationProgressDialogContent : OperationProgressDialogContentT<OperationProgressDialogContent>
    {
        OperationProgressDialogContent();
        void SetDescription(winrt::hstring const& description);
        void UpdateProgress(std::uint64_t current, std::uint64_t total);
        void CompleteOperation(bool success, winrt::hstring const& message);
    };
}

namespace winrt::Osmium::UI::Xaml::Control::Dialog::factory_implementation
{
    struct OperationProgressDialogContent : OperationProgressDialogContentT<
        OperationProgressDialogContent, implementation::OperationProgressDialogContent>
    {
    };
}
