import 'dart:async';
import 'dart:convert';
import 'dart:ffi';
import 'dart:isolate';
import 'dart:math';

import 'package:flutter/foundation.dart';

import '../engine/osmium_engine.dart';
import '../signaling/signaling_client.dart';
import '../storage/host_log.dart';
import 'aux_channel.dart';
import 'linux_clipboard_bridge.dart';
import 'relay_pump.dart';
import 'session_signaling.dart';

enum HostSessionPhase { idle, connecting, streaming }

bool _defaultDaemonActive() => false;

/// Linux host session bridge (Stage 2): the Dart port of the orchestration in
/// `mac/lib/services/session/host_session_controller.dart::_connect`, trimmed
/// to the MVP surface — incoming connect → access-code verify (temporary code
/// and/or fixed code, constant-time tag compare) → connect_challenge /
/// connect_auth_verified / bridge_ready → relay-first transport (daemon
/// `RelayPump` policy) with direct-punch fallback → `OsmiumLinux_StartHostConfigured`
/// → status/aux/gamepad pumps → teardown.
///
/// Engine operations are injectable (mac's DI pattern) so the whole flow runs
/// against fakes in `test/host_session_flow_test.dart`.
class HostSessionController extends ChangeNotifier {
  HostSessionController(
    this._signaling,
    this._engine, {
    required String Function() accessCode,
    String? Function()? fixedAccessCode,
    bool Function()? daemonActive,
    Future<(int, String)?> Function(String? stun, int port)? createTransport,
    Future<(int, String)?> Function()? createLocalTransport,
    Future<bool> Function(int address, Uint8List token, String candidates)?
    punchPeer,
    Future<(int, int)> Function(
      int address,
      Uint8List tag,
      bool viewOnly,
      bool captureAudio,
      int timeout,
    )?
    startHost,
    Future<void> Function(int address)? stopHost,
    bool enableClipboard = true,
  }) : _accessCode = accessCode,
       _fixedAccessCode = fixedAccessCode,
       _daemonActive = daemonActive ?? _defaultDaemonActive,
       _createTransportFn = createTransport ?? _createTransport,
       _createLocalTransportFn = createLocalTransport ?? _createLocalTransport,
       _punchFn = punchPeer ?? _punch,
       _startHostFn = startHost ?? _startHost,
       _stopHostFn = stopHost ?? _stopHost,
       _enableClipboard = enableClipboard {
    _incoming = _signaling.incomingConnectStream.listen(_connect);
    _ended = _signaling.sessionEndedStream.listen((event) {
      if (_attempt?.request.sessionId == event.$1.toUpperCase()) {
        _end(notifyPeer: false);
      }
    });
  }

  final SessionSignaling _signaling;
  final OsmiumEngine _engine;
  final String Function() _accessCode;
  final String? Function()? _fixedAccessCode;
  final bool Function() _daemonActive;
  final Future<(int, String)?> Function(String? stun, int port)
  _createTransportFn;
  final Future<(int, String)?> Function() _createLocalTransportFn;
  final Future<bool> Function(int address, Uint8List token, String candidates)
  _punchFn;
  final Future<(int, int)> Function(
    int address,
    Uint8List tag,
    bool viewOnly,
    bool captureAudio,
    int timeout,
  )
  _startHostFn;
  final Future<void> Function(int address) _stopHostFn;
  final bool _enableClipboard;

  late final StreamSubscription<IncomingConnectEvent> _incoming;
  late final StreamSubscription<(String, String)> _ended;
  _HostAttempt? _attempt;
  String? _lastError;
  bool _disposed = false;

  // -------------------------------------------------------------------
  // UI state
  // -------------------------------------------------------------------

  HostSessionPhase get phase {
    final attempt = _attempt;
    if (attempt == null) return HostSessionPhase.idle;
    return attempt.streaming
        ? HostSessionPhase.streaming
        : HostSessionPhase.connecting;
  }

  /// Name of the connected controller ("current client name"), null when idle.
  String? get controllerName {
    final attempt = _attempt;
    if (attempt == null) return null;
    final name = attempt.request.clientName.trim();
    return name.isEmpty ? attempt.request.clientId : name;
  }
  String? get sessionId => _attempt?.request.sessionId;
  DateTime? get streamingSince => _attempt?.streamingSince;
  bool get streaming => _attempt?.streaming == true;
  String? get lastError => _lastError;

