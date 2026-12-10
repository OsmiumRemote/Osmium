import 'dart:async';
import 'dart:typed_data';

import 'aux_channel.dart';

typedef StandaloneFilePacket = ({int status, int packetType, Uint8List payload});

/// The desktop handshake owns the native transport. This session uses only its
/// authenticated, encrypted AUX packets and never starts a media engine.
class StandaloneFileChannel {
  StandaloneFileChannel({
    required bool isHost,
    required bool reliable,
    required bool Function(int type, Uint8List bytes) send,
    required StandaloneFilePacket Function(int maxBytes) receive,
    required bool Function() allowed,
    required void Function() onPeerReady,
  }) : _send = send,
       _receive = receive,
       _allowed = allowed,
       _onPeerReady = onPeerReady {
    aux = AuxTransferChannel(
      isHost: isHost,
      reliableUnderlyingTransport: reliable,
      sendRaw: (bytes) => !_ended.isCompleted && _allowed() && _send(auxData, bytes),
    );
    aux.enableStandaloneWorkspace();
  }

  static const auxData = 0x40;
  static const _keepaliveMs = 2000;
  static const _idleMs = 20000;

  final bool Function(int, Uint8List) _send;
  final StandaloneFilePacket Function(int) _receive;
  final bool Function() _allowed;
  final void Function() _onPeerReady;
  final _clock = Stopwatch();
  final _ended = Completer<void>();
  late final AuxTransferChannel aux;
  Timer? _timer;
  int _lastSent = -_keepaliveMs;
  int _lastReceived = 0;
  bool _ready = false;

  Future<void> get ended => _ended.future;

  void start() {
    if (_timer != null || _ended.isCompleted) return;
    _clock.start();
    _timer = Timer.periodic(const Duration(milliseconds: 20), (_) => _poll());
    _poll();
  }

  void _poll() {
    if (!_allowed()) return close();
    final now = _clock.elapsedMilliseconds;
    for (var i = 0; i < 48; i++) {
      final packet = _receive(AuxTransferChannel.maxPortPacketBytes);
      if (packet.status == -2) continue;
      if (packet.status < 0) return close();
      if (packet.status == 0) break;
      if (packet.packetType != auxData) continue;
      _lastReceived = now;
      if (!_ready) {
        _ready = true;
        _onPeerReady();
      }
      if (_ended.isCompleted) return;
      if (packet.payload.isNotEmpty) aux.handleStandaloneWorkspacePacket(packet.payload);
    }
    if (now - _lastReceived >= _idleMs) return close();
    if (now - _lastSent >= _keepaliveMs) {
      _lastSent = now;
      _send(auxData, Uint8List(0));
    }
  }

  void close() {
    if (_ended.isCompleted) return;
    _ended.complete();
    _timer?.cancel();
    _clock.stop();
    aux.dispose();
  }
}
