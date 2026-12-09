import 'dart:ffi';
import 'dart:io';
import 'dart:typed_data';

import 'package:ffi/ffi.dart';

import '../engine/native_bindings.dart';

/// Read access to the original inode even if its path is removed or replaced.
class PinnedClipboardFile {
  PinnedClipboardFile._(this._file);

  final Pointer<Void> _file;
  static final _library = DynamicLibrary.open(NativeBindings.engineLibraryPath);
  static final _open = _library
      .lookupFunction<
        Pointer<Void> Function(Pointer<Utf8>, Int64, Int64),
        Pointer<Void> Function(Pointer<Utf8>, int, int)
      >('OsmiumPosix_OpenClipboardFile');
  static final _read = _library
      .lookupFunction<
        Int32 Function(Pointer<Void>, Int64, Pointer<Uint8>, Int32),
        int Function(Pointer<Void>, int, Pointer<Uint8>, int)
      >('OsmiumPosix_ReadClipboardFile');
  static final _close = _library
      .lookupFunction<
        Void Function(Pointer<Void>),
        void Function(Pointer<Void>)
      >('OsmiumPosix_CloseClipboardFile');

  factory PinnedClipboardFile.open(String path, int size, DateTime modified) {
    try {
      // Check all required symbols before owning a native handle.
      final open = _open;
      final read = _read;
      final close = _close;
      return using((arena) {
        final handle = open(
          path.toNativeUtf8(allocator: arena),
          size,
          modified.millisecondsSinceEpoch,
        );
        if (handle == nullptr) {
          throw const FileSystemException('Clipboard file changed');
        }
        if (read(handle, 0, nullptr, 0) != 0) {
          close(handle);
          throw const FileSystemException('Clipboard file changed');
        }
        return PinnedClipboardFile._(handle);
      });
    } on ArgumentError {
      throw const FileSystemException('Clipboard file reader is unavailable');
    }
  }

  Uint8List read(int offset, int length) => using((arena) {
    final buffer = arena<Uint8>(length);
    if (_read(_file, offset, buffer, length) != length) {
      throw const FileSystemException(
        'Clipboard file changed or could not be read',
      );
    }
    return Uint8List.fromList(buffer.asTypedList(length));
  });

  void verify() {
    if (_read(_file, 0, nullptr, 0) != 0) {
      throw const FileSystemException('Clipboard file changed');
    }
  }

  void close() => _close(_file);
}
