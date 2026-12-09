import 'dart:async';
import 'dart:convert';
import 'dart:typed_data';

enum ClipboardFormat {
  text(1), image(2), html(9);
  const ClipboardFormat(this.wire);
  final int wire;
  static ClipboardFormat? fromWire(int wire) => switch (wire) {
    1 => text, 2 => image, 9 => html, _ => null,
  };
}

/// Clipboard representations share their wire format. The platform supplies
/// conversion between its native image representation and the wire DIB.
class ClipboardCodec {
  const ClipboardCodec(this.imageKey, this.encodeImage, this.decodeImage);
  final String imageKey;
  final FutureOr<Uint8List?> Function(Uint8List) encodeImage, decodeImage;

  ClipboardFormat? select(Map<Object?, Object?> source, {required bool richText}) {
    if (source['html'] case final String html when richText && html.isNotEmpty) return ClipboardFormat.html;
    if (source['text'] case final String text when text.isNotEmpty) return ClipboardFormat.text;
    return source[imageKey] is Uint8List ? ClipboardFormat.image : null;
  }

  FutureOr<Uint8List?> encode(ClipboardFormat format, Map<Object?, Object?>? source) {
    final text = source?['text'];
    final html = source?['html'];
    final image = source?[imageKey];
    return switch (format) {
      ClipboardFormat.text when text is String => utf8.encode(text),
      ClipboardFormat.html when html is String => utf8.encode(jsonEncode([text is String ? text : '', html])),
      ClipboardFormat.image when image is Uint8List => encodeImage(image),
      _ => null,
    };
  }

  // Captures the provider and format only. The original snapshot can be released.
  Future<Uint8List?> Function() loader(ClipboardFormat format, Future<Map<Object?, Object?>?> Function() read,
      Future<bool> Function()? ownsClipboard) => () async {
    final bytes = await encode(format, await read());
    return ownsClipboard == null || await ownsClipboard() ? bytes : null;
  };

  Future<Map<String, Object>?> decode(ClipboardFormat format, Uint8List bytes, {bool allowMalformedText = false}) async {
    switch (format) {
      case ClipboardFormat.text:
        return {'text': utf8.decode(bytes, allowMalformed: allowMalformedText)};
      case ClipboardFormat.html:
        return switch (jsonDecode(utf8.decode(bytes))) {
          [String text, String html] => {'text': text, 'html': html},
          _ => null,
        };
      case ClipboardFormat.image:
        final image = await decodeImage(bytes);
        return image == null ? null : {imageKey: image};
    }
  }
}