  /// User-triggered disconnect: cancels the engine transport (unblocks
  /// StartHostConfigured / the status loop) and signals session_end.
  void disconnect() => _end(notifyPeer: true);

  // -------------------------------------------------------------------
  // Session flow
  // -------------------------------------------------------------------

  static final _sessionIdPattern = RegExp(r'^[0-9A-F]{32}$');

  /// Constant-time auth tag compare (mac `_validTag`, verbatim).
  static bool _validTag(String encoded, Uint8List expected) {
    if (encoded.length != 44) return false;
    try {
      final actual = base64Decode(encoded);
      if (actual.length != 32) return false;
      var diff = 0;
      for (var i = 0; i < 32; i++) {
        diff |= actual[i] ^ expected[i];
      }
      return diff == 0;
    } on FormatException {
      return false;
    }
  }

  void _changed() {
    // A session flow may unwind asynchronously after dispose(); stay silent.
    if (_disposed) return;
    notifyListeners();
  }

  void _end({bool notifyPeer = true}) {
    final attempt = _attempt;
    if (attempt == null || attempt.cancelled.isCompleted) return;
    attempt.cancelled.complete();
    final transport = attempt.transport;
    if (transport != null) _engine.cancelHostTransport(transport);
    final audio = attempt.audioTransport;
    if (audio != null) _engine.cancelHostTransport(audio);
    if (notifyPeer) _signalEnd(attempt.request);
  }

  void _signalEnd(IncomingConnectEvent request, {bool failed = false}) {
    _signaling.sendSessionEnd(
      sessionId: request.sessionId,
      targetDeviceId: request.clientId,
      reason: failed ? 'Linux host session failed' : 'Host stopped session',
      role: 'host',
      failed: failed,
    );
  }

  void _reject(IncomingConnectEvent request, String code, String reason) {
    _signaling.sendJson({
      'type': 'connect_reject',
      'sessionId': request.sessionId,
      'targetClientDeviceId': request.clientId,
      'code': code,
      'reason': reason,
    });
    HostLog.info('[HostSession] reject ${request.sessionId}: $code ($reason)');
  }

