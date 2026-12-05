import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:osmium_mac/services/session/aux_channel.dart';
import 'package:osmium_mac/services/session/host_port_mapping.dart';

Uint8List _transferStart(AuxTransferType type, int bytes, int chunks) =>
    (ByteData(24)
          ..setUint8(0, 10)
          ..setUint32(1, 2, Endian.little)
          ..setUint8(5, type.wireValue)
          ..setInt64(6, bytes, Endian.little)
          ..setUint32(14, chunks, Endian.little)
          ..setInt32(18, 1, Endian.little))
        .buffer
        .asUint8List();

class _TestWorkspaceFile implements AuxWorkspaceFile {
  int written = 0;
  bool aborted = false;

  @override
  bool get allowed => !aborted;

  @override
  Future<void> write(Uint8List bytes) async {
    written += bytes.length;
  }

  @override
  Future<void> commit() async => throw StateError('A partial file cannot commit');

  @override
  Future<void> abort() async {
    aborted = true;
  }
}

void main() {
  test('a malformed file batch is canceled without a completion ACK', () async {
    final sent = <Uint8List>[];
    final channel = AuxTransferChannel(
      sendRaw: (packet) {
        sent.add(packet);
        return true;
      },
    );
    addTearDown(channel.dispose);
    channel.sendFeatureConfig(sharedClipboard: false, fileTransfer: true);
    channel.handleIncomingPacket(
      _transferStart(AuxTransferType.fileBatch, 4, 1),
    );
    final chunk = ByteData(17)
      ..setUint8(0, 12)
      ..setUint32(1, 2, Endian.little)
      ..setUint32(9, 0x2144df1c, Endian.little); // CRC32 of four zero bytes.
    channel.handleIncomingPacket(chunk.buffer.asUint8List());
    await Future<void>.delayed(Duration.zero);
    expect(sent.map((packet) => packet.first), [1, 11, 14]);
    expect(sent.last[5], 4);
  });

  test('Aux receiver honors file preference and transfer dimensions', () {
    final sent = <Uint8List>[];
    final channel = AuxTransferChannel(
      sendRaw: (bytes) {
        sent.add(bytes);
        return true;
      },
    );
    addTearDown(channel.dispose);

    channel.sendFeatureConfig(sharedClipboard: true, fileTransfer: false);
    channel.handleIncomingPacket(
      _transferStart(AuxTransferType.fileBatch, 50, 1),
    );
    expect(sent.last[5], 0);

    channel.sendFeatureConfig(sharedClipboard: true, fileTransfer: true);
    channel.handleIncomingPacket(
      _transferStart(AuxTransferType.fileBatch, 50, 10),
    );
    expect(sent.last[5], 0);
    channel.handleIncomingPacket(
      _transferStart(AuxTransferType.fileBatch, 50, 1),
    );
    expect(sent.last[5], 1);
  });

  test('workspace streams a file above the 32-bit chunk count', () async {
    final file = _TestWorkspaceFile();
    final sent = <Uint8List>[];
    final channel = AuxTransferChannel(sendRaw: (packet) {
      sent.add(packet);
      return true;
    });
    addTearDown(channel.dispose);
    channel.sendFeatureConfig(
      sharedClipboard: false,
      fileTransfer: true,
      maxFileMb: 1,
    );

    const bytes = (1 << 32) * 1160 + 1;
    channel.openWorkspaceFile = (id, size) {
      expect(id, 7);
      expect(size, bytes);
      return file;
    };
    final start = Uint8List(28)
      ..setAll(0, _transferStart(AuxTransferType.workspaceData, bytes, 1));
    ByteData.sublistView(start).setUint32(24, 7, Endian.little);
    channel.handleIncomingPacket(start);
    expect(sent.last.take(6), [11, 2, 0, 0, 0, 1]);

    final chunk = ByteData(13 + 1160)
      ..setUint8(0, 12)
      ..setUint32(1, 2, Endian.little)
      ..setUint32(5, 0xffffffff, Endian.little)
      ..setUint32(9, 0xc6de556e, Endian.little);
    channel.handleIncomingPacket(chunk.buffer.asUint8List());
    await Future<void>.delayed(Duration.zero);
    expect(file.written, 0);

    chunk.setUint32(5, 0, Endian.little);
    channel.handleIncomingPacket(chunk.buffer.asUint8List());
    await Future<void>.delayed(Duration.zero);
    expect(file.written, 1160);
    expect(sent.last[0], 13);
    expect(ByteData.sublistView(sent.last).getUint32(5, Endian.little), 1);
    expect(sent.last[17], 0);

    channel.handleIncomingPacket(Uint8List.fromList([14, 2, 0, 0, 0, 5]));
    expect(file.aborted, isTrue);
  });

  test('port mapping requires approval and retransmits data to its socket', () async {
    final server = await ServerSocket.bind(InternetAddress.loopbackIPv4, 0);
    addTearDown(server.close);
    final accepted = Completer<void>();
    final disconnected = Completer<void>();
    final received = Completer<String>();
    final approval = Completer<bool>();
    final responses = StreamController<Uint8List>();
    final reader = StreamIterator(responses.stream);
    addTearDown(responses.close);
    addTearDown(reader.cancel);
    final subscription = server.listen((connection) {
      accepted.complete();
      addTearDown(connection.destroy);
      connection.listen((data) {
        if (!received.isCompleted) received.complete(utf8.decode(data));
        connection.add(data);
      }, onDone: disconnected.complete);
    });
    addTearDown(subscription.cancel);

    var dropChunk = false;
    late final AuxTransferChannel controller;
    final host = AuxTransferChannel(
      isHost: true,
      sendRaw: (data) {
        scheduleMicrotask(() => controller.handleIncomingPacket(data));
        return true;
      },
    );
    controller = AuxTransferChannel(sendRaw: (data) {
      if (dropChunk && data[0] == 12) {
        dropChunk = false;
      } else {
        scheduleMicrotask(() => host.handleIncomingPacket(data));
      }
      return true;
    });
    controller.portPacketReceived = (data) async {
      responses.add(data);
      return true;
    };
    final mapping = HostPortMapping(host, (address, port) {
      expect(address, '127.0.0.1');
      expect(port, server.port);
      return approval.future;
    });
    addTearDown(controller.dispose);
    addTearDown(host.dispose);
    addTearDown(mapping.dispose);

    Future<void> send(int command, int id, [List<int> payload = const []]) async {
      final packet = Uint8List(5 + payload.length)..[0] = command;
      ByteData.sublistView(packet).setUint32(1, id, Endian.little);
      packet.setAll(5, payload);
      expect(await controller.sendPortPacket(packet), isTrue);
    }

    Future<Uint8List> response(int command, int id) async {
      expect(await reader.moveNext().timeout(const Duration(seconds: 3)), isTrue);
      expect(reader.current[0], command);
      expect(ByteData.sublistView(reader.current).getUint32(1, Endian.little), id);
      return reader.current.sublist(5);
    }

    await send(1, 1, [server.port & 255, server.port >> 8, ...utf8.encode('127.0.0.1')]);
    await send(4, 2, [1, 0, 0, 0]);
    expect(await response(5, 2), [2]);
    expect(accepted.isCompleted, isFalse);
    approval.complete(true);
    expect(await response(2, 1), [0]);

    await send(4, 3, [1, 0, 0, 0]);
    expect(await response(5, 3), [0]);
    await accepted.future.timeout(const Duration(seconds: 3));
    dropChunk = true;
    await send(6, 3, utf8.encode('hello'));
    expect(await received.future.timeout(const Duration(seconds: 3)), 'hello');
    expect(await response(6, 3), utf8.encode('hello'));
    expect(dropChunk, isFalse);
    await send(3, 1);
    await disconnected.future.timeout(const Duration(seconds: 3));
    await send(4, 4, [1, 0, 0, 0]);
    expect(await response(5, 4), [2]);
  });
}
