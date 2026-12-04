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
