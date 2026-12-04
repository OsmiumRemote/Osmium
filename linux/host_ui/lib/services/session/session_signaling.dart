import 'dart:io';

import '../signaling/signaling_client.dart';

/// The host-side slice of [SignalingClient] the session bridge needs.
///
/// mac's `HostSessionController` talks to the concrete client; the Linux port
/// routes through this interface so the full connect flow can be driven by a
/// fake in tests without a live socket. [SignalingClientSessionBridge] is the
/// production adapter and delegates 1:1.
abstract class SessionSignaling {
  Stream<IncomingConnectEvent> get incomingConnectStream;

  /// `connect_auth`: (sessionId, clientDeviceId, authTagBase64, boundAuth).
  /// boundAuth (upstream b3da7ce): the client proved the bound auth tag.
  Stream<(String, String, String, bool)> get hostAuthStream;
  Stream<BridgeReadyEvent> get bridgeReadyStream;

  /// `relay_fallback`: cloud-relay allocations granted on request.
  Stream<RelayFallbackEvent> get relayFallbackStream;

  /// `session_end` from the peer: (sessionId, reason).
  Stream<(String, String)> get sessionEndedStream;

  String get serverUrl;
  String get advertisedStunHost;
  int get advertisedStunPort;

  (String?, int) stunEndpoint({
    required bool relayOnly,
    required int portOverride,
  });

  bool sendJson(Map<String, dynamic> payload);

  bool sendConnectAuthVerified({
    required String sessionId,
    required String targetClientDeviceId,
    String? candidatesJson,
    String? audioCandidatesJson,
    bool independentAudio = true,
  });

  void sendBridgeCandidates({
    required String sessionId,
    required String candidatesJson,
    String audioCandidatesJson = '[]',
    bool independentAudio = true,
  });

  void sendSessionConfirm({required String sessionId});

  /// Requests a cloud-relay allocation (sent only when none has arrived yet —
  /// upstream 730ee7a guard `!fallback.isCompleted`).
  void sendRelayFallback({required String sessionId});

  /// Waits for a relay allocation granted in answer to [offer].
  Future<RelayFallbackEvent> waitForRelayAllocation(
    Future<RelayFallbackEvent> offer, {
    required String sessionId,
    required String channel,
    required bool Function() cancelled,
  });

  void sendSessionEnd({
    required String sessionId,
    required String targetDeviceId,
    required String reason,
    bool failed = false,
    String role = 'client',
  });

  /// Used by the relay pump; keeps the proxy policy of the real client.
  Future<WebSocket> connectSocket(Uri uri, {Map<String, dynamic>? headers});
}

/// Production adapter over the reused Dart [SignalingClient].
class SignalingClientSessionBridge implements SessionSignaling {
  SignalingClientSessionBridge(this._client);

  final SignalingClient _client;

  @override
  Stream<IncomingConnectEvent> get incomingConnectStream =>
      _client.incomingConnectStream;

  @override
  Stream<(String, String, String, bool)> get hostAuthStream => _client.hostAuthStream;

  @override
  Stream<BridgeReadyEvent> get bridgeReadyStream =>
      _client.bridgeReadyStream;

  @override
  Stream<RelayFallbackEvent> get relayFallbackStream =>
      _client.relayFallbackStream;

  @override
  Stream<(String, String)> get sessionEndedStream =>
      _client.sessionEndedStream;

  @override
  String get serverUrl => _client.serverUrl;

  @override
  String get advertisedStunHost => _client.advertisedStunHost;

  @override
  int get advertisedStunPort => _client.advertisedStunPort;

  @override
  (String?, int) stunEndpoint({
    required bool relayOnly,
    required int portOverride,
  }) => _client.stunEndpoint(relayOnly: relayOnly, portOverride: portOverride);

  @override
  bool sendJson(Map<String, dynamic> payload) => _client.sendJson(payload);

  @override
  void sendRelayFallback({required String sessionId}) =>
      _client.sendRelayFallback(sessionId: sessionId);

  @override
  Future<RelayFallbackEvent> waitForRelayAllocation(
    Future<RelayFallbackEvent> offer, {
    required String sessionId,
    required String channel,
    required bool Function() cancelled,
  }) => _client.waitForRelayAllocation(
    offer,
    sessionId: sessionId,
    channel: channel,
    cancelled: cancelled,
  );

  @override
  bool sendConnectAuthVerified({
    required String sessionId,
    required String targetClientDeviceId,
    String? candidatesJson,
    String? audioCandidatesJson,
    bool independentAudio = true,
  }) => _client.sendConnectAuthVerified(
    sessionId: sessionId,
    targetClientDeviceId: targetClientDeviceId,
    candidatesJson: candidatesJson,
    audioCandidatesJson: audioCandidatesJson,
    independentAudio: independentAudio,
  );

  @override
  void sendBridgeCandidates({
    required String sessionId,
    required String candidatesJson,
    String audioCandidatesJson = '[]',
    bool independentAudio = true,
  }) => _client.sendBridgeCandidates(
    sessionId: sessionId,
    candidatesJson: candidatesJson,
    audioCandidatesJson: audioCandidatesJson,
    independentAudio: independentAudio,
  );

  @override
  void sendSessionConfirm({required String sessionId}) =>
      _client.sendSessionConfirm(sessionId: sessionId);

  @override
  void sendSessionEnd({
    required String sessionId,
    required String targetDeviceId,
    required String reason,
    bool failed = false,
    String role = 'client',
  }) => _client.sendSessionEnd(
    sessionId: sessionId,
    targetDeviceId: targetDeviceId,
    reason: reason,
    failed: failed,
    role: role,
  );

  @override
  Future<WebSocket> connectSocket(Uri uri, {Map<String, dynamic>? headers}) =>
      _client.connectSocket(uri, headers: headers);
}
