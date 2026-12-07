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

        PortMappingBridge(bool isHost, PacketSender sender, Approval approve = {}, Approval approveShell = {});
        ~PortMappingBridge();
        PortMappingBridge(PortMappingBridge const&) = delete;
        PortMappingBridge& operator=(PortMappingBridge const&) = delete;

        PortMappingError StartMapping(PortMappingRule const& rule, std::uint16_t* boundLocalPort = nullptr,
            std::stop_token cancellation = {});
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
