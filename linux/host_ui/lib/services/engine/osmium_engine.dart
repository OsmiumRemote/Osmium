import 'dart:convert';
import 'dart:ffi';
import 'dart:typed_data';

import 'package:ffi/ffi.dart';

import 'linux_engine_bindings.dart';

/// ECDH P-256 key pair handle + public key (SPKI DER).
class NativeKeyPair {
  const NativeKeyPair({required this.handle, required this.publicKeySpkiDer});

  final Pointer<Void> handle;
  final Uint8List publicKeySpkiDer;

  String get publicKeyBase64 => base64Encode(publicKeySpkiDer);
}

/// AES session key + 32-byte auth tag derived from
/// ECDH + sessionToken16 + challengeNonce + access code.
class DerivedSessionMaterial {
  const DerivedSessionMaterial({
    required this.aesKey32,
    required this.authTag32,
  });

  final Uint8List aesKey32;
  final Uint8List authTag32;

  String get authTagBase64 => base64Encode(authTag32);
}

class TransportCreationResult {
  const TransportCreationResult({
    required this.handle,
    required this.candidatesJson,
  });

  final Pointer<Void> handle;
  final String candidatesJson;
}

class P2PConnectResult {
  const P2PConnectResult({
    required this.success,
    required this.route,
    required this.endpoint,
  });

  final bool success;
  final int route;
  final String endpoint;
}

/// Linux port of `mac/lib/services/engine/osmium_engine.dart`: the same API
/// names and semantics, backed by `OsmiumLinux_*` (host) and `OsmiumMobile_*`
/// (transport) exports of `libosmium_linux_engine.so`. Client-only methods
/// (startSession / authenticateClient / surface stats) are intentionally not
/// ported — this engine serves the host shell.
class OsmiumEngine {
  OsmiumEngine() : _bindings = LinuxEngineBindings.tryLoad();

  /// Test/DI seam: wrap pre-built bindings (e.g. a fake in widget tests).
  OsmiumEngine.withBindings(LinuxEngineBindings? bindings)
    : _bindings = bindings;

  final LinuxEngineBindings? _bindings;

  bool get isAvailable => _bindings != null;

  NativeKeyPair? generateKeyPair() {
    final b = _bindings;
    if (b == null) return null;

    final pubBuf = calloc<Uint8>(256);
    final pubLen = calloc<Int32>()..value = 256;
    final outHandle = calloc<Pointer<Void>>();
    try {
      final ok = b.generateKeyPair(pubBuf, pubLen, outHandle);
      if (ok == 0 || outHandle.value == nullptr) return null;
      final len = pubLen.value;
      final bytes = Uint8List.fromList(pubBuf.asTypedList(len));
      return NativeKeyPair(handle: outHandle.value, publicKeySpkiDer: bytes);
    } finally {
      calloc.free(pubBuf);
      calloc.free(pubLen);
      calloc.free(outHandle);
    }
  }

  /// Upstream b3da7ce bound auth tag: HMAC-SHA256(aesKey32,
  /// "OSM1-CONNECT-AUTH-V2" || tag32), computed by the engine so the daemon
  /// and both host UIs share one implementation.
  Uint8List? bindSignalingAuthTag(Uint8List aesKey32, Uint8List tag32) {
    final b = _bindings;
    if (b == null) return null;
    final keyPtr = calloc<Uint8>(32);
    final tagPtr = calloc<Uint8>(32);
    final outPtr = calloc<Uint8>(32);
    try {
      keyPtr.asTypedList(32).setAll(0, aesKey32.take(32));
      tagPtr.asTypedList(32).setAll(0, tag32.take(32));
      if (b.bindSignalingAuthTag(keyPtr, tagPtr, outPtr) == 0) return null;
      return Uint8List.fromList(outPtr.asTypedList(32));
    } finally {
      keyPtr.asTypedList(32).fillRange(0, 32, 0);
      calloc.free(keyPtr);
      calloc.free(tagPtr);
      calloc.free(outPtr);
    }
  }

