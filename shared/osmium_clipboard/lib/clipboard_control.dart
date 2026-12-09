import 'dart:typed_data';

import 'clipboard_codec.dart';

/// The control header used for file clipboard offers and range requests.
Uint8List clipboardPacket(
  int kind,
  int revision,
  int request, [
  Uint8List? payload,
]) {
  const headerSize = 9;
  final packet = Uint8List(headerSize + (payload?.length ?? 0));
  ByteData.sublistView(packet)
    ..setUint8(0, kind)
    ..setUint32(1, revision, Endian.little)
    ..setUint32(5, request, Endian.little);
  if (payload != null) packet.setAll(headerSize, payload);
  return packet;
}

class ClipboardStamp {
  ClipboardStamp(this.copiedAt, Uint8List source, this.copyId)
    : source = Uint8List.fromList(source).asUnmodifiableView();

  static const sourceBytes = 16;
  static const headerBytes = 32;

  final int copiedAt;
  final Uint8List source;
  final int copyId;

  String get sourceKey =>
      source.map((byte) => byte.toRadixString(16).padLeft(2, '0')).join();
  String get key => '$sourceKey:$copyId';

  static bool validSource(Uint8List bytes) =>
      bytes.length == sourceBytes && bytes.any((byte) => byte != 0);

  bool matchesSource(Uint8List? other) => sameSource(source, other);

  static bool sameSource(Uint8List first, Uint8List? other) {
    if (other == null || !validSource(other) || first.length != sourceBytes)
      return false;
    for (var index = 0; index < sourceBytes; index++) {
      if (first[index] != other[index]) return false;
    }
    return true;
  }

  Uint8List encode() {
    final bytes = Uint8List(headerBytes);
    ByteData.sublistView(bytes)
      ..setUint64(0, copiedAt, Endian.little)
      ..setUint64(24, copyId, Endian.little);
    bytes.setRange(8, 24, source);
    return bytes;
  }

  static ClipboardStamp? decode(Uint8List bytes, {int offset = 0}) {
    if (offset < 0 || bytes.length - offset < headerBytes) return null;
    final source = Uint8List.sublistView(bytes, offset + 8, offset + 24);
    final data = ByteData.sublistView(bytes, offset, offset + headerBytes);
    final copiedAt = data.getUint64(0, Endian.little);
    if (!validSource(source) || copiedAt < 0) return null;
    return ClipboardStamp(copiedAt, source, data.getUint64(24, Endian.little));
  }
}

enum ClipboardReceipt { synced, cancelled, failed }

/// Deduplicates the same source copy across parallel direct sessions.
abstract final class ClipboardCopyHistory {
  static final _copies = <String, ClipboardStamp>{};

  static bool contains(ClipboardStamp stamp) =>
      _copies[String.fromCharCodes(stamp.source)]?.copyId == stamp.copyId;

  static bool accept(ClipboardStamp stamp) {
    final key = String.fromCharCodes(stamp.source);
    if (_copies[key]?.copyId == stamp.copyId) return false;
    _copies[key] = stamp;
    return true;
  }

  static void clear(Uint8List source) =>
      _copies.remove(String.fromCharCodes(source));
}

/// Per-peer raw clipboard synchronization with one effective byte limit.
class ClipboardExchange {
  ClipboardExchange({
    required this.enabled,
    required this.body,
    required this.status,
  }) : received = ClipboardReceiver(
         (phase, size) => status(false, phase, 'raw', size),
       );

  final ClipboardReceiver received;
  final bool Function() enabled;
  final Future<ClipboardReceipt> Function(
    Uint8List bytes,
    bool Function() allowed,
  )
  body;
  final void Function(bool outgoing, String phase, String type, int size)
  status;
  int _generation = 0;

  static const maxBytes = ClipboardRawManifest.maxBytes;

  /// AUX Start carries framed length. The exact raw limit is reapplied when
  /// decoding the complete item, after its stamp and manifest are validated.
  static int rawPacketLimit(int rawByteLimit) => rawByteLimit <= 0
      ? 0
      : rawByteLimit.clamp(0, maxBytes) +
            ClipboardStamp.headerBytes +
            ClipboardRawManifest.headerBytes +
            ClipboardRawManifest.maxMetadataBytes;

  static ({ClipboardStamp stamp, Map<String, Uint8List> formats})?
  decodeRawBody(
    Uint8List bytes, {
    required int inlineLimit,
    required Uint8List peerSource,
  }) {
    final stamp = ClipboardStamp.decode(bytes);
    if (stamp == null || !stamp.matchesSource(peerSource)) return null;
    final formats = ClipboardRawManifest.decodePacket(
      Uint8List.sublistView(bytes, ClipboardStamp.headerBytes),
      rawLimit: inlineLimit,
    );
    return formats == null ? null : (stamp: stamp, formats: formats);
  }

  void clear() => _generation++;

  Future<bool> copyRaw(
    Map<Object?, Object?> snapshot, {
    required ClipboardStamp stamp,
    required int inlineLimit,
    required bool Function() current,
    Future<bool> Function()? ownsClipboard,
  }) async {
    if (!enabled() || !current()) return false;
    final generation = ++_generation;
    bool stillCurrent() => generation == _generation && enabled() && current();

    final manifest = ClipboardRawManifest.fromSnapshot(snapshot);
    if (snapshot['tooLarge'] == true ||
        (manifest != null && manifest.size > inlineLimit.clamp(0, maxBytes))) {
      status(true, 'tooLarge', 'raw', manifest?.size ?? -1);
      return false;
    }
    final metadata = manifest?.encode();
    if (manifest == null ||
        metadata == null ||
        metadata.length > ClipboardRawManifest.maxMetadataBytes) {
      status(true, 'failed', 'raw', -1);
      return false;
    }
    ClipboardReceipt receipt = ClipboardReceipt.failed;
    try {
      if (ownsClipboard != null && !await ownsClipboard()) return false;
      if (!stillCurrent()) return false;
      final bytes = manifest.encodePacket(
        snapshot['formats'],
        metadata,
        prefix: stamp.encode(),
      );
      if (bytes != null && stillCurrent()) {
        status(true, 'transferring', 'raw', manifest.size);
        receipt = await body(bytes, stillCurrent);
      }
    } on Exception {
      // Native access can end while reading the clipboard.
    }
    if (stillCurrent()) status(true, receipt.name, 'raw', manifest.size);
    return receipt != ClipboardReceipt.failed;
  }
}

class ClipboardReceiver {
  ClipboardReceiver(this._emit);
  final void Function(String phase, int size) _emit;
  int? latestTransfer;

  bool beginTransfer(int id, int size) {
    final latest = latestTransfer;
    if (latest != null && (id - latest).toSigned(32) <= 0) return false;
    latestTransfer = id;
    _emit('transferring', size);
    return true;
  }

  void endTransfer(int id, int size, String phase) {
    if (id == latestTransfer) _emit(phase, size);
  }

  Future<ClipboardReceipt> deliver(
    int transfer,
    Future<int?>? revision,
    bool Function() active,
    Future<bool?> Function(int revision, bool Function() current) write,
  ) async {
    bool current() => active() && transfer == latestTransfer;
    try {
      final expected = await revision;
      if (!current()) return ClipboardReceipt.cancelled;
      if (expected == null) return ClipboardReceipt.failed;
      return switch (await write(expected, current)) {
        true => ClipboardReceipt.synced,
        false => ClipboardReceipt.failed,
        null => ClipboardReceipt.cancelled,
      };
    } on Exception {
      return ClipboardReceipt.failed;
    }
  }
}
