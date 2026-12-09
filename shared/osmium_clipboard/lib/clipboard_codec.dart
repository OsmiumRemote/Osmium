import 'dart:convert';
import 'dart:typed_data';

/// Encodes all non-empty representations of one native copy.
abstract final class ClipboardRawManifest {

  static const maxFormats = 64;
  static const maxFormatIdBytes = 255;
  static const maxMetadataBytes = 32 * 1024;
  static const maxBytes = 64 * 1024 * 1024;
  static const headerBytes = 4;

  static bool _validId(String id) =>
      id.isNotEmpty &&
      !id.contains('\u0000') &&
      utf8.encode(id).length <= maxFormatIdBytes;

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
    final metadataBytes = ByteData.sublistView(packet).getUint32(0, Endian.little);
    final start = headerBytes + metadataBytes;
    final size = packet.length - start;
    if (metadataBytes == 0 || metadataBytes > maxMetadataBytes ||
        size <= 0 || size > rawLimit.clamp(0, maxBytes)) return null;
    try {
      final metadata = jsonDecode(utf8.decode(Uint8List.sublistView(packet, headerBytes, start)));
      if (metadata is! List || metadata.isEmpty || metadata.length > maxFormats) return null;
      final formats = <String, Uint8List>{};
      var offset = start;
      for (final entry in metadata) {
        if (entry case [String id, int length]
            when length > 0 && length <= packet.length - offset &&
                _validId(id) && !formats.containsKey(id)) {
          formats[id] = Uint8List.sublistView(packet, offset, offset + length);
          offset += length;
        } else {
          return null;
        }
      }
      return offset == packet.length ? formats : null;
    } on FormatException {
      return null;
    }
  }
}
