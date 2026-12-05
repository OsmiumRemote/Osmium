import 'dart:async';
import 'dart:convert';
import 'dart:ffi';
import 'dart:io';
import 'dart:math';
import 'dart:typed_data';

import 'package:ffi/ffi.dart';
import 'package:path_provider/path_provider.dart';

import 'aux_channel.dart';

/// Exposes the application's receive directory to the authenticated controller.
class HostFileWorkspace {
  HostFileWorkspace(
    this.channel, {
    required this.direct,
    required this.fileAllowed,
    Future<Directory> Function()? receiveDirectory,
  }) : _receiveDirectory = receiveDirectory ?? _defaultReceiveDirectory {
    channel.workspaceControlReceived = _receive;
    channel.openWorkspaceFile = _open;
  }

  static const int _parallelFiles = 8;
  static const int _pageSize = 24;
  static final _random = Random.secure();
  final AuxTransferChannel channel;
  final bool Function() direct;
  final bool Function() fileAllowed;
  final Future<Directory> Function() _receiveDirectory;
  final _jobs = <int, _WorkspaceJob>{};
  bool _closed = false;

  static Future<Directory> _defaultReceiveDirectory() async {
    final dir = await getApplicationDocumentsDirectory();
    return Directory('${dir.path}/OsmiumReceived');
  }

  bool get _ready => !_closed && direct();
  bool get _canUpload =>
      _ready && fileAllowed() && channel.canReceiveWorkspaceFile;
  bool get _canDownload => _ready && fileAllowed() && channel.canSendFile;

  void _receive(Uint8List packet) {
    if (!_ready) return;
    try {
      final request = jsonDecode(utf8.decode(packet));
      if (request is! Map<String, dynamic>) return;
      final id = request['id'];
      final op = request['op'];
      if (id is! int || id < 1 || id > 0xffffffff || op is! String) return;
      if (op == 'cancel') {
        _jobs.remove(id)?.cancelled = true;
      } else {
        unawaited(_serve(id, op, request));
      }
    } on FormatException {
      // Ignore invalid control messages.
    }
  }

  Future<void> _serve(int id, String op, Map<String, dynamic> request) async {
    _WorkspaceJob? job;
    RandomAccessFile? stream;
    var error = 'target';
    try {
      if (!_canUpload && !_canDownload) throw const _WorkspaceError('denied');
      if (op == 'upload' || op == 'download') {
        final upload = op == 'upload';
        if (upload ? !_canUpload : !_canDownload)
          throw const _WorkspaceError('denied');
        final size = request['size'];
        if (size is! int || size < 0) throw const _WorkspaceError('size');
        final now = DateTime.now();
        _jobs.removeWhere(
          (_, item) =>
              item.waiting && now.difference(item.created).inSeconds > 25,
        );
        if (_jobs.length >= _parallelFiles || _jobs.containsKey(id))
          throw const _WorkspaceError('busy');
        _jobs[id] = job = _WorkspaceJob(size, upload);
      }
      final relative = request['path'];
      if (relative is! String) throw const _WorkspaceError('target');
      final root = await _receiveDirectory();
      if (!_ready || job?.cancelled == true) return;
      _ensureDirectory(root.path, create: true);
      switch (op) {
        case 'list':
          final directory = _resolve(root.path, relative);
          final entries = await _list(directory);
          final offset = request['offset'] ?? 0;
          if (offset is! int || offset < 0 || offset > entries.length)
            throw const _WorkspaceError('target');
          final page = entries.skip(offset).take(_pageSize).toList();
          await _reply(id, {
            'path': directory,
            'entries': page,
            'next': offset + page.length < entries.length
                ? offset + page.length
                : null,
            'canUpload': _canUpload,
            'canDownload': _canDownload,
          });
          return;
        case 'mkdir':
          if (!_canUpload) throw const _WorkspaceError('denied');
          _resolve(root.path, relative, createDirectories: true);
          await _reply(id, {});
          return;
        case 'upload':
          final destination = _availableName(
            _resolve(root.path, relative, file: true, createDirectories: true),
          );
          job!.destination = destination;
          job.verify = () {
            final name = destination.substring(root.path.length + 1);
            _resolve(root.path, name, file: true);
          };
          if (await _reply(id, {'path': destination})) return;
          break;
        case 'download':
          final source = _resolve(root.path, relative, file: true);
          if (FileSystemEntity.typeSync(source, followLinks: false) !=
              FileSystemEntityType.file) {
            throw const _WorkspaceError('source');
          }
          stream = await File(source).open();
          if (await stream.length() != job!.size)
            throw const _WorkspaceError('changed');
          if (await _reply(id, {'path': source}) &&
              _canDownload &&
              !job.cancelled) {
            job.waiting = false;
            final outgoing = stream;
            stream = null;
            await channel.sendWorkspaceFile(
              outgoing,
              job.size,
              id,
              () => _canDownload && !job!.cancelled,
            );
          }
          return;
        default:
          throw const _WorkspaceError('unsupported');
      }
    } on _WorkspaceError catch (exception) {
      error = exception.code;
    } on FileSystemException {
      error = 'target';
    } on ArgumentError {
      error = 'target';
    } finally {
      if (stream != null) await stream.close();
      if (job != null && (!job.upload || job.destination == null)) {
        _removeJob(id, job);
      }
    }
    if (job != null) _removeJob(id, job);
    await _reply(id, {'error': error});
  }