  /// `localIsHost: true` runs `OsmiumLinux_DeriveHostMaterial` (host role);
  /// otherwise the portable `OsmiumMobile_DeriveSessionMaterial`.
  DerivedSessionMaterial? deriveSessionMaterial({    required Pointer<Void> keyHandle,
    required Uint8List peerPubSpkiDer,
    required Uint8List sessionToken16,
    required Uint8List challengeNonce,
    required String accessCode,
    bool localIsHost = false,
  }) {
    final b = _bindings;
    if (b == null || keyHandle == nullptr) return null;

    final peerPtr = calloc<Uint8>(peerPubSpkiDer.length);
    final tokenPtr = calloc<Uint8>(16);
    final noncePtr = calloc<Uint8>(challengeNonce.length);
    final code = utf8.encode(accessCode);
    final codePtr = calloc<Uint8>(code.length + 1);
    codePtr.asTypedList(code.length).setAll(0, code);
    code.fillRange(0, code.length, 0);
    final aesOut = calloc<Uint8>(32);
    final tagOut = calloc<Uint8>(32);

    try {
      peerPtr.asTypedList(peerPubSpkiDer.length).setAll(0, peerPubSpkiDer);
      tokenPtr.asTypedList(16).setAll(0, sessionToken16.take(16));
      noncePtr.asTypedList(challengeNonce.length).setAll(0, challengeNonce);

      final derive = localIsHost
          ? b.deriveHostMaterial
          : b.deriveSessionMaterial;
      final ok = derive(
        keyHandle,
        peerPtr,
        peerPubSpkiDer.length,
        tokenPtr,
        noncePtr,
        challengeNonce.length,
        codePtr.cast<Utf8>(),
        aesOut,
        tagOut,
      );
      if (ok == 0) return null;
      return DerivedSessionMaterial(
        aesKey32: Uint8List.fromList(aesOut.asTypedList(32)),
        authTag32: Uint8List.fromList(tagOut.asTypedList(32)),
      );
    } finally {
      calloc.free(peerPtr);
      calloc.free(tokenPtr);
      calloc.free(noncePtr);
      codePtr.asTypedList(code.length).fillRange(0, code.length, 0);
      aesOut.asTypedList(32).fillRange(0, 32, 0);
      tagOut.asTypedList(32).fillRange(0, 32, 0);
      calloc.free(codePtr);
      calloc.free(aesOut);
      calloc.free(tagOut);
    }
  }

  void destroyKeyPair(Pointer<Void>? handle) {
    if (handle == null || handle == nullptr) return;
    _bindings?.destroyKeyPair(handle);
  }

  Uint8List? deriveAudioKey(Uint8List aesKey32) {
    final b = _bindings;
    if (b == null || aesKey32.length < 32) return null;
    final inPtr = calloc<Uint8>(32);
    final outPtr = calloc<Uint8>(32);
    try {
      inPtr.asTypedList(32).setAll(0, aesKey32.take(32));
      if (b.deriveAudioKey(inPtr, outPtr) == 0) return null;
      return Uint8List.fromList(outPtr.asTypedList(32));
    } finally {
      inPtr.asTypedList(32).fillRange(0, 32, 0);
      outPtr.asTypedList(32).fillRange(0, 32, 0);
      calloc.free(inPtr);
      calloc.free(outPtr);
    }
  }

  TransportCreationResult? createTransport({
    required String? stunHost,
    required int stunPort,
  }) {
    final b = _bindings;
    if (b == null) return null;

    final hostPtr = (stunHost != null && stunHost.isNotEmpty)
        ? stunHost.toNativeUtf8()
        : nullptr;
    final outTransport = calloc<Pointer<Void>>();
    final jsonBuf = calloc<Uint8>(16384);
    try {
      final ok = b.createTransport(
        hostPtr,
        stunPort,
        outTransport,
        jsonBuf.cast<Utf8>(),
        16384,
      );
      if (ok == 0 || outTransport.value == nullptr) return null;
      final jsonStr = jsonBuf.cast<Utf8>().toDartString();
      return TransportCreationResult(
        handle: outTransport.value,
        candidatesJson: jsonStr,
      );
    } finally {
      if (hostPtr != nullptr) calloc.free(hostPtr);
      calloc.free(outTransport);
      calloc.free(jsonBuf);
    }
  }

