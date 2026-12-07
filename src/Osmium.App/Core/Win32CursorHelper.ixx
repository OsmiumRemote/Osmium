export module Osmium.Core.Win32CursorHelper;

import std;
import winrt.Microsoft.UI.Input;

export namespace Osmium::Core
{
    bool TryCreateMirroredSystemArrowCursor(void** cursorHandle, std::optional<winrt::Microsoft::UI::Input::InputCursor>* inputCursor) noexcept;
    void DestroyCursorHandle(void* cursorHandle) noexcept;
}
