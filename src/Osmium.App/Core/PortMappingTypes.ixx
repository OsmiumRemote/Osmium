export module Osmium.Core.PortMappingTypes;

import std;
import winrt.Windows.Foundation;

export namespace Osmium::Core
{
    struct PortMappingRule final
    {
        winrt::guid Id{};
        std::wstring DeviceId;
        std::wstring Name;
        int LocalPort{};
        std::wstring TargetAddress;
        int TargetPort{};
    };

    enum class PortMappingError
    {
        None, InvalidAddress, SessionEnded, RuleInUse, ShellUnavailable, MappingUnavailable,
        ShellDenied, ShellBusy, MappingDenied, MappingBusy, MappingClosed, LocalPortInUse,
        LocalListenFailed, ApprovalTimeout
    };
}