  Future<bool> _reply(int id, Map<String, Object?> fields) {
    if (!_ready) return Future.value(false);
    return channel.sendWorkspaceControl(
      Uint8List.fromList(
        utf8.encode(jsonEncode({'id': id, 'op': 'reply', ...fields})),
      ),
    );
  }

  void _removeJob(int id, _WorkspaceJob job) {
    if (identical(_jobs[id], job)) _jobs.remove(id);
  }

  AuxWorkspaceFile? _open(int id, int size) {
    final job = _jobs[id];
    if (!_canUpload ||
        job == null ||
        !job.upload ||
        !job.waiting ||
        job.cancelled ||
        job.size != size ||
        job.destination == null ||
        DateTime.now().difference(job.created).inSeconds > 25) {
      return null;
    }
    job.waiting = false;
    try {
      job.verify!();
      return _WorkspaceSink(
        job.destination!,
        job.verify!,
        () => _canUpload && !job.cancelled,
        () => _removeJob(id, job),
      );
    } on Exception {
      _removeJob(id, job);
      return null;
    }
  }

  static String _resolve(
    String root,
    String relative, {
    bool file = false,
    bool createDirectories = false,
  }) {
    if (relative.isEmpty && !file) return root;
    final parts = relative.split('/');
    if (utf8.encode(relative).length > 2048 ||
        parts.any((part) => !_portableName(part))) {
      throw const _WorkspaceError('target');
    }
    _ensureDirectory(root);
    var path = root;
    for (var index = 0; index < parts.length; index++) {
      path = '$path/${parts[index]}';
      if (file && index == parts.length - 1) {
        if (FileSystemEntity.typeSync(path, followLinks: false) ==
            FileSystemEntityType.link) {
          throw const _WorkspaceError('target');
        }
      } else {
        _ensureDirectory(path, create: createDirectories);
      }
    }
    return path;
  }

  static void _ensureDirectory(String path, {bool create = false}) {
    if (create &&
        FileSystemEntity.typeSync(path, followLinks: false) ==
            FileSystemEntityType.notFound) {
      Directory(path).createSync(recursive: true);
    }
    if (FileSystemEntity.typeSync(path, followLinks: false) !=
        FileSystemEntityType.directory) {
      throw const _WorkspaceError('target');
    }
  }