  Future<void> _connect(IncomingConnectEvent request) async {
    final sid = request.sessionId;
    if (!_sessionIdPattern.hasMatch(sid) || request.clientId.isEmpty) return;
    if (request.extendedDisplay) {
      // Virtual displays are engine stubs on Linux (LinuxHost.h).
      return _reject(
        request,
        'FORBIDDEN',
        'Extended display is not supported on Linux yet',
      );
    }
    if (request.webRtc) {
      return _reject(request, 'TRANSPORT_ERROR', 'Linux host does not support WebRTC');
    }
    if (_daemonActive()) {
      return _reject(
        request,
        'REMOTE_DISABLED',
        'osmium-linux-daemon is running; stop it to accept sessions in the UI',
      );
    }
    if (_attempt != null) {
      if (_attempt!.request.sessionId != sid) {
        _reject(request, 'HOST_BUSY', 'Linux host is busy');
      }
      return;
    }

    final attempt = _HostAttempt(request);
    _attempt = attempt;
    _lastError = null;
    _changed();
    HostLog.info(
      '[HostSession] incoming connect: session=$sid client=${request.clientId} '
      '(${request.clientName}) viewOnly=${request.viewOnly}',
    );

    // sessionId is a 32-hex string; the sessionToken16 is its raw bytes
    // (daemon `SessionTokenFromId`, host_session_controller.dart::_connect).
    final token = Uint8List.fromList(
      List.generate(
        16,
        (i) => int.parse(sid.substring(i * 2, i * 2 + 2), radix: 16),
      ),
    );
    Pointer<Void>? host;
    DerivedSessionMaterial? material;
    late final Uint8List provenTag;
    Timer? retry;
    Timer? auxPoll;
    AuxTransferChannel? aux;
    HostRelayPump? relay;
    HostRelayPump? audioRelay;
    StreamSubscription<RelayFallbackEvent>? relaySub;
    LinuxClipboardBridge? clipboard;
    Future<bool>? audioSetup;
    var authenticated = false;
    var tunnelReady = false;

    try {
      final random = Random.secure();
      final nonce = Uint8List.fromList(
        List.generate(16, (_) => random.nextInt(256)),
      );
      if (request.clientPublicKey.length > 256) throw const FormatException();
      final peerKey = base64Decode(request.clientPublicKey);
      final key = _engine.generateKeyPair();
      if (key == null) throw StateError('Key generation failed');
      Uint8List? fixedTag;
      try {
        final secret = request.sameAccountSecret;
        material = _engine.deriveSessionMaterial(
          keyHandle: key.handle,
          peerPubSpkiDer: peerKey,
          sessionToken16: token,
          challengeNonce: nonce,
          accessCode: secret != null && secret.isNotEmpty
              ? secret
              : _accessCode(),
          localIsHost: true,
        );
        // The fixed code is accepted alongside the temporary one (dual-tag
        // constant-time compare, daemon RunSession parity).
        final fixed = _fixedAccessCode?.call()?.trim() ?? '';
        if (fixed.isNotEmpty) {
          final alt = _engine.deriveSessionMaterial(
            keyHandle: key.handle,
            peerPubSpkiDer: peerKey,
            sessionToken16: token,
            challengeNonce: nonce,
            accessCode: fixed,
            localIsHost: true,
          );
          alt?.aesKey32.fillRange(0, 32, 0);
          fixedTag = alt?.authTag32;
        }
      } finally {
        _engine.destroyKeyPair(key.handle);
      }
      if (material == null) throw const FormatException();

      final auth = attempt.waitFor(
        _signaling.hostAuthStream,
        (e) => e.$1 == sid && e.$2 == request.clientId,
        const Duration(seconds: 15),
      );
      // Same message shape as mac `_connect` / daemon SendConnectChallenge
      // (b3da7ce advertises boundAuth).
      if (!_signaling.sendJson({
        'type': 'connect_challenge',
        'sessionId': sid,
        'targetClientDeviceId': request.clientId,
        'hostPublicKey': key.publicKeyBase64,
        'hostChallengeNonce': base64Encode(nonce),
        'boundAuth': true,
        'enableEncryption': request.encrypted,
        'webrtcSupported': false,
      })) {
        return;
      }
      final proof = await auth;
      if (!attempt.active || proof == null) return;
      // Upstream b3da7ce bound auth: when the client echoes boundAuth it
      // proved HMAC-SHA256(aesKey, "OSM1-CONNECT-AUTH-V2" || tag) instead of
      // the raw tag (daemon RunSession parity).
      final expectedTemp = proof.$4
          ? (_engine.bindSignalingAuthTag(material.aesKey32, material.authTag32) ??
                material.authTag32)
          : material.authTag32;
      final expectedFixed = fixedTag != null && proof.$4
          ? (_engine.bindSignalingAuthTag(material.aesKey32, fixedTag) ?? fixedTag)
          : fixedTag;
      final tempOk = _validTag(proof.$3, expectedTemp);
      final fixedOk = expectedFixed != null && _validTag(proof.$3, expectedFixed);
      if (!tempOk && !fixedOk) {
        return _reject(
          request,
          'INVALID_ACCESS_CODE',
          'Invalid remote access code',
        );
      }
      authenticated = true;
      // The tag the client actually proved (temp code vs fixed code), handed
      // to the engine like the daemon's `engineTagCopy`.
      provenTag = fixedOk && !tempOk ? fixedTag! : material.authTag32;
      HostLog.info('[HostSession] access code verified for session $sid');

      final (stunHost, stunPort) = _signaling.stunEndpoint(
        relayOnly: request.relayOnly,
        portOverride: 0,
      );
      final effectiveStunHost = request.stunHost.isNotEmpty
          ? request.stunHost
          : stunHost;
      final effectiveStunPort = request.stunPort > 0
          ? request.stunPort
          : stunPort;

      // Relay-first, direct-punch fallback (daemon RunSession policy).
      Future<(int, String)?> claimHostTransport() async {
        final probe = _createTransportFn(effectiveStunHost, effectiveStunPort);
        try {
          final res = request.relayOnly
              ? await probe
              : await probe.timeout(const Duration(milliseconds: 3500));
          if (res != null) return res;
        } on TimeoutException {
          unawaited(
            probe.then((late) {
              if (late != null) {
                _engine.destroyTransport(Pointer<Void>.fromAddress(late.$1));
              }
            }),
          );
        }
        if (!attempt.active) return null;
        if (!request.relayOnly) {
          final local = await _createLocalTransportFn();
          if (local != null) return local;
        }
        return _createTransportFn(null, 0);
      }

      final created = await claimHostTransport();
      if (created == null) throw StateError('Transport unavailable');
      final (address, candidates) = created;
      final transport = Pointer<Void>.fromAddress(address);
      attempt.transport = transport;
      if (!attempt.active) return;
      _engine.setHostRole(transport);
      _engine.configureTransportCrypto(
        transport: transport,
        aesKey32: material.aesKey32,
        enabled: request.encrypted,
      );

      // Secondary audio transport (best effort; stage-2 "connect if possible").
      String audioCandidates = '[]';
      final audioKey = _engine.deriveAudioKey(material.aesKey32);
      if (audioKey != null) {
        try {
          final audio = await _createTransportFn(
            effectiveStunHost,
            effectiveStunPort,
          );
          if (audio != null && attempt.active) {
            final pointer = Pointer<Void>.fromAddress(audio.$1);
            attempt.audioTransport = pointer;
            audioCandidates = audio.$2;
            _engine.setHostRole(pointer);
            _engine.configureTransportCrypto(
              transport: pointer,
              aesKey32: audioKey,
              enabled: request.encrypted,
            );
          }
        } catch (_) {
          _engine.destroyTransport(attempt.audioTransport);
          attempt.audioTransport = null;
        } finally {
          audioKey.fillRange(0, audioKey.length, 0);
        }
      }
      material.aesKey32.fillRange(0, 32, 0);
      if (!attempt.active) return;

      final bridge = attempt.waitFor(
        _signaling.bridgeReadyStream,
        (e) =>
            e.sessionId.toUpperCase() == sid &&
            (e.peerDeviceId.isEmpty || e.peerDeviceId == request.clientId),
        const Duration(seconds: 18),
      );
      void publishCandidates() {
        _signaling.sendBridgeCandidates(
          sessionId: sid,
          candidatesJson: request.relayOnly ? '[]' : candidates,
          audioCandidatesJson: request.relayOnly ? '[]' : audioCandidates,
          independentAudio: attempt.audioTransport != null,
        );
      }

      // Piggyback host candidates inside connect_auth_verified so the server
      // can pair the bridge immediately (mac 2-RTT handshake).
      if (!_signaling.sendConnectAuthVerified(
        sessionId: sid,
        targetClientDeviceId: request.clientId,
        candidatesJson: request.relayOnly ? '[]' : candidates,
        audioCandidatesJson: request.relayOnly ? '[]' : audioCandidates,
        independentAudio: attempt.audioTransport != null,
      )) {
        return;
      }
      retry = Timer.periodic(const Duration(seconds: 4), (_) {
        if (attempt.active) publishCandidates();
      });
      final route = await bridge;
      retry.cancel();
      if (!attempt.active || route == null) return;
      HostLog.info(
        '[HostSession] bridge_ready: candidates=${route.candidatesJson} '
        'relayToken=${route.relayToken.isEmpty ? '<none>' : '<set>'} '
        'kcp=${route.kcpEnabled}',
      );
      _engine.setTransportPunchHint(
        transport: transport,
        punchDelayMs: route.punchDelayMs,
        samePublicNetwork: route.samePublicNetwork,
      );

      // Audio channel: punch then relay (audio token = video token XOR 0xA5
      // on the last byte, mac `_connectAudio`).
      final audioTransport = attempt.audioTransport;
      if (audioTransport != null) {
        final audioToken = Uint8List.fromList(token);
        audioToken[15] ^= 0xA5;
        audioSetup = _connectAudio(
          attempt,
          audioTransport,
          audioToken,
          route,
          request.relayOnly,
          (pump) => audioRelay = pump,
        );
      }

      // Direct P2P first, cloud relay as fallback — upstream 730ee7a ("Prefer
      // direct P2P connection before cloud relay fallback"). Punch budget:
      // 2 attempts (P2PCoordinator AdvP2pMaxAttempts default).
      var punched = false;
      if (!request.relayOnly && route.candidatesJson != '[]') {
        for (var i = 0; i < 2 && attempt.active; i++) {
          if (i != 0) publishCandidates();
          punched = await _punchFn(address, token, route.candidatesJson);
          if (punched) break;
        }
      }
      if (!attempt.active) return;

      // relay_fallback allocation tracking (upstream guard `!fallback
      // .isCompleted`: request an allocation only when none has arrived).
      final fallback = Completer<RelayFallbackEvent>();
      relaySub = _signaling.relayFallbackStream.listen((event) {
        if (event.sessionId.toUpperCase() != sid) return;
        if (event.channel == 'video' && !fallback.isCompleted) {
          fallback.complete(event);
        }
      });

      Future<bool> openRelay() async {
        var relayToken = route.relayToken;
        var relayPath = route.relayPath;
        if (relayToken.isEmpty && attempt.active) {
          if (!fallback.isCompleted) {
            _signaling.sendRelayFallback(sessionId: sid);
          }
          final allocation = await _signaling
              .waitForRelayAllocation(
                fallback.future,
                sessionId: sid,
                channel: 'video',
                cancelled: () => !attempt.active,
              )
              .then<RelayFallbackEvent?>((e) => e, onError: (Object _) => null);
          if (allocation != null && allocation.relayToken.isNotEmpty) {
            relayToken = allocation.relayToken;
            relayPath = allocation.relayPath;
          }
        }
        if (relayToken.isEmpty || !attempt.active) return false;
        final pump = HostRelayPump();
        relay = pump;
        final ok = await pump.open(
          signaling: _signaling,
          engine: _engine,
          transport: transport,
          sessionToken16: token,
          relayPath: relayPath,
          sessionId: sid,
          relayToken: relayToken,
          cancelled: () => !attempt.active,
        );
        if (ok && attempt.active) {
          _engine.configureTransportP2pUpgrade(
            transport: transport,
            enabled: true,
            stunHost: effectiveStunHost,
            stunPort: effectiveStunPort,
            initialDelayMs: 1000,
            intervalMs: 15000,
          );
        }
        return ok;
      }

      final usedRelay = !punched && await openRelay();
      if (!punched && !usedRelay) {
        if (attempt.active) throw StateError('Relay unavailable');
        return;
      }
      if (!attempt.active) return;
      _engine.setTransportKcpEnabled(
        transport: transport,
        enabled: punched && route.kcpEnabled,
      );

      // Hand the transport to the OsmiumLinux_* host engine. Auth-timeout
      // budget mirrors upstream: 5.5s direct, 12s relay (mac `_startHost`
      // `punched ? 5500 : 12000`).
      final tag = provenTag;
      final captureAudio = audioTransport != null;
      var (result, hostAddress) = await _startHostFn(
        address,
        Uint8List.fromList(tag),
        request.viewOnly,
        captureAudio,
        punched ? 5500 : 12000,
      );
      if (hostAddress != 0) host = Pointer<Void>.fromAddress(hostAddress);
      if (!attempt.active) return;
      if (result == 0 && punched && attempt.active && await openRelay() && attempt.active) {
        // AuthRequest never arrived on the direct path: switch the same
        // transport to relay and retry (route change, session kept — upstream
        // 730ee7a retry block, KCP off on the relay path).
        HostLog.info('[HostSession] direct auth timeout; retrying via relay');
        _engine.setTransportKcpEnabled(transport: transport, enabled: false);
        (result, hostAddress) = await _startHostFn(
          address,
          Uint8List.fromList(tag),
          request.viewOnly,
          captureAudio,
          12000,
        );
        if (hostAddress != 0) host = Pointer<Void>.fromAddress(hostAddress);
        if (!attempt.active) return;
      }
      if (host == null || result != 1) {
        if (result == -1) {
          return _reject(
            request,
            'INVALID_ACCESS_CODE',
            'Tunnel authentication failed',
          );
        }
        throw StateError('Host engine unavailable (rc=$result)');
      }
      tunnelReady = true;
      final handle = host;
      HostLog.info('[HostSession] host engine started for session $sid');

      if (audioTransport != null) {
        audioSetup = audioSetup?.then((connected) {
          if (connected && attempt.active) {
            _engine.attachHostAudio(handle, audioTransport);
            HostLog.info('[HostSession] audio transport attached');
          }
          return connected;
        });
      }

      // Aux: clipboard over the engine's AuxData line. The framing/ACK layer
      // is `aux_channel.dart` (reused verbatim from mac), so the wire format
      // matches every existing client. File transfer flags stay off (Stage 3).
      if (!request.viewOnly) {
        aux = AuxTransferChannel(
          isHost: true,
          sendRaw: (bytes) =>
              attempt.active && _engine.sendHostAux(handle, bytes),
          reliableUnderlyingTransport: usedRelay || route.kcpEnabled,
        );
        aux.sendFeatureConfig(
          sharedClipboard: _enableClipboard,
          fileTransfer: false,
        );
        if (_enableClipboard) {
          clipboard = LinuxClipboardBridge();
          aux.clipboardTextStream.listen((text) {
            if (attempt.active) unawaited(clipboard!.writeText(text));
          });
          clipboard.watchLocal((text) {
            if (attempt.active && aux!.canSendClipboard) {
              aux.sendClipboardText(text);
            }
          });
        }
      }

      auxPoll = Timer.periodic(const Duration(milliseconds: 20), (_) {
        if (!attempt.active) return;
        final handle = host;
        if (handle == null) return;
        if (aux != null) {
          _engine.pollHostAux(handle, aux.handleIncomingPacket);
        } else {
          _engine.pollHostAux(handle, (_) {});
        }
        // Virtual-gamepad reports are drained to keep the queue moving; the
        // uinput joystick sink is Stage 3 (no OsmiumLinux_* export for it).
        final reports = _engine.pollHostGamepads(handle);
        if (reports.isNotEmpty) {
          attempt.gamepadReports += reports.length;
        }
      });

      // Session loop: host status + keep-alive confirms (mac parity).
      final clock = Stopwatch()..start();
      var lastConfirm = -2000;
      while (attempt.active) {
        final status = _engine.hostStatus(handle);
        if (status < 0) {
          if (status == -2) _lastError = 'Screen capture failed; check display permissions.';
          break;
        }
        if (!attempt.streaming && status == 1) {
          attempt.streaming = true;
          attempt.streamingSince = DateTime.now();
          HostLog.info('[HostSession] streaming session $sid');
          _changed();
        }
        if (attempt.streaming &&
            clock.elapsedMilliseconds - lastConfirm >= 2000 &&
            clock.elapsedMilliseconds <= 15000) {
          _signaling.sendSessionConfirm(sessionId: sid);
          lastConfirm = clock.elapsedMilliseconds;
        }
        if (!attempt.streaming && clock.elapsedMilliseconds >= 15000) {
          _lastError = 'Screen capture timed out.';
          break;
        }
        await Future<void>.delayed(const Duration(milliseconds: 200));
      }
    } on FormatException {
      if (attempt.active) {
        _reject(request, 'BAD_TOKEN', 'Invalid connection request');
      }
    } catch (e) {
      HostLog.info('[HostSession] session $sid failed: $e');
      if (attempt.active) {
        _lastError = 'Could not establish the remote-control connection.';
        if (!tunnelReady) {
          _reject(request, 'TRANSPORT_ERROR', 'Cannot start Linux host session');
        }
      }
    } finally {
      if (attempt.active) {
        if (authenticated) _signalEnd(request, failed: !attempt.streaming);
        attempt.cancelled.complete();
      }
      retry?.cancel();
      auxPoll?.cancel();
      clipboard?.dispose();
      aux?.dispose();
      relaySub?.cancel();
      relay?.close();
      audioRelay?.close();
      if (host != null) await _stopHostFn(host.address);
      await audioSetup;
      _engine.destroyTransport(attempt.audioTransport);
      final transport = attempt.transport;
      attempt.transport = null;
      _engine.destroyTransport(transport);
      material?.aesKey32.fillRange(0, 32, 0);
      material?.authTag32.fillRange(0, 32, 0);
      // provenTag aliases material.authTag32 / fixedTag; zero it when the
      // authenticated path assigned it (authenticated flips immediately
      // before the assignment).
      if (authenticated) provenTag.fillRange(0, provenTag.length, 0);
      if (attempt.gamepadReports > 0) {
        HostLog.info(
          '[HostSession] drained ${attempt.gamepadReports} gamepad reports '
          '(uinput sink is Stage 3)',
        );
      }
      HostLog.info('[HostSession] session $sid finished');
      _attempt = null;
      _changed();
    }
  }

