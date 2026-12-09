import 'dart:convert';
import 'dart:typed_data';

enum ClipboardFormat {
  text(1),
  html(9),
  raw(10);

  const ClipboardFormat(this.wire);

  final int wire;

  static ClipboardFormat? fromWire(int wire) => switch (wire) {
    1 => text,
    9 => html,
    10 => raw,
    _ => null,
  };
}

/// Text and HTML used by peers without the raw clipboard capability.
class ClipboardCodec {
  const ClipboardCodec();

  ClipboardFormat? select(
    Map<Object?, Object?> source, {
    required bool richText,
  }) {
    if (source['html'] case final String html
        when richText && html.isNotEmpty) {
      return ClipboardFormat.html;
    }
    if (source['text'] case final String text when text.isNotEmpty) {
      return ClipboardFormat.text;
    }
    return null;
  }

  Uint8List? encode(ClipboardFormat format, Map<Object?, Object?>? source) {
    final text = source?['text'];
    final html = source?['html'];
    return switch (format) {
      ClipboardFormat.text when text is String => utf8.encode(text),
      ClipboardFormat.html when html is String => utf8.encode(
        jsonEncode([text is String ? text : '', html]),
      ),
      _ => null,
    };
  }

  Map<String, Object>? decode(
    ClipboardFormat format,
    Uint8List bytes, {
    bool allowMalformedText = false,
  }) {
    switch (format) {
      case ClipboardFormat.text:
        return {'text': utf8.decode(bytes, allowMalformed: allowMalformedText)};
      case ClipboardFormat.html:
        return switch (jsonDecode(utf8.decode(bytes))) {
          [String text, String html] => {'text': text, 'html': html},
          _ => null,
        };
      case ClipboardFormat.raw:
        return null;
    }
  }
}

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
    final sizes = snapshot['formatSizes'];
    final formats = sizes ?? snapshot['formats'];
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
      final int? length = sizes == null
          ? (value is Uint8List ? value.length : null)
          : (value is int ? value : null);
      if (length == null || length < 0 || length > maxBytes - total) {
        return null;
      }
      if (length == 0) continue;
      entries.add((id: id, size: length));
      total += length;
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

  /// Reads bytes by the original IDs, so an unordered platform response does
  /// not change the advertised wire order.
  Uint8List? encodePacket(Object? formats, Uint8List metadata) {
    if (formats is! Map ||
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
    final packet = Uint8List(headerBytes + metadata.length + size);
    ByteData.sublistView(packet).setUint32(0, metadata.length, Endian.little);
    packet.setAll(headerBytes, metadata);
    var offset = headerBytes + metadata.length;
    for (final bytes in bodies) {
      packet.setRange(offset, offset + bytes.length, bytes);
      offset += bytes.length;
    }
    return packet;
  }

  static Map<String, Uint8List>? decodePacket(
    Uint8List packet, {
    required int rawLimit,
    ClipboardRawManifest? expected,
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
    if (manifest == null ||
        manifest.size != packet.length - bodyOffset ||
        (expected != null && !manifest._matches(expected)))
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

  bool _matches(ClipboardRawManifest expected) {
    if (size != expected.size || entries.length != expected.entries.length)
      return false;
    for (var index = 0; index < entries.length; index++) {
      if (entries[index] != expected.entries[index]) return false;
    }
    return true;
  }
}
