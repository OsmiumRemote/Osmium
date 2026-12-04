import 'dart:ffi';
import 'dart:io';

import 'package:ffi/ffi.dart';

/// FFI bindings for `libosmium_linux_engine.so` (`OsmiumLinux_*` exports).
///
/// The exported surface is defined by `linux/engine/LinuxHost.h` and mirrors
/// the `OsmiumMac_*` set in `mac/lib/services/engine/native_bindings.dart` one
/// to one, so the session bridge (Stage 2) can share shell-side code between
/// the mac and Linux hosts. Stage 1 only needs [tryLoad] to prove the library
/// resolves; every entry point here is exercised by the session bridge later.
class LinuxEngineBindings {
  LinuxEngineBindings._(this._lib);

  final DynamicLibrary _lib;

  // ---------------------------------------------------------------------
  // Host session orchestration (LinuxHost.h)
  // ---------------------------------------------------------------------

  /// `int32_t OsmiumLinux_DeriveHostMaterial(void* key, const uint8_t* peer,
  ///   int32_t peerLen, const uint8_t* token, const uint8_t* nonce,
  ///   int32_t nonceLen, const char* code, uint8_t* aes, uint8_t* tag)`
  late final deriveHostMaterial = _lib
      .lookupFunction<
        Int32 Function(
          Pointer<Void>,
          Pointer<Uint8>,
          Int32,
          Pointer<Uint8>,
          Pointer<Uint8>,
          Int32,
          Pointer<Utf8>,
          Pointer<Uint8>,
          Pointer<Uint8>,
        ),
        int Function(
          Pointer<Void>,
          Pointer<Uint8>,
          int,
          Pointer<Uint8>,
          Pointer<Uint8>,
          int,
          Pointer<Utf8>,
          Pointer<Uint8>,
          Pointer<Uint8>,
        )
      >('OsmiumLinux_DeriveHostMaterial');

  /// `void OsmiumLinux_SetHostRole(void* transport)`
  late final setHostRole = _lib
      .lookupFunction<
        Void Function(Pointer<Void>),
        void Function(Pointer<Void>)
      >('OsmiumLinux_SetHostRole');

  /// `int32_t OsmiumLinux_StartHostConfigured(void* handle, const uint8_t* tag,
  ///   int32_t flags, int32_t timeout, void** outHost, const int32_t* settings,
  ///   const char* wallpaperPath)`
  late final startHostConfigured = _lib
      .lookupFunction<
        Int32 Function(
          Pointer<Void>,
          Pointer<Uint8>,
          Int32,
          Int32,
          Pointer<Pointer<Void>>,
          Pointer<Int32>,
          Pointer<Utf8>,
        ),
        int Function(
          Pointer<Void>,
          Pointer<Uint8>,
          int,
          int,
          Pointer<Pointer<Void>>,
          Pointer<Int32>,
          Pointer<Utf8>,
        )
      >('OsmiumLinux_StartHostConfigured');

  /// `int32_t OsmiumLinux_StartHostExtended(void* handle, const uint8_t* tag,
  ///   int32_t flags, int32_t timeout, void** outHost, const int32_t* settings,
  ///   const char* wallpaperPath, uint32_t targetDisplayId)` — always -2 on
  /// Linux until virtual displays land.
  late final startHostExtended = _lib
      .lookupFunction<
        Int32 Function(
          Pointer<Void>,
          Pointer<Uint8>,
          Int32,
          Int32,
          Pointer<Pointer<Void>>,
          Pointer<Int32>,
          Pointer<Utf8>,
          Uint32,
        ),
        int Function(
          Pointer<Void>,
          Pointer<Uint8>,
          int,
          int,
          Pointer<Pointer<Void>>,
          Pointer<Int32>,
          Pointer<Utf8>,
          int,
        )
      >('OsmiumLinux_StartHostExtended');

  /// `int32_t OsmiumLinux_StartHost(void* handle, const uint8_t* tag,
  ///   int32_t flags, int32_t timeout, void** outHost)`
  late final startHost = _lib
      .lookupFunction<
        Int32 Function(
          Pointer<Void>,
          Pointer<Uint8>,
          Int32,
          Int32,
          Pointer<Pointer<Void>>,
        ),
        int Function(
          Pointer<Void>,
          Pointer<Uint8>,
          int,
          int,
          Pointer<Pointer<Void>>,
        )
      >('OsmiumLinux_StartHost');

