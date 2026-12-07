module;
#include <windows.h>
#include <VersionHelpers.h>
module Osmium.Core.WindowsCompatibility;

import std;

namespace Osmium::Core
{
    bool SupportsPrivacyScreen() noexcept { return IsWindows10Version1903OrGreater(); }
    bool SupportsVirtualDisplay() noexcept { return IsWindows10Version1809OrGreater(); }
}
