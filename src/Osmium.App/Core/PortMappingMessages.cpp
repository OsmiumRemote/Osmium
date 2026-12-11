module;

#include <windows.h>

module Osmium.Core.PortMappingMessages;

import std;
import Osmium.Core.LocalizationService;
import Osmium.Core.PortMappingTypes;

namespace Osmium::Core
{
    std::wstring PortMappingErrorMessage(PortMappingError error) noexcept
    {
        std::wstring_view key;
        switch (error)
        {
        case PortMappingError::None: return {};
        case PortMappingError::InvalidAddress: key = L"PortMapping_ErrorInvalidAddress"; break;
        case PortMappingError::SessionEnded: key = L"PortMapping_ErrorSessionEnded"; break;
        case PortMappingError::RuleInUse: key = L"PortMapping_ErrorRuleInUse"; break;
        case PortMappingError::ShellUnavailable: key = L"PortMapping_ErrorShellUnavailable"; break;
        case PortMappingError::MappingUnavailable: key = L"PortMapping_ErrorMappingUnavailable"; break;
        case PortMappingError::ShellDenied: key = L"PortMapping_ErrorShellDenied"; break;
        case PortMappingError::ShellBusy: key = L"PortMapping_ErrorShellBusy"; break;
        case PortMappingError::MappingDenied: key = L"PortMapping_ErrorMappingDenied"; break;
        case PortMappingError::MappingBusy: key = L"PortMapping_ErrorMappingBusy"; break;
        case PortMappingError::MappingClosed: key = L"PortMapping_ErrorMappingClosed"; break;
        case PortMappingError::LocalPortInUse: key = L"PortMapping_ErrorLocalPortInUse"; break;
        case PortMappingError::LocalListenFailed: key = L"PortMapping_ErrorLocalListenFailed"; break;
        case PortMappingError::ApprovalTimeout: key = L"PortMapping_ErrorApprovalTimeout"; break;
        }
        return LocalizationService::GetString(key.empty() ? L"PortMapping_ErrorMappingUnavailable" : key);
    }
}
