import 'dart:async';

import 'package:flutter/foundation.dart';

import '../core/models/device_identity.dart';
import '../services/engine/linux_engine_bindings.dart';
import '../services/engine/osmium_engine.dart';
import '../services/host/daemon_guard.dart';
import '../services/session/host_session_controller.dart';
import '../services/session/session_signaling.dart';
import '../services/signaling/signaling_client.dart';
import '../services/storage/host_log.dart';
import '../services/storage/linux_host_store.dart';

/// Owns the Linux host shell state: the shared device identity, the temporary
/// access code, the reused Dart [SignalingClient] connection and the minimal
/// settings set.
///
/// Registration follows the daemon's lifecycle (`LinuxDaemon.cpp`): load
/// `identity.txt`, seed a 9-digit device id when missing, register with the
/// real signaling server, then persist the (possibly reassigned) identity
/// right after `registered` — so UI and daemon always converge on one code.
class HostController extends ChangeNotifier {
  HostController({
    LinuxHostStore? store,
    DaemonGuard? daemonGuard,
    this.autoStart = true,
  }) : store = store ?? LinuxHostStore(),
       daemonGuard = daemonGuard ?? DaemonGuard();

  /// When false (tests) the controller never opens a socket.
  final bool autoStart;
  final LinuxHostStore store;
  final SignalingClient signaling = SignalingClient();
  final DaemonGuard daemonGuard;

  /// Session bridge (Stage 2), owned here so the UI has a single listenable.
  late final HostSessionController session = HostSessionController(
    SignalingClientSessionBridge(signaling),
    OsmiumEngine(),
    accessCode: () => _accessCode,
    fixedAccessCode: () => null,
    daemonActive: () => _daemonActive,
  );

  DeviceIdentity _identity = DeviceIdentity(
    deviceId: DeviceIdentity.generateDeviceId(),
    deviceName: UiHostSettings.defaultDeviceName,
    deviceSecret: DeviceIdentity.generateDeviceSecret(),
  );
  UiHostSettings _settings = const UiHostSettings();
  String _accessCode = DeviceIdentity.generateAccessCode();
  SignalingConnectionState _signalingState = SignalingConnectionState.disconnected;
  bool _initialized = false;
  bool _engineLoaded = false;
  String _engineStatus = 'not probed';
  int? _registerError;
  DateTime? _registeredAt;
  bool _daemonActive = false;
  String? _daemonStatus;
  Timer? _daemonPoll;
  final List<StreamSubscription<dynamic>> _subs = [];

  bool get initialized => _initialized;
  DeviceIdentity get identity => _identity;
  UiHostSettings get settings => _settings;
  String get accessCode => _accessCode;
  SignalingConnectionState get signalingState => _signalingState;
  bool get engineLoaded => _engineLoaded;
  String get engineStatus => _engineStatus;
  int? get registerError => _registerError;
  DateTime? get registeredAt => _registeredAt;

  /// True when `osmium-linux-daemon` currently holds the shared device code;
  /// sessions are rejected while it is online (UI/daemon mutual exclusion).
  bool get daemonActive => _daemonActive;
  String? get daemonStatus => _daemonStatus;

  /// Human-readable register failure (4024 = another live instance already
  /// holds this device code, e.g. osmium-linux-daemon sharing identity.txt).
  String? get registerErrorText {
    final code = _registerError;
    if (code == null) return null;
    return switch (code) {
      4024 => 'Device ID registration conflict: this device code is in use by another instance (e.g. osmium-linux-daemon)',
      4023 => 'Client version not supported, please update',
      _ => 'Signaling registration failed (error $code), retrying automatically',
    };
  }

  /// 9-digit device code formatted `123 456 789`, matching every other client.
  String get formattedDeviceId =>
      DeviceIdentity.formatDeviceId(_identity.deviceId);

