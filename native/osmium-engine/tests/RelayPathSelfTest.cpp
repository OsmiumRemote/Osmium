#include "RelayPathPolicy.h"

#include <cassert>
#include <optional>

namespace
{
    bool RunProbe(uint16_t droppedPerWindow, bool peerReady, bool paced = false)
    {
        using namespace osmium;
        uint64_t now = 1;
        std::optional<proto::P2pPathProbePayload> onWire;
        const relaypath::ProbeResult expected(paced);
        const bool verified = relaypath::VerifyProbe(
            [&] { return now; },
            [&](const proto::P2pPathProbePayload& outgoing)
            {
                if (outgoing.sample < expected.windowSize * expected.windows &&
                    outgoing.sample % expected.windowSize < droppedPerWindow) return;
                onWire = outgoing;
                onWire->hdr.type = static_cast<uint8_t>(proto::AppPacketType::P2pPathProbe);
                onWire->ready = peerReady && outgoing.ready;
            },
            [&](std::vector<uint8_t>& incoming)
            {
                now += 4;
                if (!onWire) return 0;
                incoming.resize(sizeof(*onWire));
                std::memcpy(incoming.data(), &*onWire, incoming.size());
                onWire.reset();
                return static_cast<int>(incoming.size());
            },
            [] { return false; }, paced);
        if (paced && verified) assert(now >= 3000);
        return verified;
    }
}

int main()
{
    assert(RunProbe(0, true));
    assert(RunProbe(5, true));
    assert(!RunProbe(6, true));
    assert(!RunProbe(0, false));
    assert(RunProbe(1, true, true));
    assert(!RunProbe(2, true, true));
    assert(!RunProbe(0, false, true));

    osmium::relaypath::RelayCycleBudget cycles;
    for (int i = 0; i < 5; ++i) assert(!cycles.RecordReturn(true));
    assert(cycles.RecordReturn(true));
    assert(osmium::relaypath::RelayCycleBudget{}.RecordReturn(false));
    assert(osmium::relaypath::RetryDelayMs(15000, 0) == 15000);
    assert(osmium::relaypath::RetryDelayMs(15000, 999) == 90000);
    assert(osmium::relaypath::NextProbeRound(UINT16_MAX) == 1);
    assert(osmium::relaypath::IsNewProbeRound(1, UINT16_MAX));
    assert(!osmium::relaypath::IsNewProbeRound(UINT16_MAX, 1));

    using osmium::relaypath::IdleDirectKeepaliveDue;
    assert(!IdleDirectKeepaliveDue(2000, 0, 0));
    assert(!IdleDirectKeepaliveDue(1999, 1000, 0));
    assert(IdleDirectKeepaliveDue(2000, 1000, 0));
    assert(!IdleDirectKeepaliveDue(2500, 1000, 2000));
    assert(IdleDirectKeepaliveDue(3000, 1000, 2000));
    assert(!IdleDirectKeepaliveDue(1800, 2100, 0));

    constexpr uint64_t promotedAt = 1000;
    osmium::relaypath::DirectHealth loss;
    assert(!loss.ShouldReturn(2000, promotedAt, 2000, 2000, 1500, false));
    assert(!loss.ShouldReturn(3000, promotedAt, 3000, 3000, 1500, false));
    assert(!loss.ShouldReturn(4800, promotedAt, 4800, 4800, 100, false));
    assert(!loss.ShouldReturn(5000, promotedAt, 5000, 5000, 1500, false));
    assert(loss.ShouldReturn(7200, promotedAt, 7200, 7200, 1500, false));

    osmium::relaypath::DirectHealth noMedia;
    assert(!noMedia.ShouldReturn(2800, promotedAt, 1000, 0, 0, false));
    assert(noMedia.ShouldReturn(2800, promotedAt, 1000, 2600, 0, false));
    assert(!noMedia.ShouldReturn(2600, promotedAt, 0, 2500, 0, false));
    assert(noMedia.ShouldReturn(2700, promotedAt, 0, 2600, 0, false));
    assert(!noMedia.ShouldReturn(2700, 2750, 1000, 2600, 0, false));

    osmium::relaypath::DirectHealth afterSwitch{2000};
    assert(!afterSwitch.ShouldReturn(4600, 3000, 4600, 4600, 1500, false));
    assert(afterSwitch.ShouldReturn(6800, 3000, 6800, 6800, 1500, false));

    osmium::relaypath::DirectHealth reassembly;
    assert(!reassembly.ShouldReturn(3000, promotedAt, 3000, 3000, 0, true));
    assert(!reassembly.ShouldReturn(6200, promotedAt, 6200, 3000, 0, true));
    assert(reassembly.ShouldReturn(6200, promotedAt, 6200, 6000, 0, true));

    osmium::relaypath::MediaPathHealth live;
    assert(live.Update(3000, 2990, 0, 21, false) == 0);
    assert(live.Update(3200, 3190, 7309, 21, true) == 3200);
    assert(live.Update(6000, 5990, 5900, 21, true) == 3200);
    assert(live.Update(6300, 6290, 0, 21, false) == 0);
    assert(live.Update(7000, 5000, 0, 21, false) == 5000);
    assert(live.Update(7020, 7010, 0, 21, false) == 0);
    assert(live.Update(7400, 7390, 0, 330, false) == 7400);
}
