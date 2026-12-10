export module Osmium.Core.PortMappingBridge;

import std;
import winrt.Windows.Foundation;
import Osmium.Core.PortMappingProtocol;
import Osmium.Core.PortMappingTypes;

export namespace Osmium::Core
{
    class PortMappingBridge final
    {
    public:
        using PacketSender = std::function<bool(std::span<std::byte const>)>;
        using Approval = std::function<bool(std::wstring_view address, int port, std::stop_token cancellation)>;
        using ShellApproval = std::function<bool(bool direct, std::stop_token cancellation)>;

        PortMappingBridge(bool isHost, PacketSender sender, Approval approve = {}, ShellApproval approveShell = {});
        ~PortMappingBridge();
        PortMappingBridge(PortMappingBridge const&) = delete;
        PortMappingBridge& operator=(PortMappingBridge const&) = delete;

        PortMappingError StartMapping(PortMappingRule const& rule, std::uint16_t* boundLocalPort = nullptr,
            std::stop_token cancellation = {});
        PortMappingError OpenTerminal(std::stop_token cancellation = {});
        bool ReadTerminalOutput(std::vector<std::byte>& output, std::stop_token cancellation = {});
        bool WriteTerminalInput(std::span<std::byte const> input) noexcept;
        bool ResizeTerminal(std::uint32_t columns, std::uint32_t rows) noexcept;
        void CloseTerminal(bool notifyPeer = true) noexcept;
        void StopMapping(winrt::guid const& ruleId) noexcept;
        bool IsActive(winrt::guid const& ruleId) const noexcept;
        bool IsPending(winrt::guid const& ruleId) const noexcept;
        void HandlePacket(std::span<std::byte const> packet) noexcept;
        void Stop() noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