  /// The engine is optional in Stage 1: probe it, remember the verdict, and
  /// keep the shell usable when the .so is not on the search path yet. On a
  /// hit, one stub export is called to prove the FFI surface really resolves.
  void _probeEngine() {
    final bindings = LinuxEngineBindings.tryLoad();
    _engineLoaded = bindings != null;
    if (bindings != null) {
      try {
        final vd = bindings.isVirtualDisplaySupported();
        _engineStatus =
            'engine: libosmium_linux_engine.so loaded (OsmiumLinux_* OK, '
            'virtual display: ${vd == 1 ? 'yes' : 'no'})';
      } catch (e) {
        _engineStatus = 'engine: loaded but symbol probe failed: $e';
      }
    } else {
      _engineStatus = 'engine: libosmium_linux_engine.so not found (optional in Stage 1)';
    }
    HostLog.info('engine probe: $_engineStatus');
  }

  Future<void> initialize() async {
    if (_initialized) return;
    HostLog.attachFile(store.logPath);

    // 1. Identity: exactly the daemon's LoadIdentity semantics — the file
    //    wins; only when it is missing/invalid do we generate a fresh pair
    //    (persisted after the first successful registration, like the daemon).
    final persisted = store.loadIdentity();
    if (persisted != null) {
      _identity = DeviceIdentity(
        deviceId: persisted.deviceId,
        deviceName: _settings.deviceName,
        deviceSecret: persisted.deviceSecret,
      );
      HostLog.info('identity loaded from ${store.identityPath}');
    } else {
      HostLog.warn('no identity at ${store.identityPath}; generating a new one');
    }
    _settings = store.loadUiSettings();
    _identity = _identity.copyWith(deviceName: _settings.deviceName);
    HostLog.info(
      'device: ${_identity.deviceName} (${DeviceIdentity.formatDeviceId(_identity.deviceId)})',
    );
    HostLog.info('temporary access code: $_accessCode');

    _probeEngine();
    _bindSignaling();
    _initialized = true;
    notifyListeners();

    // UI/daemon mutual exclusion: poll until the daemon stops (Stage 2 spec —
    // the UI must not start sessions while osmium-linux-daemon is online).
    // Gated by autoStart so tests stay hermetic (no subprocess timers).
    if (autoStart) {
      unawaited(refreshDaemonStatus());
      _daemonPoll = Timer.periodic(const Duration(seconds: 10), (_) {
        unawaited(refreshDaemonStatus());
      });
    }

    if (autoStart) await startSignaling();
  }

  /// Re-checks whether the daemon holds the shared device code.
  Future<void> refreshDaemonStatus() async {
    final active = await daemonGuard.isDaemonActive();
    if (active != _daemonActive) {
      HostLog.info(
        active
            ? 'osmium-linux-daemon is online — sessions disabled in the UI '
                  '(stop the daemon to accept connections)'
            : 'osmium-linux-daemon is offline — the UI accepts sessions',
      );
    }
    _daemonActive = active;
    notifyListeners();
  }

  /// One-click stop/start for the daemon (systemd unit when present,
  /// process fallback otherwise).
  Future<void> stopDaemon() async {
    _daemonStatus = await daemonGuard.stopDaemon();
    HostLog.info('daemon stop: $_daemonStatus');
    await refreshDaemonStatus();
    notifyListeners();
  }

  Future<void> startDaemon() async {
    _daemonStatus = await daemonGuard.startDaemon();
    HostLog.info('daemon start: $_daemonStatus');
    await refreshDaemonStatus();
    notifyListeners();
  }

