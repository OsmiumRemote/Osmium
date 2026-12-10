export module Osmium.Core.PortMappingProtocol;

import std;
import Osmium.Core.AuxTransferTypes;

export namespace Osmium::Core
{
    enum class PortMappingCommand : std::uint8_t
    {
        Allow = 1, Allowed, Stop, Open, Opened, Data, End, Reset, AllowShell,
        OpenTerminal, TerminalOpened, TerminalInput, TerminalOutput, TerminalResize, TerminalClosed
    };

    struct PortMappingPacket final
    {
        PortMappingCommand Command{};
        std::uint32_t Id{};
        std::vector<std::byte> Payload;
    };

    bool IsValidPortMappingAddress(std::wstring_view address) noexcept;
    std::vector<std::byte> EncodePortMappingPacket(PortMappingCommand command, std::uint32_t id,
        std::span<std::byte const> payload = {});
    std::optional<PortMappingPacket> DecodePortMappingPacket(std::span<std::byte const> packet);
}
