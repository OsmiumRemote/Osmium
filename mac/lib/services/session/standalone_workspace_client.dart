import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

import 'aux_channel.dart';
import 'workspace_file_sink.dart';
import 'workspace_mounts.dart';

export 'workspace_mounts.dart' show WorkspaceVolume;

typedef WorkspaceEntry = ({String name, bool directory, int size});
typedef RemoteWorkspaceDirectory = ({
  String path,
  String? parent,
  List<WorkspaceEntry> entries,
  bool canUpload,
  bool canDownload,
});

bool workspaceEntryName(String name) =>
    name.isNotEmpty &&
    name != '.' &&
    name != '..' &&
    utf8.encode(name).length <= 255 &&
    !RegExp(r'[/\\\x00-\x1f]').hasMatch(name);

String workspaceChildPath(String directory, String name) =>
    directory.endsWith('/') ? '$directory$name' : '$directory/$name';

bool _absoluteWorkspacePath(String path) =>
    path.startsWith('/') || RegExp(r'^[A-Za-z]:/').hasMatch(path);

List<WorkspaceVolume> workspaceVolumes(Object? value) => [
  if (value is List)
    for (final entry in value)
      if (entry case {'label': final String label, 'path': final String path}
          when label.isNotEmpty && _absoluteWorkspacePath(path))
        (label: label, path: path),
];

class StandaloneWorkspaceClient {
  StandaloneWorkspaceClient(this._aux) {
    _aux.workspaceControlReceived = _receive;
    _aux.openWorkspaceFile = _openDownload;
  }

  final AuxTransferChannel _aux;
  final _replies = <int, Completer<Map<String, dynamic>>>{};
  final _downloads = <int, _Download>{};
  var _serial = 0;
  bool _closed = false;

  int _next() => ++_serial;

  void _receive(Uint8List data) {
    try {
      final reply = jsonDecode(utf8.decode(data));
      if (reply is! Map<String, dynamic> || reply['op'] != 'reply') return;
      final id = reply['id'];
      if (id is! int) return;
      final done = _replies.remove(id);
      if (done != null && !done.isCompleted) done.complete(reply);
    } on FormatException {
      // Ignore malformed replies.
    }
  }

  Future<Map<String, dynamic>> _request(
    int id,
    String operation,
    Map<String, Object> fields,
  ) async {
    if (_closed) throw const FileSystemException('文件通道已断开');
    final reply = _replies[id] = Completer<Map<String, dynamic>>();
    final payload = Uint8List.fromList(
      utf8.encode(jsonEncode({'id': id, 'op': operation, ...fields})),
    );
    try {
      unawaited(
        _aux.sendWorkspaceControl(payload).then((sent) {
          if (!sent && !reply.isCompleted) {
            reply.complete({'error': 'disconnected'});
          }
        }),
      );
      final data = await reply.future.timeout(const Duration(seconds: 20));
      if (data['error'] case final String code) {
        throw FileSystemException(switch (code) {
          'denied' => '目标设备未授权此操作',
          'volume' => '目标磁盘不支持安全保存文件，请选择其它磁盘',
          'source' || 'changed' => '源文件已经改变，请刷新后重试',
          'busy' => '目标设备正在处理其它文件',
          'disconnected' => '文件通道已断开',
          _ => '目标设备无法处理这个文件路径',
        });
      }
      return data;
    } finally {
      _replies.remove(id);
    }
  }

  Future<List<WorkspaceVolume>> roots() async =>
      workspaceVolumes((await _request(_next(), 'roots', {}))['volumes']);