  /// Audio channel: direct punch first, then token relay
  /// (mac `_connectAudio`, community-relay fallback dropped in MVP).
  Future<bool> _connectAudio(
    _HostAttempt attempt,
    Pointer<Void> transport,
    Uint8List token,
    BridgeReadyEvent route,
    bool relayOnly,
    void Function(HostRelayPump) onRelay,
  ) async {
    final sid = attempt.request.sessionId;
    try {
      final candidates = route.audioCandidatesJson.trim();
      final direct = !relayOnly && candidates.isNotEmpty && candidates != '[]';
      for (var i = 0; direct && attempt.active && i < 2; i++) {
        if (await _punchFn(transport.address, token, candidates)) {
          return attempt.active;
        }
      }
      if (!attempt.active) return false;
      if (route.audioRelayToken.isEmpty) return false;
      final relay = HostRelayPump();
      onRelay(relay);
      final connected = await relay.open(
        signaling: _signaling,
        engine: _engine,
        transport: transport,
        sessionToken16: token,
        relayPath: route.audioRelayPath,
        sessionId: sid,
        relayToken: route.audioRelayToken,
        cancelled: () => !attempt.active,
      );
      if (!connected) relay.close();
      return connected;
    } catch (_) {
      return false;
    }
  }

  @override
  void dispose() {
    _disposed = true;
    _end(notifyPeer: false);
    unawaited(_incoming.cancel());
    unawaited(_ended.cancel());
    super.dispose();
  }
}

