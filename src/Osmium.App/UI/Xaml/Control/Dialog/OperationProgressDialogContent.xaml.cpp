#include "XamlWorkaround.h"
#include "UI/Xaml/Control/Dialog/OperationProgressDialogContent.xaml.h"
#include "Generated Files/UI/Xaml/Control/Dialog/OperationProgressDialogContent.xaml.g.hpp"
#if __has_include("UI/Xaml/Control/Dialog/OperationProgressDialogContent.g.cpp")
#include "UI/Xaml/Control/Dialog/OperationProgressDialogContent.g.cpp"
#endif

import std;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import Osmium.Core.LocalizationService;

namespace winrt::Osmium::UI::Xaml::Control::Dialog::implementation
{
    OperationProgressDialogContent::OperationProgressDialogContent()
    {
        InitializeComponent();
    }

    void OperationProgressDialogContent::SetDescription(hstring const& description)
    {
        DescriptionText().Text(description);
    }

    void OperationProgressDialogContent::UpdateProgress(std::uint64_t current, std::uint64_t total)
    {
        if (!total)
        {
            ProgressIndicator().IsIndeterminate(true);
            ProgressIndicator().Value(0);
            StatusText().Text(L"");
            return;
        }

        const auto completed = std::min(current, total);
        const double percent = static_cast<double>(completed) / static_cast<double>(total) * 100.0;
        ProgressIndicator().IsIndeterminate(false);
        ProgressIndicator().Value(percent);
        const std::array arguments{ std::to_wstring(completed), std::to_wstring(total), std::format(L"{:.1f}", percent) };
        StatusText().Text(hstring(::Osmium::Core::LocalizationService::Format(
            L"OperationProgressDialog_ProgressFmt", arguments)));
    }

    void OperationProgressDialogContent::CompleteOperation(bool success, hstring const& message)
    {
        ProgressIndicator().IsIndeterminate(false);
        ProgressIndicator().Value(100);
        StatusText().Text(message.empty()
                          ? hstring(::Osmium::Core::LocalizationService::GetString(
                              success ? L"OperationProgressDialogCompleted" : L"OperationProgressDialogFailed"))
                          : message);
    }
}