  static Future<List<Map<String, Object?>>> _list(String path) async {
    final entries = <Map<String, Object?>>[];
    await for (final item in Directory(path).list(followLinks: false)) {
      if (item is Link) continue;
      final name = item.path.split('/').last;
      if (!_portableName(name)) continue;
      final stat = await item.stat();
      final isDir = stat.type == FileSystemEntityType.directory;
      if (!isDir && stat.type != FileSystemEntityType.file) continue;
      entries.add({
        'name': name,
        'directory': isDir,
        'modified': stat.modified.millisecondsSinceEpoch,
        'size': isDir ? 0 : stat.size,
      });
    }
    entries.sort((a, b) {
      final dirA = a['directory'] == true;
      final dirB = b['directory'] == true;
      if (dirA != dirB) return dirA ? -1 : 1;
      return (a['name'] as String).compareTo(b['name'] as String);
    });
    return entries;
  }

  static bool _portableName(String name) =>
      name.isNotEmpty &&
      name != '.' &&
      name != '..' &&
      !name.endsWith('.') &&
      !name.endsWith(' ') &&
      !name.toLowerCase().startsWith('.osmium-incoming-') &&
      utf8.encode(name).length <= 255 &&
      !RegExp(r'[<>:"/\\|?*\x00-\x1f]').hasMatch(name) &&
      !RegExp(
        r'^(CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|COM[1-9¹²³]|LPT[1-9¹²³])$',
        caseSensitive: false,
      ).hasMatch(name.split('.').first.trimRight());

  String _availableName(String path) {
    if (FileSystemEntity.typeSync(path, followLinks: false) ==
            FileSystemEntityType.notFound &&
        !_jobs.values.any((job) => job.destination == path)) {
      return path;
    }
    final slash = path.lastIndexOf('/');
    final parts = path.substring(slash + 1).split('.');
    final ext = parts.length > 1 ? '.${parts.removeLast()}' : '';
    final stem = String.fromCharCodes(parts.join('.').runes.take(32));
    return '${path.substring(0, slash + 1)}$stem (${_uniqueSuffix()})'
        '${String.fromCharCodes(ext.runes.take(24))}';
  }

  static String _uniqueSuffix() => List.generate(
    12,
    (_) => _random.nextInt(256),
  ).map((byte) => byte.toRadixString(16).padLeft(2, '0')).join();

  void dispose() {
    _closed = true;
    channel.workspaceControlReceived = null;
    channel.openWorkspaceFile = null;
    for (final job in _jobs.values) {
      job.cancelled = true;
    }
    _jobs.clear();
  }
}

class _WorkspaceJob {
  _WorkspaceJob(this.size, this.upload);

  final int size;
  final bool upload;
  final created = DateTime.now();
  String? destination;
  void Function()? verify;
  bool waiting = true;
  bool cancelled = false;
}

class _WorkspaceError implements Exception {
  const _WorkspaceError(this.code);
  final String code;
}

class _WorkspaceSink implements AuxWorkspaceFile {
  _WorkspaceSink(this.target, this.verify, this.permission, this.finished)
    : temporary = File(
        '${File(target).parent.path}/.osmium-incoming-${HostFileWorkspace._uniqueSuffix()}',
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
  final void Function() finished;
  final File temporary;
  late final RandomAccessFile _file;
  Future<void>? _writing;
  bool _active = true;
  bool _committing = false;

  @override
  bool get allowed => _active && permission();

  @override
  Future<void> write(Uint8List bytes) {
    if (!allowed) throw const _WorkspaceError('denied');
    return _writing = _file.writeFrom(bytes).then<void>((_) {});
  }

  @override
  Future<void> commit() async {
    if (!allowed) throw const _WorkspaceError('denied');
    _committing = true;
    try {
      await _file.close();
      if (!allowed) throw const _WorkspaceError('denied');
      verify();
      _linkFile(temporary.path, target);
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
    finished();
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