class _HostAttempt {
  _HostAttempt(this.request);

  final IncomingConnectEvent request;
  final cancelled = Completer<void>();
  bool streaming = false;
  DateTime? streamingSince;
  Pointer<Void>? transport;
  Pointer<Void>? audioTransport;
  int gamepadReports = 0;

  bool get active => !cancelled.isCompleted;

  /// Races [future] against [timeout], cancelling the subscription on either
  /// outcome (mac `_HostAttempt.waitFor`).
  Future<T?> waitFor<T>(
    Stream<T> stream,
    bool Function(T) predicate,
    Duration timeout,
  ) async {
    final completer = Completer<T?>();
    late StreamSubscription<T> sub;
    Timer? timer;
    void finish(T? value) {
      if (!completer.isCompleted) completer.complete(value);
      timer?.cancel();
      unawaited(sub.cancel());
    }

    sub = stream.listen((event) {
      if (predicate(event)) finish(event);
    });
    timer = Timer(timeout, () => finish(null));
    cancelled.future.then((_) => finish(null));
    return completer.future;
  }
}

// ---------------------------------------------------------------------------
// Default engine operations. Blocking FFI calls run in short-lived isolates
// so the GTK frame loop stays live (mac's Isolate.run pattern); each isolate
// opens its own binding handle to the same .so.
// ---------------------------------------------------------------------------

