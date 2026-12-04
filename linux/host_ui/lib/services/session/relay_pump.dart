import 'dart:async';
import 'dart:convert';
import 'dart:ffi';
import 'dart:io';
import 'dart:typed_data';

import '../engine/osmium_engine.dart';
import 'relay_packets.dart';
import 'session_signaling.dart';

/// Host-side relay media pump — the Dart port of the daemon's `RelayPump`
/// (`linux/engine/LinuxDaemon.cpp`): a WebSocket carrying 2-byte-LE
/// length-prefixed transport batches both ways (`pollRelayBatch`), bound to
/// the transport via `OsmiumMobile_EnableRelay` once the node signals
/// `relay_peer_ready`.
///
/// Community-relay v2 (route offers / replacement routes) is mac's
/// `_HostRelay.follow` path and stays a Stage 3 item; the basic token relay
/// from `bridge_ready` is what the daemon runs in production.
class HostRelayPump {
  WebSocket? _ws;
  Timer? _pump;
  bool _bound = false;
  bool _closed = false;

  bool get bound => _bound && !_closed;

  /// Opens the relay socket and binds the transport. Returns true when the
  /// relay channel is usable (peer ready within 12s, matching _HostRelay.open).
  Future<bool> open({
    required SessionSignaling signaling,
    required OsmiumEngine engine,
    required Pointer<Void> transport,
    required Uint8List sessionToken16,
    required String relayPath,
    required String sessionId,
    required String relayToken,
    required bool Function() cancelled,
  }) async {
    final uri = buildRelayUri(
      signaling.serverUrl,
      relayPath,
      sessionId,
      relayToken,
      role: 'host',
    );
    WebSocket? ws;
    try {
      ws = await signaling
          .connectSocket(uri)
          .timeout(const Duration(seconds: 8));
    } catch (_) {
      return false;
    }
    if (cancelled()) {
      await ws.close();
      return false;
    }
    _ws = ws;
    final ready = Completer<bool>();
    var mediaAllowed = false;
    var flow = false;
    var sent = 0, acked = 0, received = 0;

    bool bindNative() {
      if (!_bound &&
          !engine.enableRelay(
            transport: transport,
            sessionToken16: sessionToken16,
            label: 'osmium-linux-host-ui',
          )) {
        return false;
      }
      _bound = true;
      return true;
    }

    void ended() {
      if (!ready.isCompleted) ready.complete(false);
    }

    ws.listen(
      (dynamic raw) {
        if (cancelled() || !identical(_ws, ws)) return;
        if (raw is String) {
          try {
            final message = jsonDecode(raw) as Map<String, dynamic>;
            if (message['type'] == 'relay_peer_ready') {
              mediaAllowed = true;
              flow = message['flowControl'] == true;
              if (!ready.isCompleted) ready.complete(bindNative());
            } else if (mediaAllowed && message['type'] == 'relay_ack') {
              final value = message['bytes'];
              if (value is int && value > acked && value <= sent) {
                acked = value;
              }
            }
          } catch (_) {}
        } else if (mediaAllowed && raw is List<int>) {
          if (!ready.isCompleted) ready.complete(bindNative());
          if (!_bound) return;
          engine.pushRelayBatch(
            transport,
            raw is Uint8List ? raw : Uint8List.fromList(raw),
          );
          received += raw.length;
          if (flow && ws!.readyState == WebSocket.open) {
            ws.add('{"type":"relay_ack","bytes":$received}');
          }
        }
      },
      onDone: ended,
      onError: (Object _) => ended(),
      cancelOnError: true,
    );

    _pump = Timer.periodic(const Duration(milliseconds: 2), (_) {
      // Keep at most one extra batch beyond the acknowledgement window
      // (same 768 KiB in-flight cap as the daemon / _HostRelay).
      if (!mediaAllowed ||
          cancelled() ||
          _closed ||
          !identical(_ws, ws) ||
          ws!.readyState != WebSocket.open ||
          (flow && sent - acked >= 768 * 1024)) {
        return;
      }
      final batch = pollRelayBatch(engine, transport);
      if (batch == null) return;
      try {
        ws.add(batch);
        sent += batch.length;
      } catch (_) {}
    });

    final paired =
        await ready.future.timeout(
          const Duration(seconds: 12),
          onTimeout: () => false,
        ) &&
        !_closed &&
        !cancelled();
    if (!paired) close();
    return paired;
  }

  void close() {
    _closed = true;
    _pump?.cancel();
    _pump = null;
    final ws = _ws;
    _ws = null;
    unawaited(ws?.close());
  }
}
