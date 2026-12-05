import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:osmium_linux_host/services/session/client_input_codec.dart';

void main() {
  group('wire layout matches OsmiumProtocol.h', () {
    test('key packet', () {
      final p = ClientInputCodec.key(vkCode: 0x41, scanCode: 0x1E, down: true);
      expect(p.length, 12); // hdr4 + vk2 + scan2 + down1 + ext1 + res2
      final d = ByteData.sublistView(p);
      expect(d.getUint8(0), 0x30);
      expect(d.getUint16(4, Endian.little), 0x41);
      expect(d.getUint16(6, Endian.little), 0x1E);
      expect(d.getUint8(8), 1);
      expect(d.getUint8(9), 0);
    });

    test('key up with extended flag', () {
      final p = ClientInputCodec.key(
          vkCode: 0x25, scanCode: 0x4B, down: false, extended: true);
      final d = ByteData.sublistView(p);
      expect(d.getUint8(8), 0);
      expect(d.getUint8(9), 1);
    });

    test('mouse move absolute', () {
      final p = ClientInputCodec.mouseMove(absolute: true, x: 0.25, y: 0.75);
      expect(p.length, 16); // hdr4 + abs1 + res3 + two floats
      final d = ByteData.sublistView(p);
      expect(d.getUint8(0), 0x31);
      expect(d.getUint8(4), 1);
      expect(d.getFloat32(8, Endian.little), closeTo(0.25, 1e-6));
      expect(d.getFloat32(12, Endian.little), closeTo(0.75, 1e-6));
    });

    test('mouse button', () {
      final p = ClientInputCodec.mouseButton(button: 2, down: true);
      expect(p.length, 8);
      final d = ByteData.sublistView(p);
      expect(d.getUint8(0), 0x32);
      expect(d.getUint8(4), 2);
      expect(d.getUint8(5), 1);
    });

    test('mouse wheel deltas are signed little-endian', () {
      final p = ClientInputCodec.mouseWheel(deltaX: -120, deltaY: 240);
      expect(p.length, 8);
      final d = ByteData.sublistView(p);
      expect(d.getUint8(0), 0x33);
      expect(d.getInt16(4, Endian.little), -120);
      expect(d.getInt16(6, Endian.little), 240);
    });

    test('release helpers emit button-up packets', () {
      final ups = ClientInputCodec.releaseHeldKeys([0x41, 0x42]);
      expect(ups.length, 2);
      for (final u in ups) {
        expect(ByteData.sublistView(u).getUint8(8), 0);
      }
    });
  });
}
