export module Osmium.UI.Xaml.Control.Dialog.OperationProgressDialog;

import std;
import winrt.Windows.Foundation;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import winrt.Osmium.UI.Xaml.Control.Dialog;
import Osmium.UI.Xaml.Control.Dialog.ContentDialogFactory;

export namespace Osmium::UI::Xaml::Control::Dialog
{
    class OperationProgressDialog final
    {
    public:
        OperationProgressDialog(winrt::hstring const& title, winrt::hstring const& description,
                                winrt::Microsoft::UI::Xaml::XamlRoot const& xamlRoot);

        // All calls that touch the dialog or its content must be made on the creating UI dispatcher.
        winrt::Windows::Foundation::IAsyncOperation<winrt::Microsoft::UI::Xaml::Controls::ContentDialogResult> ShowAsync();
        void UpdateProgress(std::uint64_t current, std::uint64_t total);
        void CompleteOperation(bool success, winrt::hstring const& message = L"");
        void Close();
        winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const
        {
            return m_dialog;
        }

    private:
        winrt::Microsoft::UI::Xaml::Controls::ContentDialog m_dialog{ nullptr };
        winrt::Osmium::UI::Xaml::Control::Dialog::OperationProgressDialogContent m_content{ nullptr };
    };
}