  Future<RemoteWorkspaceDirectory> list(String path) async {
    final entries = <WorkspaceEntry>[];
    var offset = 0;
    String? directory;
    String? parent;
    while (true) {
      final page = await _request(_next(), 'list', {
        'path': directory ?? path,
        'offset': offset,
      });
      final returnedPath = page['path'];
      final returnedParent = page['parent'];
      if (returnedPath is! String ||
          !_absoluteWorkspacePath(returnedPath) ||
          (returnedParent != null &&
              (returnedParent is! String ||
                  !_absoluteWorkspacePath(returnedParent))) ||
          (directory != null &&
              (directory != returnedPath || parent != returnedParent))) {
        throw const FileSystemException('远程目录路径无效，请刷新后重试');
      }
      directory = returnedPath;
      parent = returnedParent as String?;
      if (page['entries'] case final List items) {
        for (final item in items) {
          if (item
              case {
                'name': final String name,
                'directory': final bool directory,
                'size': final int size,
              }
              when workspaceEntryName(name) && size >= 0) {
            entries.add((name: name, directory: directory, size: size));
          }
        }
      }
      final next = page['next'];
      if (next == null) {
        return (
          path: directory,
          parent: parent,
          entries: entries,
          canUpload: page['canUpload'] == true,
          canDownload: page['canDownload'] == true,
        );
      }
      if (next is! int || next <= offset || next > 20000) {
        throw const FileSystemException('远程文件列表过大或无效');
      }
      offset = next;
    }
  }

  Future<void> upload(File source, String path) async {
    if (await FileSystemEntity.type(source.path, followLinks: false) !=
        FileSystemEntityType.file) {
      throw const FileSystemException('只能上传普通文件');
    }
    RandomAccessFile? file = await source.open();
    try {
      final size = await file.length();
      final id = _next();
      await _request(id, 'upload', {'path': path, 'size': size});
      final selected = file;
      // AUX owns the descriptor after this call.
      file = null;
      if (!await _aux.sendWorkspaceFile(selected, size, id, () => !_closed)) {
        throw const FileSystemException('上传未完成');
      }
    } finally {
      await file?.close();
    }
  }

  Future<void> download(String path, int size, File target) async {
    final root = await target.parent.resolveSymbolicLinks();
    if (_closed) throw const FileSystemException('文件通道已断开');
    if (!WorkspaceFileSink.canPublish(target.path)) {
      throw const FileSystemException('本机磁盘不支持安全保存文件，请选择其它磁盘');
    }
    final id = _next();
    final job = _downloads[id] = _Download(size, target, root);
    try {
      await _request(id, 'download', {'path': path, 'size': size});
      // The AUX transfer has its own receive timeout after the remote grants it.
      // A grant that never opens is removed after the handshake deadline.
      if (!await job.opened.future.timeout(
            const Duration(seconds: 20),
            onTimeout: () => false,
          ) ||
          !await job.done.future) {
        throw const FileSystemException('下载未完成或目标文件已存在');
      }
    } finally {
      _downloads.remove(id);
      await job.sink?.abort();
    }
  }

  AuxWorkspaceFile? _openDownload(int id, int size) {
    final job = _downloads[id];
    if (_closed || job == null || job.opened.isCompleted || size != job.size) {
      return null;
    }
    try {
      if (job.target.parent.resolveSymbolicLinksSync() != job.root ||
          FileSystemEntity.typeSync(job.target.path, followLinks: false) !=
              FileSystemEntityType.notFound) {
        throw const FileSystemException('目标文件已存在或目录已改变');
      }
      final sink = job.sink = WorkspaceFileSink(
        job.target.path,
        () {
          if (job.target.parent.resolveSymbolicLinksSync() != job.root) {
            throw const FileSystemException('目标目录已改变');
          }
        },
        () => !_closed && identical(_downloads[id], job),
        (committed) {
          if (!job.done.isCompleted) job.done.complete(committed);
        },
      );
      job.opened.complete(true);
      return sink;
    } on FileSystemException {
      job.opened.complete(false);
      return null;
    }
  }

  void dispose() {
    if (_closed) return;
    _closed = true;
    _aux.workspaceControlReceived = null;
    _aux.openWorkspaceFile = null;
    for (final reply in _replies.values) {
      if (!reply.isCompleted) reply.complete({'error': 'disconnected'});
    }
    _replies.clear();
    for (final job in _downloads.values) {
      if (!job.opened.isCompleted) job.opened.complete(false);
      if (!job.done.isCompleted) job.done.complete(false);
      unawaited(job.sink?.abort());
    }
    _downloads.clear();
  }
}

class _Download {
  _Download(this.size, this.target, this.root);
  final int size;
  final File target;
  final String root;
  final opened = Completer<bool>();
  final done = Completer<bool>();
  WorkspaceFileSink? sink;
}
