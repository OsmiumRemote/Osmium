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

/// Ordered formats from a single native clipboard copy. The manifest carries
/// only names and lengths. A request indexes this exact order.
class ClipboardRawManifest {
  ClipboardRawManifest._(List<({String id, int size})> entries)
    : entries = List.unmodifiable(entries);

  static const maxFormats = 64;
  static const maxFormatIdBytes = 255;

  final List<({String id, int size})> entries;

  List<String> get formatIds => entries.map((entry) => entry.id).toList();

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
    for (final id in ordered) {
      if (id is! String || !_validId(id)) return null;
      final value = formats[id];
      final int? length = sizes == null
          ? (value is Uint8List ? value.length : null)
          : (value is int ? value : null);
      if (length == null || length < 0) return null;
      if (length > 0) entries.add((id: id, size: length));
    }
    return entries.isEmpty ? null : ClipboardRawManifest._(entries);
  }

  static ClipboardRawManifest? decode(Uint8List json) {
    try {
      final value = jsonDecode(utf8.decode(json));
      if (value is! List || value.isEmpty || value.length > maxFormats)
        return null;
      final entries = <({String id, int size})>[];
      final names = <String>{};
      for (final item in value) {
        if (item case [String id, int size]
            when size > 0 && _validId(id) && names.add(id)) {
          entries.add((id: id, size: size));
        } else {
          return null;
        }
      }
      return ClipboardRawManifest._(entries);
    } on FormatException {
      return null;
    }
  }

  Uint8List encode() => utf8.encode(
    jsonEncode([
      for (final entry in entries) [entry.id, entry.size],
    ]),
  );

  ClipboardRawSelection? selectSupported(
    Iterable<String> formats,
    int maxBytes,
  ) {
    final supported = formats.toSet();
    return select([
      for (var index = 0; index < entries.length; ++index)
        if (supported.contains(entries[index].id)) index,
    ], maxBytes);
  }

  ClipboardRawSelection? decodeRequest(Uint8List json, int maxBytes) {
    try {
      final indexes = jsonDecode(utf8.decode(json));
      return indexes is List ? select(indexes, maxBytes) : null;
    } on FormatException {
      return null;
    }
  }

  ClipboardRawSelection? select(List<Object?> indexes, int maxBytes) {
    if (indexes.isEmpty || indexes.length > entries.length) return null;
    final valid = <int>[];
    var last = -1;
    var total = 0;
    for (final index in indexes) {
      if (index is! int || index <= last || index >= entries.length)
        return null;
      final length = entries[index].size;
      if (length > maxBytes - total) return null;
      total += length;
      last = index;
      valid.add(index);
    }
    return ClipboardRawSelection._(this, List.unmodifiable(valid), total);
  }
}

class ClipboardRawSelection {
  ClipboardRawSelection._(this._manifest, this.indexes, this.size);

  final ClipboardRawManifest _manifest;
  final List<int> indexes;
  final int size;

  List<String> get formatIds => [
    for (final index in indexes) _manifest.entries[index].id,
  ];

  Uint8List encodeRequest() => utf8.encode(jsonEncode(indexes));

  Uint8List? encodeBody(Object? formats) {
    if (formats is! Map) return null;
    final selected = <Uint8List>[];
    for (final index in indexes) {
      final entry = _manifest.entries[index];
      final bytes = formats[entry.id];
      if (bytes is! Uint8List || bytes.length != entry.size) return null;
      selected.add(bytes);
    }
    if (selected.length == 1) return selected.single;
    final body = Uint8List(size);
    var offset = 0;
    for (final bytes in selected) {
      body.setRange(offset, offset + bytes.length, bytes);
      offset += bytes.length;
    }
    return body;
  }

  Map<String, Uint8List>? decodeBody(Uint8List body) {
    if (body.length != size) return null;
    final formats = <String, Uint8List>{};
    var offset = 0;
    for (final index in indexes) {
      final entry = _manifest.entries[index];
      formats[entry.id] = Uint8List.sublistView(
        body,
        offset,
        offset + entry.size,
      );
      offset += entry.size;
    }
    return formats;
  }
}
