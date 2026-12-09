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

  static ClipboardRawManifest? fromSnapshot(Map<Object?, Object?> snapshot) {
    final formats = snapshot['formats'];
    if (formats is! Map || formats.isEmpty || formats.length > maxFormats) {
      return null;
    }
    final nativeOrder = snapshot['formatOrder'];
    final ordered = <Object?>{
      if (nativeOrder is List) ...nativeOrder.where(formats.containsKey),
      ...formats.keys,
    };
    final entries = <({String id, int size})>[];
    var total = 0;
    for (final id in ordered) {
      if (id is! String || !_validId(id)) return null;
      final value = formats[id];
      if (value is! Uint8List) return null;
      final length = value.length;
      if (length == 0) continue;
      entries.add((id: id, size: length));
      total += length > maxBytes - total ? maxBytes + 1 - total : length;
    }
    return entries.isEmpty ? null : ClipboardRawManifest._(entries, total);
  }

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

  Uint8List encode() => utf8.encode(
    jsonEncode([
      for (final entry in entries) [entry.id, entry.size],
    ]),
  );

  /// Reads bytes by ID in the original order reported by the platform.
  Uint8List? encodePacket(
    Object? formats,
    Uint8List metadata, {
    required Uint8List prefix,
  }) {
    if (formats is! Map ||
        size > maxBytes ||
        metadata.isEmpty ||
        metadata.length > maxMetadataBytes) {
      return null;
    }
    final bodies = <Uint8List>[];
    for (final entry in entries) {
      final bytes = formats[entry.id];
      if (bytes is! Uint8List || bytes.length != entry.size) return null;
      bodies.add(bytes);
    }
    if (formats.values.any((value) => value is! Uint8List) ||
        formats.values
                .where((value) => (value as Uint8List).isNotEmpty)
                .length !=
            bodies.length) {
      return null;
    }
    final packet = Uint8List(
      prefix.length + headerBytes + metadata.length + size,
    );
    packet.setAll(0, prefix);
    ByteData.sublistView(packet)
        .setUint32(prefix.length, metadata.length, Endian.little);
    packet.setAll(prefix.length + headerBytes, metadata);
    var offset = prefix.length + headerBytes + metadata.length;
    for (final bytes in bodies) {
      packet.setRange(offset, offset + bytes.length, bytes);
      offset += bytes.length;
    }
    return packet;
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
