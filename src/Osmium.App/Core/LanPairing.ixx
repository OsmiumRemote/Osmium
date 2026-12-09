export module Osmium.Core.LanPairing;

import std;
export import Osmium.Core.LanProtocol;

export namespace Osmium::Core
{
    std::wstring ExchangeLanPairingCode(LanChannel& channel, LanIdentity const& identity,
        bool host, std::stop_token cancellation, LanDeadline deadline = LanDeadline::max());
}