  TransportCreationResult? createLocalTransport() {
    final b = _bindings;
    if (b == null) return null;
    final outTransport = calloc<Pointer<Void>>();
    final jsonBuf = calloc<Uint8>(4096);
    try {
      final ok = b.createLocalTransport(
        outTransport,
        jsonBuf.cast<Utf8>(),
        4096,
      );
      if (ok == 0 || outTransport.value == nullptr) return null;
      return TransportCreationResult(
        handle: outTransport.value,
        candidatesJson: jsonBuf.cast<Utf8>().toDartString(),
      );
    } finally {
      calloc.free(outTransport);
      calloc.free(jsonBuf);
    }
  }

  void setTransportPunchHint({
    required Pointer<Void> transport,
    required int punchDelayMs,
    required bool samePublicNetwork,
  }) {
    final b = _bindings;
    if (b == null || transport == nullptr) return;
    b.setTransportPunchHint(transport, punchDelayMs, samePublicNetwork ? 1 : 0);
  }

  void setNatPunchConservative(bool enabled) {
    final b = _bindings;
    if (b == null) return;
    b.setNatPunchConservative(enabled ? 1 : 0);
  }

  void configureTransportP2pUpgrade({
    required Pointer<Void> transport,
    required bool enabled,
    String? stunHost,
    int stunPort = 0,
    int initialDelayMs = 0,
    int intervalMs = 0,
  }) {
    final b = _bindings;
    if (b == null || transport == nullptr) return;
    final hostPtr = (stunHost != null && stunHost.isNotEmpty)
        ? stunHost.toNativeUtf8()
        : nullptr;
    try {
      b.configureTransportP2pUpgrade(
        transport,
        enabled ? 1 : 0,
        hostPtr,
        stunPort,
        initialDelayMs,
        intervalMs,
      );
    } finally {
      if (hostPtr != nullptr) calloc.free(hostPtr);
    }
  }

  int getTransportRoute(Pointer<Void>? transport) {
    final b = _bindings;
    if (b == null || transport == null || transport == nullptr) return 0;
    return b.getTransportRoute(transport);
  }

  P2PConnectResult connectPeerP2P({
    required Pointer<Void> transport,
    required Uint8List sessionToken16,
    required String peerCandidatesJson,
    int timeoutMs = 4500,
  }) {
    final b = _bindings;
    if (b == null || transport == nullptr) {
      return const P2PConnectResult(success: false, route: 0, endpoint: '');
    }

    final tokenPtr = calloc<Uint8>(16);
    final candPtr = peerCandidatesJson.toNativeUtf8();
    final outRoute = calloc<Int32>();
    final outEp = calloc<Uint8>(256);
    try {
      tokenPtr.asTypedList(16).setAll(0, sessionToken16.take(16));
      final ok = b.connectPeerP2P(
        transport,
        tokenPtr,
        candPtr,
        timeoutMs,
        outRoute,
        outEp.cast<Utf8>(),
        256,
      );
      return P2PConnectResult(
        success: ok != 0,
        route: outRoute.value,
        endpoint: outEp.cast<Utf8>().toDartString(),
      );
    } finally {
      calloc.free(tokenPtr);
      calloc.free(candPtr);
      calloc.free(outRoute);
      calloc.free(outEp);
    }
  }

  bool enableRelay({
    required Pointer<Void> transport,
    required Uint8List sessionToken16,
    String label = 'wss-relay',
  }) {
    final b = _bindings;
    if (b == null || transport == nullptr) return false;
    final tokenPtr = calloc<Uint8>(16);
    final labelPtr = label.toNativeUtf8();
    try {
      tokenPtr.asTypedList(16).setAll(0, sessionToken16.take(16));
      return b.enableRelay(transport, tokenPtr, labelPtr) != 0;
    } finally {
      calloc.free(tokenPtr);
      calloc.free(labelPtr);
    }
  }

