import 'dart:io';
import 'dart:math';
import 'dart:typed_data';

Future<Uint8List>? _source;

/// One installation ID shared by all windows. A file lock also serializes
/// first launch if two processes open the same application profile.
Future<Uint8List> clipboardSourceUuid(Future<Directory> Function() directory) =>
    _source ??= _openUuid(directory).onError((Object e, StackTrace st) {
      _source = null;
      Error.throwWithStackTrace(e, st);
    });

Future<Uint8List> _openUuid(Future<Directory> Function() directory) async {
  final dir = await directory();
  await dir.create(recursive: true);
  final file = await File('${dir.path}/clipboard-source.uuid').open(mode: FileMode.append);
  try {
    await file.lock(FileLock.blockingExclusive);
    await file.setPosition(0);
    final saved = await file.read(17);
    if (saved.length == 16 && saved.any((b) => b != 0)) return saved;
    final random = Random.secure();
    final id = Uint8List.fromList(List.generate(16, (_) => random.nextInt(256)));
    id[6] = (id[6] & 15) | 0x40;
    id[8] = (id[8] & 63) | 0x80;
    await file.truncate(0);
    await file.writeFrom(id);
    await file.flush();
    return id;
  } finally {
    await file.close();
  }
}

/// Flutter desktop windows and mobile sessions share the application isolate.
class ClipboardSourceLease {
  ClipboardSourceLease(Uint8List id) : _key = String.fromCharCodes(id) {
    final count = _connected[_key] ?? 0;
    isFirst = count == 0;
    _connected[_key] = count + 1;
  }
  static final _connected = <String, int>{};
  static bool isConnected(Uint8List id) => _connected.containsKey(String.fromCharCodes(id));
  final String _key;
  late final bool isFirst;
  bool _closed = false;

  bool close() {
    if (_closed) return false;
    _closed = true;
    final count = _connected[_key]!;
    if (count == 1) {
      _connected.remove(_key);
      return true;
    }
    _connected[_key] = count - 1;
    return false;
  }
}
