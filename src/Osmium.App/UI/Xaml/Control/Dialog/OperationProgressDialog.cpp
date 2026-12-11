module;

#include "XamlWorkaround.h"

module Osmium.UI.Xaml.Control.Dialog.OperationProgressDialog;

import winrt.Osmium.UI.Xaml.Control.Dialog;
import Osmium.Core.Utils.Message;
import Osmium.UI.Xaml.Control.Dialog.ContentDialogFactory;

namespace Osmium::UI::Xaml::Control::Dialog
{
    OperationProgressDialog::OperationProgressDialog(
        winrt::hstring const& title, winrt::hstring const& description,
        winrt::Microsoft::UI::Xaml::XamlRoot const& xamlRoot)
        : m_dialog(ContentDialogFactory::CreateStandardContentDialog(xamlRoot)),
        m_content(winrt::Osmium::UI::Xaml::Control::Dialog::OperationProgressDialogContent{})
    {
        m_dialog.Title(winrt::box_value(title));
        m_dialog.CloseButtonText(ResourceGetString(L"Dialog_Cancel"));
        m_dialog.Content(m_content);
        m_content.SetDescription(description);
    }

    winrt::Windows::Foundation::IAsyncOperation<winrt::Microsoft::UI::Xaml::Controls::ContentDialogResult>
        OperationProgressDialog::ShowAsync()
    {
        return m_dialog.ShowAsync();
    }

    void OperationProgressDialog::UpdateProgress(std::uint64_t current, std::uint64_t total)
    {
        m_content.UpdateProgress(current, total);
    }

    void OperationProgressDialog::CompleteOperation(bool success, winrt::hstring const& message)
    {
        m_content.CompleteOperation(success, message);
    }

    void OperationProgressDialog::Close()
    {
        if (m_dialog) m_dialog.Hide();
    }
}