Future<(int, String)?> _createTransport(String? stun, int port) =>
    Isolate.run(() {
      final created = OsmiumEngine().createTransport(
        stunHost: stun,
        stunPort: port,
      );
      return created == null
          ? null
          : (created.handle.address, created.candidatesJson);
    });

Future<(int, String)?> _createLocalTransport() => Isolate.run(() {
  final created = OsmiumEngine().createLocalTransport();
  return created == null
      ? null
      : (created.handle.address, created.candidatesJson);
});

Future<bool> _punch(int address, Uint8List token, String candidates) =>
    Isolate.run(
      () => OsmiumEngine()
          .connectPeerP2P(
            transport: Pointer<Void>.fromAddress(address),
            sessionToken16: token,
            peerCandidatesJson: candidates,
            timeoutMs: 1800,
          )
          .success,
    );

Future<(int, int)> _startHost(
  int address,
  Uint8List tag,
  bool viewOnly,
  bool captureAudio,
  int timeout,
) => Isolate.run(() {
  final engine = OsmiumEngine();
  return engine.startHost(
    Pointer<Void>.fromAddress(address),
    tag,
    viewOnly,
    timeout,
    // No secondary audio transport means the engine should not capture audio
    // it cannot deliver (LinuxHost.h flag bit2 = mute audio capture).
    captureAudio: captureAudio,
  );
});

Future<void> _stopHost(int address) => Isolate.run(
  () => OsmiumEngine().stopHost(Pointer<Void>.fromAddress(address)),
);
