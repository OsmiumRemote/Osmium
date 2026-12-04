// WebSocketClient.h — Linux host port of AppleHost.mm toolchain: minimal
// RFC6455 WebSocket client for the Osmium signaling channel and the relay
// media channel (see mac/lib/services/signaling/signaling_client.dart and
// services/session/relay_packets.dart for the wire protocol this feeds).
//
// Scope: client role only, text + binary messages, automatic ping/pong and
// close handshake, ws:// over POSIX sockets and wss:// over mbedtls (the
// MobileCrypto dependency), no extensions/compression.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace osmium {
namespace linux_host {

class WebSocketClient {
   public:
    enum class MsgType { None, Text, Binary, Closed };

    WebSocketClient();
    ~WebSocketClient();
    WebSocketClient(const WebSocketClient&) = delete;
    WebSocketClient& operator=(const WebSocketClient&) = delete;

    // url: ws://host[:port][/path[?query]] or wss://... Default ports 80/443.
    bool Connect(const std::string& url, int timeoutMs = 5000);
    bool IsOpen() const;

    bool SendText(const std::string& text);
    bool SendBinary(const uint8_t* data, size_t len);

    // Waits up to timeoutMs for one complete data message. Ping (auto-ponged),
    // pong and close frames are consumed internally. Returns Closed once the
    // socket drops; None on timeout.
    MsgType Poll(int timeoutMs, std::vector<uint8_t>& outPayload);

    void Close();
    const std::string& lastError() const;

   private:
    struct Impl;
    Impl* impl_;
};

}  // namespace linux_host
}  // namespace osmium
