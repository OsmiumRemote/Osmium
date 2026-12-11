export module Osmium.UI.Xaml.Control.Dialog.ContentDialogFactory;

import std;
import winrt.Microsoft.UI.Xaml;
import winrt.Microsoft.UI.Xaml.Controls;
import Osmium.Core.Utils.Message;

export namespace Osmium::UI::Xaml::Control::Dialog
{
    struct ContentDialogFactory final
    {
        static winrt::Microsoft::UI::Xaml::Controls::ContentDialog CreateStandardContentDialog(
            winrt::Microsoft::UI::Xaml::XamlRoot const& xamlRoot)
        {
            if (!xamlRoot) throw std::invalid_argument("A ContentDialog requires a XamlRoot.");

            winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog;
            dialog.XamlRoot(xamlRoot);
            dialog.DefaultButton(winrt::Microsoft::UI::Xaml::Controls::ContentDialogButton::Close);
            dialog.CloseButtonText(ResourceGetString(L"Assist_OkBtn"));
            dialog.IsPrimaryButtonEnabled(false);
            dialog.IsSecondaryButtonEnabled(false);
            return dialog;
        }
    };
}
