export module Osmium.Core.WindowsCompatibility;

import std;

export namespace Osmium::Core
{
    bool SupportsPrivacyScreen() noexcept;
    bool SupportsVirtualDisplay() noexcept;
}
