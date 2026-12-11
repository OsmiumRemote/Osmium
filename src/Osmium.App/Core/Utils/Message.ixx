export module Osmium.Core.Utils.Message;

import winrt_base;

export namespace Osmium::Core::Utils::Message
{
    enum Severity
    {
        Info = 0,
        Warn,
        Error
    };

    void ShowMessageBox(const wchar_t* message, Severity level);
    void ShowErrorMessage(const wchar_t* title, const wchar_t* message);

}

export winrt::hstring ResourceGetString(const wchar_t* resourceId);
