import 'dart:convert';
import 'dart:typed_data';

/// Ordered sizes for every non-empty representation in one native copy.
class ClipboardRawManifest {
  ClipboardRawManifest._(List<({String id, int size})> entries, this.size)
    : entries = List.unmodifiable(entries);

  static const maxFormats = 64;
  static const maxFormatIdBytes = 255;
  static const maxMetadataBytes = 32 * 1024;
  static const maxBytes = 64 * 1024 * 1024;
  static const headerBytes = 4;

  final List<({String id, int size})> entries;
  final int size;

  static bool _validId(String id) =>
      id.isNotEmpty &&
      !id.contains('\u0000') &&
      utf8.encode(id).length <= maxFormatIdBytes;

  static ClipboardRawManifest? decode(
    Uint8List metadata, {
    int rawLimit = maxBytes,
  }) {
    if (metadata.isEmpty || metadata.length > maxMetadataBytes) return null;
    try {
      final value = jsonDecode(utf8.decode(metadata));
      if (value is! List || value.isEmpty || value.length > maxFormats) {
        return null;
      }
      final entries = <({String id, int size})>[];
      final names = <String>{};
      var total = 0;
      final limit = rawLimit.clamp(0, maxBytes);
      for (final item in value) {
        if (item case [String id, int size]
            when size > 0 &&
                size <= limit - total &&
                _validId(id) &&
                names.add(id)) {
          entries.add((id: id, size: size));
          total += size;
        } else {
          return null;
        }
      }
      return ClipboardRawManifest._(entries, total);
    } on FormatException {
      return null;
    }
  }

  static ({Uint8List? bytes, bool tooLarge}) encodeSnapshot(
    Map<Object?, Object?> snapshot,
    Uint8List stamp,
    int limit,
  ) {
    const invalid = (bytes: null, tooLarge: false);
    const oversized = (bytes: null, tooLarge: true);
    if (snapshot['tooLarge'] == true) return oversized;
    final formats = snapshot['formats'];
    if (formats is! Map || formats.isEmpty || formats.length > maxFormats) return invalid;
    final nativeOrder = snapshot['formatOrder'];
    final ordered = <Object?>{
      if (nativeOrder is List) ...nativeOrder.where(formats.containsKey),
      ...formats.keys,
    };
    final entries = <(String, Uint8List)>[];
    var size = 0;
    for (final id in ordered) {
      final value = formats[id];
      if (id is! String || !_validId(id) || value is! Uint8List) return invalid;
      if (value.isEmpty) continue;
      if (value.length > limit - size) return oversized;
      size += value.length;
      entries.add((id, value));
    }
    if (entries.isEmpty) return invalid;
    final metadata = utf8.encode(jsonEncode([
      for (final (id, bytes) in entries) [id, bytes.length],
    ]));
    if (metadata.length > maxMetadataBytes) return invalid;
    final packet = Uint8List(stamp.length + headerBytes + metadata.length + size);
    packet.setAll(0, stamp);
    ByteData.sublistView(packet).setUint32(stamp.length, metadata.length, Endian.little);
    packet.setAll(stamp.length + headerBytes, metadata);
    var offset = stamp.length + headerBytes + metadata.length;
    for (final (_, bytes) in entries) {
      packet.setAll(offset, bytes);
      offset += bytes.length;
    }
    return (bytes: packet, tooLarge: false);
  }

  static Map<String, Uint8List>? decodePacket(
    Uint8List packet, {
    required int rawLimit,
  }) {
    if (packet.length <= headerBytes) return null;
    final metadataBytes = ByteData.sublistView(packet)
        .getUint32(0, Endian.little);
    final bodyOffset = headerBytes + metadataBytes;
    if (metadataBytes == 0 ||
        metadataBytes > maxMetadataBytes ||
        bodyOffset >= packet.length)
      return null;
    final manifest = decode(
      Uint8List.sublistView(packet, headerBytes, bodyOffset),
      rawLimit: rawLimit,
    );
    if (manifest == null || manifest.size != packet.length - bodyOffset)
      return null;
    final formats = <String, Uint8List>{};
    var offset = bodyOffset;
    for (final entry in manifest.entries) {
      formats[entry.id] = Uint8List.sublistView(
        packet,
        offset,
        offset + entry.size,
      );
      offset += entry.size;
    }
    return formats;
  }
}
