export module Osmium.Core.PortMappingMessages;

import std;
import Osmium.Core.PortMappingTypes;

export namespace Osmium::Core
{
    std::wstring PortMappingErrorMessage(PortMappingError error) noexcept;
}