  void _bindSignaling() {
    _subs.add(signaling.stateStream.listen((state) {
      _signalingState = state;
      if (state == SignalingConnectionState.connected) {
        _registeredAt = DateTime.now();
        _registerError = null;
        HostLog.info(
          'signaling registered as '
          '${DeviceIdentity.formatDeviceId(_identity.deviceId)} '
          '(${_identity.deviceName}) — status light: connected',
        );
        // Mirror the daemon: SaveIdentity() right after ConnectAndRegister.
        unawaited(
          store
              .saveIdentity(_identity.deviceId, _identity.deviceSecret)
              .then((_) => HostLog.info('identity saved to ${store.identityPath}')),
        );
      } else if (state == SignalingConnectionState.connecting) {
        HostLog.info('signaling connecting to ${signaling.serverUrl}');
      } else {
        HostLog.warn('signaling disconnected; auto-reconnect keeps running');
      }
      notifyListeners();
    }));
    // Server-side deviceId reassignment rotates the pair; persist it like the
    // daemon so the next start (UI or daemon) registers the same identity.
    _subs.add(signaling.deviceIdReassignedStream.listen((event) {
      final (newId, rotatedSecret) = event;
      _identity = _identity.copyWith(
        deviceId: newId,
        deviceSecret: rotatedSecret ?? _identity.deviceSecret,
      );
      HostLog.warn(
        'server reassigned device id -> '
        '${DeviceIdentity.formatDeviceId(newId)} (saved to ${store.identityPath})',
      );
      unawaited(store.saveIdentity(_identity.deviceId, _identity.deviceSecret));
      notifyListeners();
    }));
    _subs.add(signaling.unreachableStream.listen((_) {
      HostLog.error('signaling server unreachable after repeated failures');
      notifyListeners();
    }));
    _subs.add(signaling.registerErrorStream.listen((event) {
      final (code, _) = event;
      _registerError = code;
      HostLog.warn(registerErrorText ?? 'register error $code');
      notifyListeners();
    }));
    // Stage 2 (session bridge) consumes these; log them now so the channel is
    // visibly live end to end.
    _subs.add(signaling.incomingConnectStream.listen((req) {
      HostLog.info(
        'incoming connect request: session=${req.sessionId} '
        'client=${req.clientId} — session bridge is Stage 2, ignored for now',
      );
      notifyListeners();
    }));
    _subs.add(signaling.cooldownStream.listen((ms) {
      if (ms > 0) HostLog.warn('connect cooldown ${ms}ms');
    }));
    HostLog.addListener(_onLogLine);
  }

  void _onLogLine(String _) => notifyListeners();

  Future<void> startSignaling() async {
    signaling.start(
      deviceId: _identity.deviceId,
      deviceName: _identity.deviceName,
      deviceSecret: _identity.deviceSecret,
    );
    // The host accepts remote assistance by default, like the daemon.
    signaling.setAllowRemote(true);
  }

  /// Settings: rename the device (persisted in ui_settings.json and pushed to
  /// the signaling server immediately).
  Future<void> renameDevice(String name) async {
    final trimmed = name.trim();
    if (trimmed.isEmpty) return;
    _settings = _settings.copyWith(deviceName: trimmed);
    _identity = _identity.copyWith(deviceName: trimmed);
    await store.saveUiSettings(_settings);
    signaling.updateDeviceName(trimmed);
    HostLog.info('device name set to "$trimmed"');
    notifyListeners();
  }

  /// Settings: regenerate the temporary access code (the daemon also treats
  /// the code as temporary — it is never written to disk).
  void resetAccessCode() {
    _accessCode = DeviceIdentity.generateAccessCode();
    HostLog.info('temporary access code reset');
    notifyListeners();
  }

  /// Settings: start-minimized-to-tray switch. The tray icon itself is a
  /// Stage 2 stub; the preference is persisted now.
  Future<void> setStartMinimizedToTray(bool value) async {
    _settings = _settings.copyWith(startMinimizedToTray: value);
    await store.saveUiSettings(_settings);
    HostLog.info(
      'start-minimized-to-tray: ${value ? 'on' : 'off'} '
      '(tray icon is a Stage 2 TODO)',
    );
    notifyListeners();
  }