  bool pushRelayBatch(Pointer<Void> transport, Uint8List bytes) {
    final b = _bindings;
    if (b == null || transport == nullptr || bytes.isEmpty) return false;
    final ptr = calloc<Uint8>(bytes.length);
    try {
      ptr.asTypedList(bytes.length).setAll(0, bytes);
      return b.pushRelayBatch(transport, ptr, bytes.length) != 0;
    } finally {
      calloc.free(ptr);
    }
  }

  Uint8List? pollRelayOutgoing(Pointer<Void> transport) {
    final b = _bindings;
    if (b == null || transport == nullptr) return null;
    // Native returns -len (without popping) when the head packet is larger
    // than the supplied buffer; grow once and retry.
    var cap = 4096;
    for (var attempt = 0; attempt < 2; attempt++) {
      final buf = calloc<Uint8>(cap);
      final droppable = calloc<Int32>();
      try {
        final n = b.pollRelayOutgoing(transport, buf, cap, droppable);
        if (n > 0) {
          return Uint8List.fromList(buf.asTypedList(n));
        }
        if (n == 0) return null;
        final required = -n;
        if (required <= cap) return null;
        cap = required;
      } finally {
        calloc.free(buf);
        calloc.free(droppable);
      }
    }
    return null;
  }

  void configureTransportCrypto({
    required Pointer<Void> transport,
    required Uint8List aesKey32,
    required bool enabled,
  }) {
    final b = _bindings;
    if (b == null || transport == nullptr) return;
    final keyPtr = calloc<Uint8>(32);
    try {
      keyPtr.asTypedList(32).setAll(0, aesKey32.take(32));
      b.setTransportKey(transport, keyPtr);
      b.setTransportEncryption(transport, enabled ? 1 : 0);
    } finally {
      keyPtr.asTypedList(32).fillRange(0, 32, 0);
      calloc.free(keyPtr);
    }
  }

  void setTransportKcpEnabled({
    required Pointer<Void> transport,
    required bool enabled,
  }) {
    final b = _bindings;
    if (b == null || transport == nullptr) return;
    b.setTransportKcpEnabled(transport, enabled ? 1 : 0);
  }

  /// Flags a transport as the host side (`OsmiumLinux_SetHostRole`).
  void setHostRole(Pointer<Void> transport) =>
      _bindings?.setHostRole(transport);

  void closeTransport(Pointer<Void>? transport) {
    if (transport == null || transport == nullptr) return;
    _bindings?.closeTransport(transport);
  }

  /// Starts the host engine on an authenticated transport. Returns
  /// `(OsmiumLinux_StartHostConfigured rc, hostHandleAddress)`; rc is 1 on
  /// success, 0 timeout/cancelled, -1 auth tag mismatch, -2 platform error.
  (int, int) startHost(
    Pointer<Void> transport,
    Uint8List tag,
    bool viewOnly,
    int timeoutMs, {
    bool showCursor = true,
    bool captureAudio = true,
    HostEngineConfig capture = const HostEngineConfig(),
  }) {
    final b = _bindings;
    if (b == null || tag.length != 32) return (0, 0);
    final expected = calloc<Uint8>(32);
    final handle = calloc<Pointer<Void>>();
    final options = calloc<Int32>(8);
    final wallpaper = (capture.privacyWallpaperPath != null &&
            capture.privacyWallpaperPath!.isNotEmpty)
        ? capture.privacyWallpaperPath!.toNativeUtf8()
        : nullptr;
    try {
      options.asTypedList(8).setAll(0, [
        capture.displayIndex,
        capture.maxWidth,
        capture.maxHeight,
        capture.maxFps,
        capture.maxBitrateKbps,
        capture.codec,
        capture.encoder,
        capture.udpVideoMtu,
      ]);
      expected.asTypedList(32).setAll(0, tag);
      final result = b.startHostConfigured(
        transport,
        expected,
        (viewOnly ? 1 : 0) |
            (showCursor ? 0 : 2) |
            (captureAudio ? 0 : 4) |
            (capture.allowPrivacyScreen ? 8 : 0),
        timeoutMs,
        handle,
        options,
        wallpaper,
      );
      return (result, handle.value.address);
    } finally {
      expected.asTypedList(32).fillRange(0, 32, 0);
      calloc.free(expected);
      calloc.free(handle);
      calloc.free(options);
      if (wallpaper != nullptr) malloc.free(wallpaper);
    }
  }

