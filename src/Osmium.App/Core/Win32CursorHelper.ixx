export module Osmium.Core.Win32CursorHelper;

import std;
import winrt.Microsoft.UI.Input;

export namespace Osmium::Core
{
    std::optional<winrt::Microsoft::UI::Input::InputCursor> CreateBitmapCursor(
        std::span<std::uint8_t const> pixels, int width, int height, int hotX, int hotY,
        bool hasColor, void** cursorHandle) noexcept;
    bool TryCreateMirroredSystemArrowCursor(void** cursorHandle, std::optional<winrt::Microsoft::UI::Input::InputCursor>* inputCursor) noexcept;
    void DestroyCursorHandle(void* cursorHandle) noexcept;
}