  /// `int32_t OsmiumLinux_HostStatus(void* host)`
  /// 0 = starting, 1 = streaming, -1 = ended, -2 = capture/encode error.
  late final hostStatus = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>),
        int Function(Pointer<Void>)
      >('OsmiumLinux_HostStatus');

  /// `int32_t OsmiumLinux_SendHostAux(void* handle, const uint8_t* data,
  ///   int32_t len)`
  late final sendHostAux = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>, Pointer<Uint8>, Int32),
        int Function(Pointer<Void>, Pointer<Uint8>, int)
      >('OsmiumLinux_SendHostAux');

  /// `int32_t OsmiumLinux_PollHostAux(void* handle, uint8_t* data,
  ///   int32_t capacity)`
  late final pollHostAux = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>, Pointer<Uint8>, Int32),
        int Function(Pointer<Void>, Pointer<Uint8>, int)
      >('OsmiumLinux_PollHostAux');

  /// `int32_t OsmiumLinux_PollHostGamepad(void* handle, uint8_t* data,
  ///   int32_t capacity)`
  late final pollHostGamepad = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>, Pointer<Uint8>, Int32),
        int Function(Pointer<Void>, Pointer<Uint8>, int)
      >('OsmiumLinux_PollHostGamepad');

  /// `int32_t OsmiumLinux_SendGamepadReport(void* handle, const uint8_t* state,
  ///   int32_t len)` — injects a gamepad state (14-byte
  /// OsmiumMobileGamepadState body or full InputGamepadPayload) into the
  /// host's uinput Xbox-layout pad.
  late final sendGamepadReport = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>, Pointer<Uint8>, Int32),
        int Function(Pointer<Void>, Pointer<Uint8>, int)
      >('OsmiumLinux_SendGamepadReport');

  /// `int32_t OsmiumLinux_BindSignalingAuthTag(const uint8_t* aesKey32,
  ///   const uint8_t* tag32, uint8_t* out32)` — upstream b3da7ce bound auth
  /// tag (HMAC-SHA256(aesKey, "OSM1-CONNECT-AUTH-V2" || tag)).
  late final bindSignalingAuthTag = _lib
      .lookupFunction<
        Int32 Function(Pointer<Uint8>, Pointer<Uint8>, Pointer<Uint8>),
        int Function(Pointer<Uint8>, Pointer<Uint8>, Pointer<Uint8>)
      >('OsmiumLinux_BindSignalingAuthTag');

  /// `void OsmiumLinux_AttachHostAudio(void* handle, void* audio)`
  late final attachHostAudio = _lib
      .lookupFunction<
        Void Function(Pointer<Void>, Pointer<Void>),
        void Function(Pointer<Void>, Pointer<Void>)
      >('OsmiumLinux_AttachHostAudio');

  /// `void OsmiumLinux_CancelHostTransport(void* transport)`
  late final cancelHostTransport = _lib
      .lookupFunction<
        Void Function(Pointer<Void>),
        void Function(Pointer<Void>)
      >('OsmiumLinux_CancelHostTransport');

  /// `void OsmiumLinux_StopHost(void* host)`
  late final stopHost = _lib
      .lookupFunction<
        Void Function(Pointer<Void>),
        void Function(Pointer<Void>)
      >('OsmiumLinux_StopHost');

  // ---------------------------------------------------------------------
  // Virtual displays (phase 2 stubs) and hw decode probe
  // ---------------------------------------------------------------------

  /// `int32_t OsmiumLinux_IsVirtualDisplaySupported(void)`
  late final isVirtualDisplaySupported = _lib
      .lookupFunction<Int32 Function(), int Function()>(
        'OsmiumLinux_IsVirtualDisplaySupported',
      );

  /// `int32_t OsmiumLinux_CreateVirtualDisplay(uint32_t slotId, int32_t width,
  ///   int32_t height, int32_t refreshHz, int32_t physicalWidthMm,
  ///   int32_t physicalHeightMm, uint32_t* outDisplayId,
  ///   int32_t* outActualWidth, int32_t* outActualHeight)`
  late final createVirtualDisplay = _lib
      .lookupFunction<
        Int32 Function(
          Uint32,
          Int32,
          Int32,
          Int32,
          Int32,
          Int32,
          Pointer<Uint32>,
          Pointer<Int32>,
          Pointer<Int32>,
        ),
        int Function(
          int,
          int,
          int,
          int,
          int,
          int,
          Pointer<Uint32>,
          Pointer<Int32>,
          Pointer<Int32>,
        )
      >('OsmiumLinux_CreateVirtualDisplay');

  /// `void OsmiumLinux_DestroyVirtualDisplay(uint32_t slotId)`
  late final destroyVirtualDisplay = _lib
      .lookupFunction<Void Function(Uint32), void Function(int)>(
        'OsmiumLinux_DestroyVirtualDisplay',
      );

  /// `void OsmiumLinux_DestroyAllVirtualDisplays(void)`
  late final destroyAllVirtualDisplays = _lib
      .lookupFunction<Void Function(), void Function()>(
        'OsmiumLinux_DestroyAllVirtualDisplays',
      );

  /// `int32_t OsmiumLinux_IsHardwareDecodeSupported(int32_t codec)`
  late final isHardwareDecodeSupported = _lib
      .lookupFunction<Int32 Function(Int32), int Function(int)>(
        'OsmiumLinux_IsHardwareDecodeSupported',
      );

  // ---------------------------------------------------------------------
  // Portable transport/crypto surface (`OsmiumMobile_*`, compiled into the
  // same .so from mobile/android/app/src/main/cpp). Signatures mirror the
  // mac `NativeBindings` declarations one to one.
  // ---------------------------------------------------------------------

  /// `int32_t OsmiumMobile_GenerateKeyPair(uint8_t* pub, int32_t* pubLen,
  ///   void** outKey)`
  late final generateKeyPair = _lib
      .lookupFunction<
        Int32 Function(Pointer<Uint8>, Pointer<Int32>, Pointer<Pointer<Void>>),
        int Function(Pointer<Uint8>, Pointer<Int32>, Pointer<Pointer<Void>>)
      >('OsmiumMobile_GenerateKeyPair');

  /// `int32_t OsmiumMobile_DeriveSessionMaterial(...)` — same shape as
  /// OsmiumLinux_DeriveHostMaterial (client role).
  late final deriveSessionMaterial = _lib
      .lookupFunction<
        Int32 Function(
          Pointer<Void>,
          Pointer<Uint8>,
          Int32,
          Pointer<Uint8>,
          Pointer<Uint8>,
          Int32,
          Pointer<Utf8>,
          Pointer<Uint8>,
          Pointer<Uint8>,
        ),
        int Function(
          Pointer<Void>,
          Pointer<Uint8>,
          int,
          Pointer<Uint8>,
          Pointer<Uint8>,
          int,
          Pointer<Utf8>,
          Pointer<Uint8>,
          Pointer<Uint8>,
        )
      >('OsmiumMobile_DeriveSessionMaterial');

  /// `void OsmiumMobile_DestroyKeyPair(void* key)`
  late final destroyKeyPair = _lib
      .lookupFunction<
        Void Function(Pointer<Void>),
        void Function(Pointer<Void>)
      >('OsmiumMobile_DestroyKeyPair');

  /// `int32_t OsmiumMobile_DeriveAudioKey(const uint8_t* aes, uint8_t* out)`
  late final deriveAudioKey = _lib
      .lookupFunction<
        Int32 Function(Pointer<Uint8>, Pointer<Uint8>),
        int Function(Pointer<Uint8>, Pointer<Uint8>)
      >('OsmiumMobile_DeriveAudioKey');

  /// `int32_t OsmiumMobile_DeriveChatKey(const uint8_t* aes, uint8_t* out)`
  late final deriveChatKey = _lib
      .lookupFunction<
        Int32 Function(Pointer<Uint8>, Pointer<Uint8>),
        int Function(Pointer<Uint8>, Pointer<Uint8>)
      >('OsmiumMobile_DeriveChatKey');

  /// `int32_t OsmiumMobile_CreateTransport(const char* stunHost, int32_t
  ///   stunPort, void** outTransport, char* jsonBuf, int32_t jsonCap)`
  late final createTransport = _lib
      .lookupFunction<
        Int32 Function(
          Pointer<Utf8>,
          Int32,
          Pointer<Pointer<Void>>,
          Pointer<Utf8>,
          Int32,
        ),
        int Function(
          Pointer<Utf8>,
          int,
          Pointer<Pointer<Void>>,
          Pointer<Utf8>,
          int,
        )
      >('OsmiumMobile_CreateTransport');

  /// `int32_t OsmiumMobile_ConnectPeerP2P(void* transport, const uint8_t*
  ///   token16, const char* candidatesJson, int32_t timeoutMs, int32_t*
  ///   outRoute, char* outEndpoint, int32_t epCap)`
  late final connectPeerP2P = _lib
      .lookupFunction<
        Int32 Function(
          Pointer<Void>,
          Pointer<Uint8>,
          Pointer<Utf8>,
          Int32,
          Pointer<Int32>,
          Pointer<Utf8>,
          Int32,
        ),
        int Function(
          Pointer<Void>,
          Pointer<Uint8>,
          Pointer<Utf8>,
          int,
          Pointer<Int32>,
          Pointer<Utf8>,
          int,
        )
      >('OsmiumMobile_ConnectPeerP2P');

  /// `void OsmiumMobile_SetTransportPunchHint(void*, int32_t, int32_t)`
  late final setTransportPunchHint = _lib
      .lookupFunction<
        Void Function(Pointer<Void>, Int32, Int32),
        void Function(Pointer<Void>, int, int)
      >('OsmiumMobile_SetTransportPunchHint');

  /// `int32_t OsmiumMobile_EnableRelay(void*, const uint8_t* token16,
  ///   const char* label)`
  late final enableRelay = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>, Pointer<Uint8>, Pointer<Utf8>),
        int Function(Pointer<Void>, Pointer<Uint8>, Pointer<Utf8>)
      >('OsmiumMobile_EnableRelay');

  /// `int32_t OsmiumMobile_PushRelayBatch(void*, const uint8_t*, int32_t)`
  late final pushRelayBatch = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>, Pointer<Uint8>, Int32),
        int Function(Pointer<Void>, Pointer<Uint8>, int)
      >('OsmiumMobile_PushRelayBatch');

  /// `int32_t OsmiumMobile_PollRelayOutgoing(void*, uint8_t*, int32_t,
  ///   int32_t* droppable)`
  late final pollRelayOutgoing = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>, Pointer<Uint8>, Int32, Pointer<Int32>),
        int Function(Pointer<Void>, Pointer<Uint8>, int, Pointer<Int32>)
      >('OsmiumMobile_PollRelayOutgoing');

  /// `int32_t OsmiumMobile_SetTransportKey(void*, const uint8_t* aes32)`
  late final setTransportKey = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>, Pointer<Uint8>),
        int Function(Pointer<Void>, Pointer<Uint8>)
      >('OsmiumMobile_SetTransportKey');

  /// `int32_t OsmiumMobile_SetTransportEncryption(void*, int32_t)`
  late final setTransportEncryption = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>, Int32),
        int Function(Pointer<Void>, int)
      >('OsmiumMobile_SetTransportEncryption');

  /// `int32_t OsmiumMobile_SetTransportKcpEnabled(void*, int32_t)`
  late final setTransportKcpEnabled = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>, Int32),
        int Function(Pointer<Void>, int)
      >('OsmiumMobile_SetTransportKcpEnabled');

  /// `void OsmiumMobile_SetTransportHostRole(void*)`
  late final setTransportHostRole = _lib
      .lookupFunction<
        Void Function(Pointer<Void>),
        void Function(Pointer<Void>)
      >('OsmiumMobile_SetTransportHostRole');

  /// `void OsmiumMobile_CloseTransport(void*)`
  late final closeTransport = _lib
      .lookupFunction<
        Void Function(Pointer<Void>),
        void Function(Pointer<Void>)
      >('OsmiumMobile_CloseTransport');

  /// `int32_t OsmiumMobile_TransportGetKcpWaitSnd(void*)`
  late final transportGetKcpWaitSnd = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>),
        int Function(Pointer<Void>)
      >('OsmiumMobile_TransportGetKcpWaitSnd');

  /// `int32_t OsmiumMobile_TransportSendPacket(void*, uint8_t type,
  ///   const uint8_t* payload, int32_t len)`
  late final transportSendPacket = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>, Int32, Pointer<Uint8>, Int32),
        int Function(Pointer<Void>, int, Pointer<Uint8>, int)
      >('OsmiumMobile_TransportSendPacket');

  /// `int32_t OsmiumMobile_TransportReceivePacket(void*, uint8_t* outType,
  ///   uint8_t* outBuf, int32_t cap, int32_t timeoutMs, int32_t* outLen)`
  late final transportReceivePacket = _lib
      .lookupFunction<
        Int32 Function(
          Pointer<Void>,
          Pointer<Uint8>,
          Pointer<Uint8>,
          Int32,
          Int32,
          Pointer<Int32>,
        ),
        int Function(
          Pointer<Void>,
          Pointer<Uint8>,
          Pointer<Uint8>,
          int,
          int,
          Pointer<Int32>,
        )
      >('OsmiumMobile_TransportReceivePacket');

  /// `int32_t OsmiumMobile_CreateLocalTransport(void** outTransport,
  ///   char* jsonBuf, int32_t jsonCap)`
  late final createLocalTransport = _lib
      .lookupFunction<
        Int32 Function(Pointer<Pointer<Void>>, Pointer<Utf8>, Int32),
        int Function(Pointer<Pointer<Void>>, Pointer<Utf8>, int)
      >('OsmiumMobile_CreateLocalTransport');

  /// `void OsmiumMobile_SetNatPunchConservative(int32_t)`
  late final setNatPunchConservative = _lib
      .lookupFunction<
        Void Function(Int32),
        void Function(int)
      >('OsmiumMobile_SetNatPunchConservative');

  /// `void OsmiumMobile_ConfigureTransportP2pUpgrade(void*, int32_t,
  ///   const char* stunHost, int32_t stunPort, int32_t initialDelayMs,
  ///   int32_t intervalMs)`
  late final configureTransportP2pUpgrade = _lib
      .lookupFunction<
        Void Function(
          Pointer<Void>,
          Int32,
          Pointer<Utf8>,
          Int32,
          Int32,
          Int32,
        ),
        void Function(Pointer<Void>, int, Pointer<Utf8>, int, int, int)
      >('OsmiumMobile_ConfigureTransportP2pUpgrade');

  /// `int32_t OsmiumMobile_GetTransportRoute(void*)`
  late final getTransportRoute = _lib
      .lookupFunction<
        Int32 Function(Pointer<Void>),
        int Function(Pointer<Void>)
      >('OsmiumMobile_GetTransportRoute');

  /// `void OsmiumMobile_DestroyTransport(void*)`
  late final destroyTransport = _lib
      .lookupFunction<
        Void Function(Pointer<Void>),
        void Function(Pointer<Void>)
      >('OsmiumMobile_DestroyTransport');

  static LinuxEngineBindings? _instance;

  /// Resolution order, mirroring the mac bundle-relative lookup:
  ///   1. `OSMIUM_LINUX_ENGINE` environment override (absolute path)
  ///   2. next to the running executable (`bundle/lib/`)
  ///   3. `../lib/` relative to the executable (system install layout)
  ///   4. the in-tree engine build (`linux/engine/build/`), found by walking
  ///      up from the executable and the working directory during development
  static List<String> candidateLibraryPaths() {
    final exeDir = File(Platform.resolvedExecutable).parent.path;
    final override = Platform.environment['OSMIUM_LINUX_ENGINE'] ?? '';
    final inTree = <String>[];
    for (final start in [exeDir, Directory.current.path]) {
      var dir = start;
      for (var i = 0; i < 8; i++) {
        final candidate =
            '$dir/linux/engine/build/libosmium_linux_engine.so';
        if (File(candidate).existsSync() && !inTree.contains(candidate)) {
          inTree.add(candidate);
        }
        final parent = Directory(dir).parent.path;
        if (parent == dir) break;
        dir = parent;
      }
    }
    return [
      if (override.isNotEmpty) override,
      '$exeDir/libosmium_linux_engine.so',
      '$exeDir/lib/libosmium_linux_engine.so',
      '$exeDir/../lib/libosmium_linux_engine.so',
      ...inTree,
    ];
  }

  /// Opens the engine library and binds every `OsmiumLinux_*` export, or
  /// returns null when the library is missing/unloadable (mirrors the mac
  /// `NativeBindings.tryLoad` contract: a missing engine must not crash the
  /// shell — Stage 1 only logs the result).
  static LinuxEngineBindings? tryLoad() {
    if (_instance != null) return _instance;
    if (!Platform.isLinux) return null;
    for (final path in candidateLibraryPaths()) {
      try {
        final lib = DynamicLibrary.open(path);
        _instance = LinuxEngineBindings._(lib);
        return _instance;
      } catch (_) {
        // Try the next candidate.
      }
    }
    return null;
  }
}
