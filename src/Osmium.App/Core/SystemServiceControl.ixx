export module Osmium.Core.SystemServiceControl;

import std;

export namespace Osmium::Core
{
    bool IsCurrentProcessElevated() noexcept;
    bool RunElevatedCommand(std::wstring_view arguments) noexcept;
}