  /// 0 = starting, 1 = streaming, -1 = ended, -2 = capture/encode error.
  int hostStatus(Pointer<Void> host) => _bindings?.hostStatus(host) ?? -1;

  void cancelHostTransport(Pointer<Void> transport) =>
      _bindings?.cancelHostTransport(transport);

  void stopHost(Pointer<Void> host) => _bindings?.stopHost(host);

  void attachHostAudio(Pointer<Void> host, Pointer<Void> transport) =>
      _bindings?.attachHostAudio(host, transport);

  bool sendHostAux(Pointer<Void> host, Uint8List data) {
    final bindings = _bindings;
    if (bindings == null || data.isEmpty || data.length > 2048) return false;
    final buffer = calloc<Uint8>(data.length);
    try {
      buffer.asTypedList(data.length).setAll(0, data);
      return bindings.sendHostAux(host, buffer, data.length) != 0;
    } finally {
      calloc.free(buffer);
    }
  }

  void pollHostAux(Pointer<Void> host, void Function(Uint8List) onPacket) {
    final bindings = _bindings;
    if (bindings == null) return;
    const capacity = 2048;
    final buffer = calloc<Uint8>(capacity);
    try {
      for (var i = 0; i < 64; i++) {
        final size = bindings.pollHostAux(host, buffer, capacity);
        if (size <= 0 || size > capacity) break;
        onPacket(Uint8List.fromList(buffer.asTypedList(size)));
      }
    } finally {
      calloc.free(buffer);
    }
  }

  /// Latest pending virtual-gamepad HID reports (14 bytes each). The Linux
  /// uinput joystick sink is Stage 3; callers may drain and drop.
  List<Uint8List> pollHostGamepads(Pointer<Void> host) {
    final bindings = _bindings;
    if (bindings == null) return const [];
    const capacity = 14;
    final buffer = calloc<Uint8>(capacity);
    try {
      final reports = <Uint8List>[];
      for (var i = 0; i < 4; i++) {
        final size = bindings.pollHostGamepad(host, buffer, capacity);
        if (size != 1 && size != capacity) break;
        reports.add(Uint8List.fromList(buffer.asTypedList(size)));
      }
      return reports;
    } finally {
      calloc.free(buffer);
    }
  }

  void destroyTransport(Pointer<Void>? transport) {
    if (transport == null || transport == nullptr) return;
    _bindings?.destroyTransport(transport);
  }
}

/// Capture/encode limits for [OsmiumEngine.startHost], the `settings[8]`
/// block of `OsmiumLinux_StartHostConfigured` (all-zero = engine defaults).
class HostEngineConfig {
  const HostEngineConfig({
    this.displayIndex = 0,
    this.maxWidth = 0,
    this.maxHeight = 0,
    this.maxFps = 0,
    this.maxBitrateKbps = 0,
    this.codec = 0,
    this.encoder = 0,
    this.udpVideoMtu = 0,
    this.allowPrivacyScreen = false,
    this.privacyWallpaperPath,
  });

  final int displayIndex;
  final int maxWidth;
  final int maxHeight;
  final int maxFps;
  final int maxBitrateKbps;

  /// Wire `VideoCodecId` (1 H.264, 2 HEVC) or 0 for auto.
  final int codec;
  final int encoder;
  final int udpVideoMtu;
  final bool allowPrivacyScreen;
  final String? privacyWallpaperPath;
}
