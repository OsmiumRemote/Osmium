import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

import 'aux_channel.dart';

class HostPortMapping {
  HostPortMapping(this._channel, this._approve) {
    _channel.portPacketReceived = _receive;
  }

  static const _allow = 1, _allowed = 2, _stop = 3, _open = 4, _opened = 5,
      _data = 6, _end = 7, _reset = 8;

  final AuxTransferChannel _channel;
  final Future<bool> Function(String address, int port) _approve;
  final Map<int, (String, int)> _rules = {};
  final Map<int, _MappedConnection> _connections = {};
  int? _pendingRule;
  bool _approvalVisible = false;
  bool _closed = false;

  Future<bool> _receive(Uint8List packet) async {
    if (_closed || packet.length < 5) return false;
    final fields = ByteData.sublistView(packet);
    final id = fields.getUint32(1, Endian.little);
    if (id == 0) return false;

    switch (packet[0]) {
      case _allow when packet.length >= 8 && packet.length <= 260:
        final port = fields.getUint16(5, Endian.little);
        final target = utf8.decode(packet.sublist(7), allowMalformed: true);
        if (port == 0 || !_validAddress(target)) {
          unawaited(_result(_allowed, id, 2));
        } else if (_approvalVisible || _rules.length >= 32) {
          unawaited(_result(_allowed, id, 2));
        } else {
          _pendingRule = id;
          _approvalVisible = true;
          unawaited(_authorize(id, target, port));
        }
        return true;
      case _stop when packet.length == 5:
        if (_pendingRule == id) _pendingRule = null;
        _rules.remove(id);
        for (final entry in _connections.entries.toList()) {
          if (entry.value.rule == id) _close(entry.key);
        }
        return true;
      case _open when packet.length == 9:
        final rule = fields.getUint32(5, Endian.little);
        final target = _rules[rule];
        if (_connections.containsKey(id)) return false;
        if (target == null || _connections.length >= 16) {
          unawaited(_result(_opened, id, 2));
        } else {
          final connection = _MappedConnection(rule);
          _connections[id] = connection;
          unawaited(_connect(id, connection, target));
        }
        return true;
      case _data when packet.length > 5:
        final connection = _connections[id];
        final socket = connection?.socket;
        if (connection == null || socket == null || connection.receivedEnd) {
          return false;
        }
        try {
          socket.add(Uint8List.sublistView(packet, 5));
          await socket.flush().timeout(const Duration(seconds: 12));
          return _connections[id] == connection;
        } on Exception {
          _close(id);
          return false;
        } on StateError {
          _close(id);
          return false;
        }
      case _end when packet.length == 5:
        final connection = _connections[id];
        final socket = connection?.socket;
        if (connection == null || socket == null || connection.receivedEnd) {
          return false;
        }
        connection.receivedEnd = true;
        try {
          await socket.close().timeout(const Duration(seconds: 12));
          if (connection.sentEnd) _close(id);
          return true;
        } on Exception {
          _close(id);
          return false;
        }
      case _reset when packet.length == 5:
        _close(id);
        return true;
      default:
        return false;
    }
  }

  bool _validAddress(String address) =>
      InternetAddress.tryParse(address) != null ||
      RegExp(r'^[a-zA-Z0-9][a-zA-Z0-9.-]{0,252}$').hasMatch(address);

  Future<void> _authorize(int id, String address, int port) async {
    var allowed = false;
    try {
      allowed = await _approve(address, port);
    } on Exception {
      allowed = false;
    } finally {
      _approvalVisible = false;
    }
    if (_closed || _pendingRule != id) return;
    _pendingRule = null;
    if (allowed) _rules[id] = (address, port);
    if (!await _result(_allowed, id, allowed ? 0 : 1)) _rules.remove(id);
  }

  Future<void> _connect(
    int id,
    _MappedConnection connection,
    (String, int) target,
  ) async {
    try {
      final socket = await Socket.connect(
        target.$1,
        target.$2,
        timeout: const Duration(seconds: 7),
      );
      if (_connections[id] != connection) {
        socket.destroy();
        return;
      }
      connection.socket = socket;
      if (!await _result(_opened, id, 0) || _connections[id] != connection) {
        _close(id);
        return;
      }
      await for (final bytes in socket) {
        for (var offset = 0; offset < bytes.length;) {
          final remaining = bytes.length - offset;
          final count = remaining.clamp(0, AuxTransferChannel.maxPortPacketBytes - 5);
          if (!await _send(_data, id, Uint8List.sublistView(bytes, offset, offset + count))) {
            if (_connections[id] == connection) {
              _close(id);
              await _send(_reset, id);
            }
            return;
          }
          offset += count;
        }
      }
      if (_connections[id] != connection) return;
      if (!await _send(_end, id)) {
        if (_connections[id] == connection) {
          _close(id);
          await _send(_reset, id);
        }
        return;
      }
      connection.sentEnd = true;
      if (connection.receivedEnd) _close(id);
    } on Exception {
      if (_connections[id] != connection) return;
      final opened = connection.socket != null;
      _close(id);
      if (opened) {
        await _send(_reset, id);
      } else {
        await _result(_opened, id, 2);
      }
    }
  }

  Future<bool> _result(int command, int id, int status) =>
      _send(command, id, [status]);

  Future<bool> _send(int command, int id, [List<int> payload = const []]) {
    if (_closed) return Future.value(false);
    final packet = Uint8List(5 + payload.length)..[0] = command;
    ByteData.sublistView(packet).setUint32(1, id, Endian.little);
    packet.setAll(5, payload);
    return _channel.sendPortPacket(packet);
  }

  void _close(int id) => _connections.remove(id)?.socket?.destroy();

  void dispose() {
    _closed = true;
    _pendingRule = null;
    _rules.clear();
    _channel.portPacketReceived = null;
    for (final connection in _connections.values) {
      connection.socket?.destroy();
    }
    _connections.clear();
  }
}

class _MappedConnection {
  _MappedConnection(this.rule);

  final int rule;
  Socket? socket;
  bool sentEnd = false;
  bool receivedEnd = false;
}
