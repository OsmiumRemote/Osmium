export module Osmium.Core.WakeOnLan;

import std;

export namespace Osmium::Core
{
    struct WakeOnLanResult
    {
        int packetsSent{};
        int macsCount{};
    };

    struct LocalPowerProfile
    {
        bool allowRemotePower{};
        bool wolReady{};
        std::vector<std::wstring> macAddresses;
        std::vector<std::wstring> broadcastAddresses;
    };

    bool TryParseMacAddress(std::wstring_view text, std::uint8_t (&mac)[6]) noexcept;
    WakeOnLanResult SendMagicPackets(std::wstring_view macAddress, std::wstring_view broadcastAddress = {});
    LocalPowerProfile CollectLocalPowerProfile(bool allowRemotePower);
}
