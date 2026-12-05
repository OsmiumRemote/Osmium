import 'dart:typed_data';

/// Controller-side input wire codec.
///
/// Builds the packets the host parses in `LinuxHost::ProcessInput`
/// (`proto::InputKeyPayload`, `InputMouseMovePayload`, `InputMouseButtonPayload`,
/// `InputMouseWheelPayload`). Layouts are little-endian and match
/// `native/osmium-engine/include/OsmiumProtocol.h` byte for byte, so the same
/// encoder works against the Windows, Android and Linux hosts.
class ClientInputCodec {
  ClientInputCodec._();

  // AppPacketType values (OsmiumProtocol.h).
  static const int typeInputKey = 0x30;
  static const int typeInputMouseMove = 0x31;
  static const int typeInputMouseButton = 0x32;
  static const int typeInputMouseWheel = 0x33;

  static const int headerSize = 4; // AppPacketHeader: type, flags, reserved u16
  static const int keyPayloadSize = headerSize + 8; // +vkCode, scanCode, isDown, isExtended, res
  static const int mouseMovePayloadSize = headerSize + 12; // +isAbsolute,3 res, two floats
  static const int mouseButtonPayloadSize = headerSize + 4; // +button, isDown, res
  static const int mouseWheelPayloadSize = headerSize + 4; // +two int16 deltas

  static ByteData _withHeader(int type, int payloadBytes) {
    final data = ByteData(headerSize + payloadBytes);
    data.setUint8(0, type);
    return data;
  }

  /// Keyboard event. `isExtended` marks the E0-prefixed scan codes (arrows,
  /// navigation cluster, right Ctrl/Alt) the Windows host expects.
  static Uint8List key({
    required int vkCode,
    required int scanCode,
    required bool down,
    bool extended = false,
  }) {
    final d = _withHeader(typeInputKey, 8);
    d.setUint16(4, vkCode & 0xFFFF, Endian.little);
    d.setUint16(6, scanCode & 0xFFFF, Endian.little);
    d.setUint8(8, down ? 1 : 0);
    d.setUint8(9, extended ? 1 : 0);
    return d.buffer.asUint8List();
  }

  /// Mouse move. Absolute mode sends normalized 0..1 coordinates, relative mode
  /// sends pixel deltas — exactly what `InputMouseMovePayload` carries.
  static Uint8List mouseMove({
    required bool absolute,
    required double x,
    required double y,
  }) {
    final d = _withHeader(typeInputMouseMove, 12);
    d.setUint8(4, absolute ? 1 : 0);
    d.setFloat32(8, x, Endian.little);
    d.setFloat32(12, y, Endian.little);
    return d.buffer.asUint8List();
  }

  /// Mouse button. 1 = left, 2 = right, 3 = middle (Windows VK_* order).
  static Uint8List mouseButton({required int button, required bool down}) {
    final d = _withHeader(typeInputMouseButton, 4);
    d.setUint8(4, button);
    d.setUint8(5, down ? 1 : 0);
    return d.buffer.asUint8List();
  }

  /// Wheel: positive y scrolls up, positive x scrolls right (host adds the
  /// platform sign convention).
  static Uint8List mouseWheel({int deltaX = 0, int deltaY = 0}) {
    final d = _withHeader(typeInputMouseWheel, 4);
    d.setInt16(4, deltaX, Endian.little);
    d.setInt16(6, deltaY, Endian.little);
    return d.buffer.asUint8List();
  }

  /// Releases every held key/button (Windows `ClientReleaseHeldInput`): the
  /// caller sends one packet per held key with `down: false`.
  static List<Uint8List> releaseHeldKeys(Iterable<int> vkCodes) =>
      vkCodes.map((vk) => key(vkCode: vk, scanCode: 0, down: false)).toList();

  static List<Uint8List> releaseHeldButtons(Iterable<int> buttons) =>
      buttons.map((b) => mouseButton(button: b, down: false)).toList();

  /// Size the host's parser enforces (`sizeof(proto::InputKeyPayload)` etc.).
  static int expectedSize(int type) {
    switch (type) {
      case typeInputKey:
        return keyPayloadSize;
      case typeInputMouseMove:
        return mouseMovePayloadSize;
      case typeInputMouseButton:
        return mouseButtonPayloadSize;
      case typeInputMouseWheel:
        return mouseWheelPayloadSize;
    }
    return 0;
  }
}