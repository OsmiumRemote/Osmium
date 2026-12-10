import 'dart:ffi';
import 'dart:io';
import 'dart:math';
import 'dart:typed_data';

import 'package:ffi/ffi.dart';

import 'aux_channel.dart';

final _random = Random.secure();

String workspaceFileSuffix() => List.generate(
  5,
  (_) => _random.nextInt(256).toRadixString(16).padLeft(2, '0'),
).join();

class WorkspaceFileSink implements AuxWorkspaceFile {
  WorkspaceFileSink(this.target, this.verify, this.permission, this.finished)
    : temporary = File(
        '${File(target).parent.path}/.osmium-incoming-${workspaceFileSuffix()}',
      ) {
    temporary.createSync(exclusive: true);
    try {
      _file = temporary.openSync(mode: FileMode.writeOnly);
    } on FileSystemException {
      temporary.deleteSync();
      rethrow;
    }
  }

  final String target;
  final void Function() verify;
  final bool Function() permission;
  final void Function(bool committed) finished;
  final File temporary;
  late final RandomAccessFile _file;
  Future<void>? _writing;
  bool _active = true;
  bool _committing = false;
  bool _committed = false;

  @override
  bool get allowed => _active && permission();

  @override
  Future<void> write(Uint8List bytes) {
    if (!allowed) throw const FileSystemException('文件传输授权已撤销');
    return _writing = _file.writeFrom(bytes).then<void>((_) {});
  }

  @override
  Future<void> commit() async {
    if (!allowed) throw const FileSystemException('文件传输授权已撤销');
    _committing = true;
    try {
      await _file.close();
      if (!allowed) throw const FileSystemException('文件传输授权已撤销');
      verify();
      _linkFile(temporary.path, target);
      _committed = true;
    } finally {
      _active = false;
      _committing = false;
      _cleanup();
    }
  }

  @override
  Future<void> abort() async {
    if (!_active) return;
    _active = false;
    if (_committing) return; // commit will observe cancellation and clean up
    try {
      await _writing;
    } on Exception {
      // A failed write still needs its temporary file removed.
    }
    try {
      await _file.close();
    } on FileSystemException {
      // The stream may already be closed.
    } finally {
      _cleanup();
    }
  }

  void _cleanup() {
    try {
      temporary.deleteSync();
    } on FileSystemException {
      // The committed file already has its own name.
    }
    finished(_committed);
  }

  // link(2) publishes atomically and fails if a file arrived under the same
  // name since the grant was issued. File.rename would overwrite it on Linux.
  static final _link = DynamicLibrary.process()
      .lookupFunction<
        Int32 Function(Pointer<Utf8>, Pointer<Utf8>),
        int Function(Pointer<Utf8>, Pointer<Utf8>)
      >('link');

  static void _linkFile(String temporary, String target) {
    final from = temporary.toNativeUtf8();
    final to = target.toNativeUtf8();
    try {
      if (_link(from, to) != 0)
        throw const FileSystemException('Cannot commit received file');
    } finally {
      calloc.free(from);
      calloc.free(to);
    }
  }
}