  /// Video/session preference setters (Windows RemoteSessionProfile parity).
  /// They persist the choice and log the equivalent daemon flags; the daemon
  /// itself is started outside the UI, so apply them to its unit/command line.
  Future<void> setVideoMaxFps(int value) => _setVideo(_settings.copyWith(maxFps: value));
  Future<void> setVideoMaxBitrateKbps(int value) =>
      _setVideo(_settings.copyWith(maxBitrateKbps: value));
  Future<void> setVideoCodec(String value) => _setVideo(_settings.copyWith(codec: value));
  Future<void> setVideoEncoder(String value) => _setVideo(_settings.copyWith(encoder: value));
  Future<void> setVideoDisplayIndex(int value) =>
      _setVideo(_settings.copyWith(displayIndex: value));
  Future<void> setAudioMuted(bool value) => _setVideo(_settings.copyWith(audioMuted: value));
  Future<void> setHideCursor(bool value) => _setVideo(_settings.copyWith(hideCursor: value));
  Future<void> setAllowInput(bool value) => _setVideo(_settings.copyWith(allowInput: value));
  Future<void> setSharedClipboard(bool value) =>
      _setVideo(_settings.copyWith(sharedClipboard: value));
  Future<void> setSharedClipboardImages(bool value) =>
      _setVideo(_settings.copyWith(sharedClipboardImages: value));
  Future<void> setFixedAccessCode(String value) =>
      _setVideo(_settings.copyWith(fixedAccessCode: value.trim()));
  Future<void> setSignalingOverride(String value) =>
      _setVideo(_settings.copyWith(signalingOverride: value.trim()));
  Future<void> setRelayOnly(bool value) => _setVideo(_settings.copyWith(relayOnly: value));
  Future<void> setTheme(String value) => _setVideo(_settings.copyWith(theme: value));
  Future<void> setGamepadSwapFaces(bool value) =>
      _setVideo(_settings.copyWith(gamepadSwapFaces: value));
  Future<void> setGamepadSwapTriggers(bool value) =>
      _setVideo(_settings.copyWith(gamepadSwapTriggers: value));
  Future<void> setGamepadDeadzone(int value) =>
      _setVideo(_settings.copyWith(gamepadDeadzone: value));
  Future<void> setRequireApproval(bool value) =>
      _setVideo(_settings.copyWith(requireApproval: value));
  Future<void> setApprovalTimeoutSec(int value) =>
      _setVideo(_settings.copyWith(approvalTimeoutSec: value));
  Future<void> setMicPlayback(bool value) =>
      _setVideo(_settings.copyWith(micPlayback: value));
  Future<void> setPrivacyScreen(bool value) =>
      _setVideo(_settings.copyWith(privacyScreen: value));
  Future<void> setFileTransfer(bool value) =>
      _setVideo(_settings.copyWith(fileTransfer: value));
  Future<void> setHdr(bool value) => _setVideo(_settings.copyWith(hdr: value));
  Future<void> setYuv444(bool value) => _setVideo(_settings.copyWith(yuv444: value));
  Future<void> setConservativeNat(bool value) =>
      _setVideo(_settings.copyWith(conservativeNat: value));
  Future<void> setBypassLocalProxy(bool value) =>
      _setVideo(_settings.copyWith(bypassLocalProxy: value));
  Future<void> setAudioChannels(int value) =>
      _setVideo(_settings.copyWith(audioChannels: value));
  Future<void> setLanguage(String value) =>
      _setVideo(_settings.copyWith(language: value));
  Future<void> setShowOsd(bool value) => _setVideo(_settings.copyWith(showOsd: value));
  Future<void> setWindowMode(String value) =>
      _setVideo(_settings.copyWith(windowMode: value));

  Future<void> _setVideo(UiHostSettings next) async {
    _settings = next;
    await store.saveUiSettings(_settings);
    HostLog.info(
      'video prefs saved; daemon args: '
      '${_settings.daemonVideoArgs.isEmpty ? '(engine defaults)' : _settings.daemonVideoArgs.join(' ')}',
    );
    notifyListeners();
  }

  @override
  void dispose() {
    HostLog.removeListener(_onLogLine);
    _daemonPoll?.cancel();
    for (final sub in _subs) {
      unawaited(sub.cancel());
    }
    session.dispose();
    signaling.dispose();
    super.dispose();
  }
}
