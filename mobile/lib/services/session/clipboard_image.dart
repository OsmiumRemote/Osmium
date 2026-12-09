import 'dart:convert';
import 'dart:io';
import 'dart:isolate';
import 'dart:typed_data';
import 'dart:ui' as ui;

const _bmpHeaderSize = 14;
const _maxImageBytes = 64 * 1024 * 1024;
final _deflate = ZLibCodec(raw: true);

/// Desktop AUX encodes a raw, deflated Windows DIB. The mobile bridge uses PNG.
Future<Uint8List?> encodeClipboardImage(Uint8List png) async {
  final image = await _decodeImage(png);
  if (image == null) return null;
  try {
    final pixels = await image.toByteData(
      format: ui.ImageByteFormat.rawStraightRgba,
    );
    if (pixels == null) return null;
    final rgba = pixels.buffer.asUint8List(
      pixels.offsetInBytes,
      pixels.lengthInBytes,
    );
    final width = image.width;
    final height = image.height;
    return await _encodeDibIsolated(width, height, rgba);
  } finally {
    image.dispose();
  }
}

Future<Uint8List?> decodeClipboardImage(Uint8List payload) async {
  final bmp = await Isolate.run(() => _decodeDib(payload));
  if (bmp == null) return null;
  final image = await _decodeImage(bmp);
  if (image == null) return null;
  try {
    final png = await image.toByteData(format: ui.ImageByteFormat.png);
    if (png == null || png.lengthInBytes > _maxImageBytes) return null;
    return png.buffer.asUint8List(png.offsetInBytes, png.lengthInBytes);
  } finally {
    image.dispose();
  }
}

Future<ui.Image?> _decodeImage(Uint8List bytes) async {
  final buffer = await ui.ImmutableBuffer.fromUint8List(bytes);
  try {
    final descriptor = await ui.ImageDescriptor.encoded(buffer);
    try {
      if (descriptor.width <= 0 ||
          descriptor.height <= 0 ||
          descriptor.width * descriptor.height > (_maxImageBytes - 124) ~/ 4) {
        return null;
      }
      final codec = await descriptor.instantiateCodec();
      try {
        return (await codec.getNextFrame()).image;
      } finally {
        codec.dispose();
      }
    } finally {
      descriptor.dispose();
    }
  } finally {
    buffer.dispose();
  }
}

Future<Uint8List> _encodeDibIsolated(int width, int height, Uint8List rgba) =>
    Isolate.run(() => _encodeDib(width, height, rgba));

Uint8List _encodeDib(int width, int height, Uint8List rgba) {
  const header = 108; // BITMAPV4HEADER with RGBA masks and sRGB color space.
  final dib = Uint8List(header + rgba.length);
  ByteData.sublistView(dib)
    ..setUint32(0, header, Endian.little)
    ..setInt32(4, width, Endian.little)
    ..setInt32(8, -height, Endian.little)
    ..setUint16(12, 1, Endian.little)
    ..setUint16(14, 32, Endian.little)
    ..setUint32(16, 3, Endian.little)
    ..setUint32(20, rgba.length, Endian.little)
    ..setUint32(40, 0x00ff0000, Endian.little)
    ..setUint32(44, 0x0000ff00, Endian.little)
    ..setUint32(48, 0x000000ff, Endian.little)
    ..setUint32(52, 0xff000000, Endian.little)
    ..setUint32(56, 0x73524742, Endian.little);
  for (var index = 0; index < rgba.length; index += 4) {
    dib[header + index] = rgba[index + 2];
    dib[header + index + 1] = rgba[index + 1];
    dib[header + index + 2] = rgba[index];
    dib[header + index + 3] = rgba[index + 3];
  }
  return Uint8List.fromList(_deflate.encode(dib));
}

Uint8List? _decodeDib(Uint8List payload) {
  final sink = _BoundedImageSink();
  try {
    final decoder = _deflate.decoder.startChunkedConversion(sink);
    decoder.add(payload);
    decoder.close();
    final dib = sink.bytes.takeBytes();
    if (dib.length < 40) return null;
    final view = ByteData.sublistView(dib);
    final header = view.getUint32(0, Endian.little);
    final width = view.getInt32(4, Endian.little);
    final height = view.getInt32(8, Endian.little).abs();
    final depth = view.getUint16(14, Endian.little);
    final compression = view.getUint32(16, Endian.little);
    if (![40, 52, 56, 108, 124].contains(header) ||
        header >= dib.length ||
        width <= 0 ||
        height <= 0 ||
        width * height > _maxImageBytes ~/ 4 ||
        ![1, 4, 8, 16, 24, 32].contains(depth) ||
        ![0, 3, 6].contains(compression)) {
      return null;
    }
    final palette = view.getUint32(32, Endian.little);
    if (palette > 256) return null;
    final offset =
        header +
        (palette == 0 && depth <= 8 ? 1 << depth : palette) * 4 +
        (header == 40 && compression != 0 ? (compression == 6 ? 16 : 12) : 0);
    final rowBytes = ((width * depth + 31) ~/ 32) * 4;
    if (offset + rowBytes * height > dib.length) return null;
    final bmp = Uint8List(_bmpHeaderSize + dib.length);
    final output = ByteData.sublistView(bmp);
    bmp[0] = 0x42;
    bmp[1] = 0x4d;
    output.setUint32(2, bmp.length, Endian.little);
    output.setUint32(10, _bmpHeaderSize + offset, Endian.little);
    bmp.setAll(_bmpHeaderSize, dib);
    return bmp;
  } on FormatException {
    return null;
  }
}

class _BoundedImageSink extends ByteConversionSink {
  final bytes = BytesBuilder();

  @override
  void add(List<int> chunk) {
    if (bytes.length + chunk.length > _maxImageBytes) {
      throw const FormatException('Clipboard image too large');
    }
    bytes.add(chunk);
  }

  @override
  void close() {}
}
