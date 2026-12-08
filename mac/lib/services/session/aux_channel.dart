import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

import 'package:path_provider/path_provider.dart';

import '../../core/models/osmium_settings.dart' show FileTransferDirection;
import 'clipboard_image.dart';

enum AuxTransferType {
  clipboardText(1),
  clipboardImage(2),
  fileBatch(3),
  desktopWallpaper(4),
  fileClipboard(5),
  portMapping(6),
  workspaceControl(7),
  workspaceData(8),
  clipboardHtml(9);

  const AuxTransferType(this.wireValue);
  final int wireValue;

  static AuxTransferType? fromWire(int v) => switch (v) {
    1 => AuxTransferType.clipboardText,
    2 => AuxTransferType.clipboardImage,
    3 => AuxTransferType.fileBatch,
    4 => AuxTransferType.desktopWallpaper,
    5 => AuxTransferType.fileClipboard,
    6 => AuxTransferType.portMapping,
    7 => AuxTransferType.workspaceControl,
    8 => AuxTransferType.workspaceData,
    9 => AuxTransferType.clipboardHtml,
    _ => null,
  };
}

abstract interface class AuxWorkspaceFile {
  bool get allowed;
  Future<void> write(Uint8List bytes);
  Future<void> commit();
  Future<void> abort();
}

class AuxTransferProgressEvent {
  const AuxTransferProgressEvent({
    required this.isOutgoing,
    required this.type,
    required this.summaryName,
    required this.transferredBytes,
    required this.totalBytes,
    required this.completed,
    this.failed = false,
    this.message = '',
  });

  final bool isOutgoing;
  final AuxTransferType type;
  final String summaryName;
  final int transferredBytes;
  final int totalBytes;
  final bool completed;
  final bool failed;
  final String message;

  double get progress =>
      totalBytes <= 0 ? 0.0 : (transferredBytes / totalBytes).clamp(0.0, 1.0);
}

class ClipboardFileManifest {
  ClipboardFileManifest._(this.bytes, this.entries, this.length);

  final Uint8List bytes;
  final Map<String, (int size, bool dir)> entries;
  final int length;

  static ClipboardFileManifest? parse(Uint8List bytes) {
    try {
      final json = jsonDecode(utf8.decode(bytes)) as Map<String, dynamic>;
      final roots = (json['roots'] as List).cast<String>();
      final entries = <String, (int, bool)>{};
      var length = 4 + bytes.length;
      for (final value in (json['items'] as List).cast<Map<String, dynamic>>()) {
        final path = value['rel'] as String;
        final size = value['size'] as int;
        final directory = value['dir'] == true;
        if (size < 0 || directory && size != 0 || entries.containsKey(path) ||
            path.contains('\0') || path.contains(':') || path.contains('\\') ||
            path.split('/').any((p) => p.isEmpty || p == '.' || p == '..')) return null;
        entries[path] = (size, directory);
        length += size;
        if (length < 0 || length > 8192 * 1024 * 1024) return null;
      }
      final rootSet = roots.toSet();
      if (entries.isEmpty || entries.length > 10000 || rootSet.length != roots.length) return null;
      for (final path in entries.keys) {
        final slash = path.lastIndexOf('/');
        if (slash < 0 ? !rootSet.remove(path) : entries[path.substring(0, slash)]?.$2 != true) return null;
      }
      if (rootSet.isNotEmpty || entries.keys.map((p) => p.toLowerCase()).toSet().length != entries.length) return null;
      return ClipboardFileManifest._(bytes, entries, length);
    } on Object {
      return null; // Untrusted offer metadata.
    }
  }

  List<Map<String, Object>> get nativeEntries => [
    for (final entry in entries.entries)
      {'relativePath': entry.key, 'size': entry.value.$1, 'isDirectory': entry.value.$2}
  ];
}

class ClipboardFileDownload implements AuxWorkspaceFile {
  ClipboardFileDownload(this.manifest, this.directory, this._publish) {
    _items = [
      for (final entry in manifest.entries.entries)
        if (!entry.value.$2 && entry.value.$1 > 0) (entry.key, entry.value.$1),
    ];
    _header = Uint8List(4 + manifest.bytes.length);
    ByteData.sublistView(_header).setUint32(0, manifest.bytes.length, Endian.little);
    _header.setAll(4, manifest.bytes);
  }

  final ClipboardFileManifest manifest;
  final Directory directory;
  final Future<bool> Function() _publish;
  final _finished = Completer<bool>();
  late final List<(String, int)> _items;
  late final Uint8List _header;
  int? transfer;
  bool _cancelled = false;
  Future<void>? _io;
  int _headerOffset = 0;
  int _fileIndex = 0;
  int _remaining = 0;
  RandomAccessFile? _file;

  Future<bool> get result => _finished.future;
  int get length => manifest.length;

  @override
  bool get allowed => !_cancelled;

  @override
  Future<void> write(Uint8List bytes) => _io = _write(bytes);

  Future<void> _write(Uint8List bytes) async {
    var offset = 0;
    while (offset < bytes.length && _headerOffset < _header.length) {
      if (bytes[offset++] != _header[_headerOffset++]) {
        throw const FileSystemException('Clipboard files differ from their offer.');
      }
    }
    while (offset < bytes.length) {
      if (_cancelled || _fileIndex >= _items.length) throw const FileSystemException('Invalid clipboard file batch');
      if (_file == null) {
        final (path, size) = _items[_fileIndex];
        final file = File('${directory.path}/$path');
        await file.parent.create(recursive: true);
        await file.create(exclusive: true);
        _file = await file.open(mode: FileMode.write);
        _remaining = size;
      }
      final count = (bytes.length - offset).clamp(0, _remaining);
      await _file!.writeFrom(bytes, offset, offset + count);
      offset += count;
      _remaining -= count;
      if (_remaining == 0) {
        await _file!.close();
        _file = null;
        _fileIndex++;
      }
    }
  }

  @override
  Future<void> commit() async {
    if (_cancelled || _headerOffset != _header.length || _fileIndex != _items.length) {
      throw const FileSystemException('Incomplete clipboard file batch');
    }
    for (final entry in manifest.entries.entries) {
      final path = '${directory.path}/${entry.key}';
      if (entry.value.$2) {
        await Directory(path).create(recursive: true);
      } else if (entry.value.$1 == 0) {
        final file = File(path);
        await file.parent.create(recursive: true);
        await file.create(exclusive: true);
      }
    }
    if (_cancelled) throw const FileSystemException('Clipboard paste was canceled');
    final publishing = _publish();
    _io = publishing.then<void>((_) {});
    if (!await publishing) throw const FileSystemException('Could not finish Finder clipboard paste');
    if (!_finished.isCompleted) _finished.complete(true);
  }

  @override
  Future<void> abort() async {
    if (_finished.isCompleted || _cancelled) return;
    _cancelled = true;
    try { await _io; } on Exception { }
    if (_finished.isCompleted) return;
    await _file?.close();
    _finished.complete(false);
  }
}

class _FileSource {
  const _FileSource(this.path, this.size, this.modified);
  final String path;
  final int size;
  final DateTime modified;
}

class _PreparedBatch {
  const _PreparedBatch(this.roots, this.manifest, this.files, this.fileBytes);
  final List<String> roots;
  final Uint8List manifest;
  final List<_FileSource> files;
  final int fileBytes;
  int get length => 4 + manifest.length + fileBytes;
  String get summary => roots.length == 1 ? roots.single : '${roots.length} 个项目';
}

class _BatchReader {
  _BatchReader(this.batch) {
    prefix = Uint8List(4 + batch.manifest.length);
    ByteData.sublistView(prefix).setUint32(0, batch.manifest.length, Endian.little);
    prefix.setAll(4, batch.manifest);
  }

  final _PreparedBatch batch;
  late final Uint8List prefix;
  int prefixOffset = 0;
  int fileIndex = 0;
  int remaining = 0;
  RandomAccessFile? input;

  Uint8List read(int size) {
    final bytes = Uint8List(size);
    final fromPrefix = (prefix.length - prefixOffset).clamp(0, size);
    bytes.setRange(0, fromPrefix, prefix, prefixOffset);
    prefixOffset += fromPrefix;
    var offset = fromPrefix;
    while (offset < size) {
      if (input == null) {
        while (fileIndex < batch.files.length && batch.files[fileIndex].size == 0) {
          fileIndex++;
        }
        if (fileIndex >= batch.files.length) throw const FileSystemException('Invalid clipboard file size');
        final file = batch.files[fileIndex];
        if (FileSystemEntity.typeSync(file.path, followLinks: false) != FileSystemEntityType.file ||
            File(file.path).lastModifiedSync() != file.modified) {
          throw const FileSystemException('Clipboard file changed');
        }
        input = File(file.path).openSync();
        remaining = file.size;
        if (input!.lengthSync() != remaining) throw const FileSystemException('Clipboard file changed');
      }
      final count = (size - offset).clamp(0, remaining);
      if (input!.readIntoSync(bytes, offset, offset + count) != count) {
        throw const FileSystemException('Clipboard file was truncated');
      }
      offset += count;
      remaining -= count;
      if (remaining == 0) {
        final file = batch.files[fileIndex++];
        close();
        if (File(file.path).lastModifiedSync() != file.modified) throw const FileSystemException('Clipboard file changed');
      }
    }
    return bytes;
  }

  void close() {
    input?.closeSync();
    input = null;
  }
}

class _OutgoingTransfer {
  _OutgoingTransfer({
    required this.id,
    required this.type,
    required this.payload,
    required this.itemCount,
    required this.summaryName,
    required this.totalChunks,
    this.completion,
    this.source,
    this.fileBytes = 0,
    this.grant = 0,
    this.keepSending,
    this.batchReader,
    this.clipboardRequest = 0,
  }) : createdMs = DateTime.now().millisecondsSinceEpoch,
       lastActivityMs = DateTime.now().millisecondsSinceEpoch;

  final int id;
  final AuxTransferType type;
  final Uint8List payload;
  final int itemCount;
  final String summaryName;
  final int totalChunks;
  final Completer<bool>? completion;
  final RandomAccessFile? source;
  final int fileBytes;
  final int grant;
  final bool Function()? keepSending;
  final _BatchReader? batchReader;
  final int clipboardRequest;
  final workspaceChunks = <int, Uint8List>{};
  bool get streaming => source != null || batchReader != null;
  int get totalBytes => streaming ? fileBytes : payload.length;

  bool startAccepted = false;
  int baseSeq = 0;
  int nextSendSeq = 0;
  int createdMs;
  int lastStartSendMs = 0;
  int lastActivityMs;
  final Map<int, int> inFlightLastSentMs = {};
  final Set<int> acked = {};
}

class _IncomingTransfer {
  _IncomingTransfer({
    required this.id,
    required this.type,
    required this.totalBytes,
    required this.totalChunks,
    required this.itemCount,
    required this.summaryName,
    this.workspace,
    this.clipboardRevision,
  }) : lastActivityMs = DateTime.now().millisecondsSinceEpoch;

  final int id;
  final AuxTransferType type;
  final int totalBytes;
  final int totalChunks;
  final int itemCount;
  final String summaryName;
  final AuxWorkspaceFile? workspace;
  final Future<int?>? clipboardRevision;
  bool writing = false;
  bool superseded = false;

  int baseSeq = 0;
  int receivedBytes = 0;
  int lastActivityMs;
  int lastAckSentMs = 0;
  bool ackDirty = false;
  int chunksSinceAck = 0;
  final Map<int, Uint8List> outOfOrder = {};
  final BytesBuilder assembled = BytesBuilder(copy: false);
}

class AuxTransferChannel {
  AuxTransferChannel({
    required bool Function(Uint8List data) sendRaw,
    bool reliableUnderlyingTransport = false,
    bool isHost = false,
  }) : _isHost = isHost,
       _nextId = isHost ? 2 : 1,
       _startRetransmitMs = reliableUnderlyingTransport ? 600 : 200,
       _chunkRetransmitMs = reliableUnderlyingTransport ? 600 : 140,
       _maxBurst = reliableUnderlyingTransport ? 20 : 10 {
    _sendRaw = sendRaw;
    _pumpTimer = Timer.periodic(
      const Duration(milliseconds: 20),
      (_) => _pump(),
    );
  }

  static const int _kindFeatureConfig = 1;
  static const int _kindFeatureConfigAck = 2;
  static const int _kindTransferStart = 10;
  static const int _kindTransferStartAck = 11;
  static const int _kindTransferChunk = 12;
  static const int _kindTransferAck = 13;
  static const int _kindTransferCancel = 14;

  static const int _chunkSize = 1160;
  static const int _windowSize = 48;
  static const int _workspaceWindowSize = 1024;
  static const int maxPortPacketBytes = 16 * 1024 + 5;

  static final List<int> _crc32Table = _buildCrc32Table();

  late final bool Function(Uint8List data) _sendRaw;
  final int _startRetransmitMs;
  final int _chunkRetransmitMs;
  final int _maxBurst;
  Timer? _pumpTimer;
  final bool _isHost;
  int _nextId;
  int _configSeq = 0;
  int _lastPeerConfigSeq = -1;
  Uint8List? _featureConfig;
  int _nextConfigSendMs = 0;
  bool? _hostAllowsFiles;
  bool _peerClipboard = false;
  bool _peerFiles = false;
  FileTransferDirection _fileDirection = FileTransferDirection.bidirectional;
  int _peerMaxFileBytes = 0;
  int _peerMaxClipBytes = 0;
  static const _htmlCapability = 1;
  static const _clipboardFileAckCapability = 16;
  static const _standardSackCapability = 8;
  static const _demandClipboardCapability = 32;
  static const _nativeDemandClipboardCapability = 64;
  static const _fileControlHeader = 9;
  static const _maxFileManifest = 4 * 1024 * 1024;
  static const _clipboardFileFlag = 2;
  int get _localClipboardCapabilities =>
      _standardSackCapability |
      (Platform.isMacOS ? _htmlCapability | _clipboardFileAckCapability | _demandClipboardCapability : 0) |
      (publishClipboardFileOffer != null ? _nativeDemandClipboardCapability : 0);
  int _peerClipboardCapabilities = 0;
  int? _latestIncomingClipboard;
  bool get canSendClipboardHtml => Platform.isMacOS && (_peerClipboardCapabilities & _htmlCapability) != 0;

  bool get canSendClipboard =>
      _clipboardEnabled && (!_isHost || _peerClipboard);
  bool get canSendFile =>
      !_disposed &&
      _fileEnabled &&
      (_isHost
          ? _peerFiles &&
                _fileDirection != FileTransferDirection.controllerToHost
          : _hostAllowsFiles != false &&
                _fileDirection != FileTransferDirection.hostToController);
  bool get canAutomaticallySendFile =>
      canSendFile && (_peerClipboardCapabilities & _nativeDemandClipboardCapability) != 0;

  Future<bool> Function(int revision, Uint8List? manifest, int? expected)? publishClipboardFileOffer;

  void enableNativeClipboardFiles(Future<bool> Function(int, Uint8List?, int?) publish) {
    if (_disposed) return;
    publishClipboardFileOffer = publish;
    final config = _featureConfig;
    if (config != null) {
      config[12] = _localClipboardCapabilities;
      ByteData.sublistView(config).setUint32(1, ++_configSeq, Endian.little);
      _sendFeatureConfig(DateTime.now().millisecondsSinceEpoch, 500);
    }
  }
  final Map<int, ClipboardFileDownload> _downloads = {};
  int _nextClipboardRequest = 0;

  Future<bool> requestClipboardFiles(int revision, ClipboardFileDownload download) async {
    if (!canReceiveFile) return false;
    final request = ++_nextClipboardRequest;
    _downloads[request] = download;
    _progressCtrl.add(AuxTransferProgressEvent(isOutgoing: false, type: AuxTransferType.fileBatch,
        summaryName: '准备粘贴', transferredBytes: 0, totalBytes: download.length, completed: false));
    unawaited(_sendFileControl(3, revision, request).then((sent) {
      if (!sent) unawaited(download.abort());
    }));
    final timer = Timer(const Duration(seconds: 15), () {
      if (download.transfer == null) unawaited(download.abort());
    });
    try {
      final success = await download.result;
      if (!success && !_disposed) {
        _progressCtrl.add(AuxTransferProgressEvent(isOutgoing: false, type: AuxTransferType.fileBatch,
            summaryName: '文件粘贴', transferredBytes: 0, totalBytes: download.length, completed: false,
            failed: true, message: '无法完成文件粘贴'));
      }
      return success;
    } finally {
      timer.cancel();
      _downloads.remove(request);
    }
  }
  ({int revision, _PreparedBatch batch})? _offeredFiles;
  int _fileOfferRevision = 0;
  final Set<int> _fileRequests = {};
  ({int revision, _PreparedBatch batch})? _previousOfferedFiles;
  Timer? _previousOfferTimer;

  void _retireOfferedFiles() {
    if (_offeredFiles == null) return;
    _previousOfferedFiles = _offeredFiles;
    _previousOfferTimer?.cancel();
    _previousOfferTimer = Timer(const Duration(seconds: 15), () => _previousOfferedFiles = null);
  }
  bool get canReceiveFile =>
      _fileEnabled &&
      (_isHost
          ? _peerFiles &&
                _fileDirection != FileTransferDirection.hostToController
          : _fileDirection != FileTransferDirection.controllerToHost);
  bool _clipboardEnabled = false;
  bool _fileEnabled = false;
  int _maxFileBytes = 512 * 1024 * 1024;
  int _maxClipBytes = 16 * 1024 * 1024;
  bool _disposed = false;
  Future<bool> Function(Uint8List)? portPacketReceived;
  void Function(Uint8List)? workspaceControlReceived;
  AuxWorkspaceFile? Function(int id, int size)? openWorkspaceFile;
  bool get canReceiveWorkspaceFile => canReceiveFile;

  final Map<int, _OutgoingTransfer> _outgoing = {};
  final Map<int, _IncomingTransfer> _incoming = {};
  final Map<int, (int, int, bool)> _finished = {};
  final Map<int, (int, int, bool)> _finishedPortPackets = {};

  Future<int?> Function()? readClipboardRevision;
  Future<bool?> Function(Object, int?, bool Function())? writeClipboard;
  final _filesReceivedCtrl = StreamController<List<String>>.broadcast();
  final _desktopWallpaperCtrl = StreamController<Uint8List>.broadcast();
  final _progressCtrl = StreamController<AuxTransferProgressEvent>.broadcast();

  Stream<List<String>> get filesReceivedStream => _filesReceivedCtrl.stream;
  Stream<Uint8List> get desktopWallpaperStream => _desktopWallpaperCtrl.stream;
  Stream<AuxTransferProgressEvent> get progressStream => _progressCtrl.stream;

  void sendFeatureConfig({
    required bool sharedClipboard,
    required bool fileTransfer,
    FileTransferDirection direction = FileTransferDirection.bidirectional,
    int maxFileMb = 512,
    int maxClipMb = 16,
  }) {
    if (_disposed) return;
    _clipboardEnabled = sharedClipboard;
    _fileEnabled = fileTransfer;
    if (!_isHost) _fileDirection = direction;
    _maxFileBytes = maxFileMb.clamp(1, 8192) * 1024 * 1024;
    _maxClipBytes = maxClipMb.clamp(1, 64) * 1024 * 1024;
    _pruneTransfers();
    if (_isHost) return;
    _configSeq++;
    final bd = ByteData(13);
    bd.setUint8(0, _kindFeatureConfig);
    bd.setUint8(12, _localClipboardCapabilities);
    bd.setUint32(1, _configSeq, Endian.little);
    bd.setUint8(5, sharedClipboard ? 1 : 0);
    bd.setUint8(6, fileTransfer ? 1 : 0);
    bd.setUint8(7, direction.index);
    bd.setUint16(8, maxFileMb.clamp(1, 8192), Endian.little);
    bd.setUint16(10, maxClipMb.clamp(1, 64), Endian.little);
    _featureConfig = bd.buffer.asUint8List();
    _sendFeatureConfig(DateTime.now().millisecondsSinceEpoch, 500);
  }

  void _pruneTransfers() {
    bool allowed(AuxTransferType type, bool filesAllowed) => switch (type) {
      AuxTransferType.clipboardText ||
      AuxTransferType.clipboardImage ||
      AuxTransferType.clipboardHtml => canSendClipboard,
      AuxTransferType.fileBatch => filesAllowed,
      AuxTransferType.desktopWallpaper => true,
      AuxTransferType.fileClipboard ||
      AuxTransferType.portMapping ||
      AuxTransferType.workspaceControl ||
      AuxTransferType.workspaceData => true,
    };
    for (final transfer in _incoming.values.toList()) {
      if (!allowed(transfer.type, canReceiveFile)) {
        _abortIncoming(transfer.id, notify: true);
      }
    }
    for (final transfer in _outgoing.values.toList()) {
      if (!allowed(transfer.type, canSendFile)) {
        _closeOutgoing(transfer, false);
        _sendCancel(transfer.id);
      }
    }
  }

  void _sendFeatureConfig(int now, int interval) {
    _nextConfigSendMs = now + interval;
    _sendRaw(_featureConfig!);
  }

  Future<bool> sendClipboardText(String text, bool Function() keepSending) {
    if (text.isEmpty) return Future.value(false);
    return _sendClipboard(AuxTransferType.clipboardText, utf8.encode(text), keepSending);
  }

  Future<bool> sendClipboardBmp(Uint8List bmp, bool Function() keepSending) {
    final bytes = encodeClipboardBmp(bmp);
    return bytes == null
        ? Future.value(false)
        : _sendClipboard(AuxTransferType.clipboardImage, bytes, keepSending);
  }

  Future<bool> sendClipboardHtml(String text, String html, bool Function() keepSending) {
    if (!canSendClipboardHtml) return Future.value(false);
    final rich = utf8.encode(jsonEncode([text, html]));
    if (!_fitsClipboardLimit(rich.length)) {
      return sendClipboardText(text, keepSending);
    }
    return _sendClipboard(AuxTransferType.clipboardHtml, rich, keepSending);
  }

  Future<bool> _sendClipboard(AuxTransferType type, List<int> bytes, bool Function() keepSending) {
    if (_disposed || !canSendClipboard || !_fitsClipboardLimit(bytes.length)) {
      return Future.value(false);
    }
    final completion = Completer<bool>();
    _startOutgoing(type, Uint8List.fromList(bytes), 1, '', completion, keepSending);
    return completion.future;
  }

  bool _fitsClipboardLimit(int length) =>
      length <= _maxClipBytes && (!_isHost || length <= _peerMaxClipBytes);

  static bool _isClipboard(AuxTransferType type) =>
      type == AuxTransferType.clipboardText ||
      type == AuxTransferType.clipboardImage ||
      type == AuxTransferType.clipboardHtml;

  Future<void> sendFile(File file) => sendFiles([file.path]);

  Future<void> sendFiles(List<String> paths) async {
    final batch = await _prepareFiles(paths, () => canSendFile);
    if (batch != null && canSendFile) unawaited(_sendPreparedFiles(batch, 0));
  }

  Future<bool> offerClipboardFiles(List<String> paths, bool Function() current) async {
    if (!canAutomaticallySendFile) return false;
    final batch = await _prepareFiles(paths, current);
    if (batch == null || !current() || !canAutomaticallySendFile) return false;
    final revision = ++_fileOfferRevision;
    _retireOfferedFiles();
    _offeredFiles = (revision: revision, batch: batch);
    return _sendFileControl(1, revision, 0, batch.manifest);
  }

  void withdrawClipboardFiles() {
    if (_offeredFiles == null) return;
    _retireOfferedFiles();
    _offeredFiles = null;
    unawaited(_sendFileControl(2, ++_fileOfferRevision, 0));
  }

  Future<_PreparedBatch?> _prepareFiles(List<String> paths, bool Function() allowed) async {
    if (!allowed() || paths.isEmpty) return null;
    int limit() => _isHost && _peerMaxFileBytes < _maxFileBytes
        ? _peerMaxFileBytes
        : _maxFileBytes;
    final roots = <String>[];
    final names = <String>{};
    final entries = <Map<String, Object>>[];
    final files = <_FileSource>[];
    var total = 0;

    Future<void> add(String path, String relative, int depth) async {
      if (!allowed()) return;
      if (entries.length >= 10000 || depth > 32) {
        throw const FileSystemException('文件夹包含的项目过多');
      }
      final type = await FileSystemEntity.type(path, followLinks: false);
      if (type != FileSystemEntityType.directory &&
          type != FileSystemEntityType.file) {
        return;
      }
      if (!names.add(relative.toLowerCase())) {
        throw const FileSystemException('文件名重复');
      }
      final isDir = type == FileSystemEntityType.directory;
      final stat = isDir ? null : await File(path).stat();
      final size = stat?.size ?? 0;
      total += size;
      if (total > limit()) throw const FileSystemException('文件过大');
      entries.add({'rel': relative, 'size': size, 'dir': isDir});
      if (isDir) {
        await for (final file in Directory(path).list(followLinks: false)) {
          await add(file.path, '$relative/${_baseName(file.path)}', depth + 1);
          if (!allowed()) break;
        }
      } else {
        files.add(_FileSource(path, size, stat!.modified));
      }
    }

    for (final path in paths) {
      final name = _baseName(path);
      final before = entries.length;
      await add(path, name, 0);
      if (entries.length > before) roots.add(name);
    }
    if (!allowed() || roots.isEmpty) return null;
    final manifest = utf8.encode(
      jsonEncode({'roots': roots, 'items': entries}),
    );
    if (manifest.length > _maxFileManifest || total + 4 + manifest.length > limit()) {
      throw const FileSystemException('文件过大');
    }
    return _PreparedBatch(roots, Uint8List.fromList(manifest), files, total);
  }

  Future<bool> _sendPreparedFiles(_PreparedBatch batch, int request) {
    if (!canSendFile) return Future.value(false);
    final completion = Completer<bool>();
    _startOutgoing(AuxTransferType.fileBatch, Uint8List(0), batch.roots.length,
        batch.summary, completion, () => canSendFile, _BatchReader(batch), request);
    return completion.future;
  }

  Future<bool> _sendFileControl(int kind, int revision, int request, [Uint8List? manifest]) {
    if (_disposed) return Future.value(false);
    final packet = Uint8List(_fileControlHeader + (manifest?.length ?? 0));
    ByteData.sublistView(packet)
      ..setUint8(0, kind)
      ..setUint32(1, revision, Endian.little)
      ..setUint32(5, request, Endian.little);
    if (manifest != null) packet.setAll(_fileControlHeader, manifest);
    final done = Completer<bool>();
    _startOutgoing(AuxTransferType.fileClipboard, packet, 1, '', done);
    return done.future;
  }

  Future<bool> _handleFileControl(Uint8List packet, int? expected) async {
    if (packet.length < _fileControlHeader) return false;
    final header = ByteData.sublistView(packet);
    final kind = header.getUint8(0);
    final revision = header.getUint32(1, Endian.little);
    final request = header.getUint32(5, Endian.little);
    if (kind == 3 && request != 0 && packet.length == _fileControlHeader) {
      if (!_fileRequests.add(request)) return true;
      if (_fileRequests.length > 64) _fileRequests.remove(_fileRequests.first);
      final selection = _offeredFiles?.revision == revision ? _offeredFiles : _previousOfferedFiles;
      if (!canSendFile || selection == null || revision != selection.revision) {
        unawaited(_sendFileControl(4, revision, request));
      } else {
        unawaited(_sendPreparedFiles(selection.batch, request).then((sent) {
          if (!sent) unawaited(_sendFileControl(4, revision, request));
        }));
      }
      return true;
    }
    if (kind == 1 && request == 0 && packet.length > _fileControlHeader && canReceiveFile) {
      return await publishClipboardFileOffer?.call(
          revision, Uint8List.sublistView(packet, _fileControlHeader), expected) ?? false;
    }
    if (packet.length != _fileControlHeader) return false;
    if (kind == 2) {
      return await publishClipboardFileOffer?.call(revision, null, expected) ?? true;
    }
    if (kind == 4) {
      final download = _downloads[request];
      if (download?.transfer == null) await download?.abort();
      return true;
    }
    return false;
  }

  static String _baseName(String path) => _safeRelativePath(
    path
        .replaceAll('\\', '/')
        .split('/')
        .lastWhere((part) => part.isNotEmpty, orElse: () => ''),
  );

  Future<bool> sendPortPacket(Uint8List packet) async {
    if (_disposed || packet.length < 5 || packet.length > maxPortPacketBytes) {
      return false;
    }
    final completion = Completer<bool>();
    _startOutgoing(AuxTransferType.portMapping, packet, 1, '', completion);
    return completion.future;
  }

  Future<bool> sendWorkspaceControl(Uint8List packet) async {
    if (_disposed || packet.length < 5 || packet.length > maxPortPacketBytes) {
      return false;
    }
    final completion = Completer<bool>();
    _startOutgoing(AuxTransferType.workspaceControl, packet, 1, '', completion);
    return completion.future;
  }

  Future<bool> sendWorkspaceFile(
    RandomAccessFile source,
    int size,
    int grant,
    bool Function() keepSending,
  ) async {
    if (_disposed || !keepSending()) {
      await source.close();
      return false;
    }
    final id = _nextId;
    _nextId += 2;
    final completion = Completer<bool>();
    final tr = _OutgoingTransfer(
      id: id,
      type: AuxTransferType.workspaceData,
      payload: Uint8List(0),
      itemCount: 1,
      summaryName: '',
      totalChunks: _chunkCount(size),
      completion: completion,
      source: source,
      fileBytes: size,
      grant: grant,
      keepSending: keepSending,
    );
    _outgoing[id] = tr;
    _sendTransferStart(tr);
    tr.lastStartSendMs = DateTime.now().millisecondsSinceEpoch;
    return completion.future;
  }

  void _closeOutgoing(_OutgoingTransfer tr, bool success) {
    _outgoing.remove(tr.id);
    try {
      tr.source?.closeSync();
      tr.batchReader?.close();
    } on FileSystemException {
      // The receive-side commit determines success.
    }
    tr.completion?.complete(success);
  }

  void _abortIncoming(int id, {bool notify = false}) {
    final inc = _incoming.remove(id);
    final workspace = inc?.workspace;
    if (workspace != null) unawaited(workspace.abort());
    if (notify) _sendCancel(id);
  }

  void _sendCancel(int id) {
    final cancel = ByteData(6)
      ..setUint8(0, _kindTransferCancel)
      ..setUint32(1, id, Endian.little)
      ..setUint8(5, 4);
    _sendRaw(cancel.buffer.asUint8List());
  }

  void _startOutgoing(
    AuxTransferType type,
    Uint8List payload,
    int itemCount,
    String summary, [
    Completer<bool>? completion,
    bool Function()? keepSending,
    _BatchReader? batchReader,
    int clipboardRequest = 0,
  ]) {
    final id = _nextId;
    _nextId += 2; // Odd IDs for client/controller
    if (_isClipboard(type)) {
      for (final transfer in _outgoing.values.toList()) {
        if (_isClipboard(transfer.type)) {
          _closeOutgoing(transfer, false);
          _sendCancel(transfer.id);
        }
      }
    }
    final totalChunks = batchReader != null ? _chunkCount(batchReader.batch.length) : payload.isEmpty
        ? 1
        : ((payload.length + _chunkSize - 1) ~/ _chunkSize);
    final tr = _OutgoingTransfer(
      id: id,
      type: type,
      payload: payload,
      itemCount: itemCount,
      summaryName: summary,
      totalChunks: totalChunks,
      completion: completion,
      keepSending: keepSending,
      batchReader: batchReader,
      fileBytes: batchReader?.batch.length ?? 0,
      clipboardRequest: clipboardRequest,
    );
    _outgoing[id] = tr;
    _sendTransferStart(tr);
    tr.lastStartSendMs = DateTime.now().millisecondsSinceEpoch;

    if (type == AuxTransferType.fileBatch) {
      _progressCtrl.add(
        AuxTransferProgressEvent(
          isOutgoing: true,
          type: type,
          summaryName: summary,
          transferredBytes: 0,
          totalBytes: tr.totalBytes,
          completed: false,
        ),
      );
    }
  }

  void handleIncomingPacket(Uint8List data) {
    if (_disposed || data.isEmpty) return;
    final kind = data[0];
    switch (kind) {
      case _kindFeatureConfig:
        if (data.length >= 12) {
          final config = ByteData.sublistView(data);
          final seq = config.getUint32(1, Endian.little);
          if (_isHost && seq > _lastPeerConfigSeq) {
            _lastPeerConfigSeq = seq;
            _peerClipboard = data[5] != 0;
            _peerClipboardCapabilities = data.length > 12 ? data[12] : 0;
            final direction = FileTransferDirection.values.elementAtOrNull(
              data[7],
            );
            _peerFiles = data[6] != 0 && direction != null;
            _fileDirection = direction ?? FileTransferDirection.bidirectional;
            _peerMaxFileBytes =
                config.getUint16(8, Endian.little) * 1024 * 1024;
            _peerMaxClipBytes =
                config.getUint16(10, Endian.little) * 1024 * 1024;
            _pruneTransfers();
          }
          final ack = ByteData(7)
            ..setUint8(0, _kindFeatureConfigAck)
            ..setUint8(6, _localClipboardCapabilities)
            ..setUint32(1, seq, Endian.little)
            ..setUint8(5, !_isHost || _fileEnabled ? 1 : 0);
          _sendRaw(ack.buffer.asUint8List());
        }
        break;
      case _kindFeatureConfigAck:
        if (!_isHost &&
            data.length >= 6 &&
            ByteData.sublistView(data).getUint32(1, Endian.little) ==
                _configSeq) {
          _hostAllowsFiles = data[5] != 0;
          _peerClipboardCapabilities = data.length > 6 ? data[6] : 0;
          _nextConfigSendMs = DateTime.now().millisecondsSinceEpoch + 5000;
          _pruneTransfers();
        }
        break;
      case _kindTransferStart:
        _handleTransferStart(data);
        break;
      case _kindTransferStartAck:
        _handleTransferStartAck(data);
        break;
      case _kindTransferChunk:
        _handleTransferChunk(data);
        break;
      case _kindTransferAck:
        _handleTransferAck(data);
        break;
      case _kindTransferCancel:
        if (data.length >= 6) {
          final id = ByteData.sublistView(data).getUint32(1, Endian.little);
          final outgoing = _outgoing[id];
          if (outgoing != null) _closeOutgoing(outgoing, false);
          _abortIncoming(id);
          if (outgoing != null && outgoing.type == AuxTransferType.fileBatch) {
            _progressCtrl.add(
              AuxTransferProgressEvent(
                isOutgoing: true,
                type: outgoing.type,
                summaryName: outgoing.summaryName,
                transferredBytes: 0,
                totalBytes: outgoing.payload.length,
                completed: false,
                failed: true,
                message: '接收端未能保存文件',
              ),
            );
          }
        }
        break;
    }
  }

  void _handleTransferStart(Uint8List data) {
    if (data.length < 24) return;
    final bd = ByteData.sublistView(data);
    final id = bd.getUint32(1, Endian.little);
    final type = AuxTransferType.fromWire(data[5]);
    final totalBytes = bd.getInt64(6, Endian.little);
    final wireChunkCount = bd.getUint32(14, Endian.little);
    final itemCount = bd.getInt32(18, Endian.little);
    final summaryLen = bd.getUint16(22, Endian.little);
    if (type == null || 24 + summaryLen > data.length) {
      _sendStartAck(id, false, 4);
      return;
    }
    final previous = _finished[id] ?? _finishedPortPackets[id];
    if (previous != null) {
      _sendStartAck(id, true, 0);
      _sendTransferAck(id, previous.$1, 0, complete: true, superseded: previous.$3);
      return;
    }
    if (_incoming.containsKey(id)) {
      _sendStartAck(id, true, 0);
      return;
    }
    final limit = switch (type) {
      AuxTransferType.desktopWallpaper when !_isHost => 4 * 1024 * 1024,
      AuxTransferType.portMapping
          when portPacketReceived != null &&
              _finishedPortPackets.length < 32768 =>
        maxPortPacketBytes,
      AuxTransferType.clipboardText ||
      AuxTransferType.clipboardImage => canSendClipboard ? _maxClipBytes : 0,
      AuxTransferType.clipboardHtml =>
        Platform.isMacOS && canSendClipboard ? _maxClipBytes : 0,
      AuxTransferType.fileBatch => canReceiveFile ? _maxFileBytes : 0,
      AuxTransferType.fileClipboard => _fileControlHeader + _maxFileManifest,
      AuxTransferType.workspaceControl when workspaceControlReceived != null =>
        maxPortPacketBytes,
      AuxTransferType.workspaceData
          when openWorkspaceFile != null && canReceiveFile =>
        null,
      _ => 0,
    };
    if (limit == 0) {
      _sendStartAck(id, false, 1);
      return;
    }
    final workspaceData = type == AuxTransferType.workspaceData;
    final totalChunks = _chunkCount(totalBytes);
    final countLimit = switch (type) {
      AuxTransferType.portMapping || AuxTransferType.workspaceControl => 32,
      AuxTransferType.workspaceData => 8,
      _ => 3,
    };
    if (totalBytes < (workspaceData ? 0 : 1) ||
        (limit != null && totalBytes > limit) ||
        wireChunkCount != (totalChunks & 0xffffffff) ||
        (!workspaceData && totalChunks > 0xffffffff) ||
        _incoming.values.where((inc) => inc.type == type).length >=
            countLimit) {
      _sendStartAck(id, false, 2);
      return;
    }
    final summary = summaryLen > 0
        ? utf8.decode(data.sublist(24, 24 + summaryLen), allowMalformed: true)
        : '';
    AuxWorkspaceFile? workspace;
    if (workspaceData) {
      final offset = 24 + summaryLen;
      if (offset + 4 == data.length) {
        workspace = openWorkspaceFile?.call(
          bd.getUint32(offset, Endian.little),
          totalBytes,
        );
      }
      if (workspace == null) {
        _sendStartAck(id, false, 1);
        return;
      }
    }
    final isFile = type == AuxTransferType.fileBatch;
    final requestOffset = 24 + summaryLen;
    final flagsOffset = requestOffset + 4;
    final clipboardFiles = isFile && data.length > flagsOffset &&
        (data[flagsOffset] & _clipboardFileFlag) != 0;
    final request = isFile && data.length >= flagsOffset
        ? bd.getUint32(requestOffset, Endian.little) : 0;
    if (clipboardFiles) {
      _sendStartAck(id, false, 1);
      return;
    }
    final pending = _downloads[request];
    if (request != 0) {
      if (pending == null || pending.transfer != null || pending.length != totalBytes) {
        _sendStartAck(id, false, 1);
        return;
      }
      pending.transfer = id;
      workspace = pending;
    }
    final inc = _incoming.putIfAbsent(
      id,
      () => _IncomingTransfer(
        id: id,
        type: type,
        totalBytes: totalBytes,
        totalChunks: totalChunks,
        itemCount: itemCount,
        summaryName: summary,
        workspace: workspace,
          clipboardRevision: isFile || type == AuxTransferType.fileClipboard || _isClipboard(type)
            ? readClipboardRevision?.call() : null,
      ),
    );
    if (_isClipboard(type) && (_latestIncomingClipboard == null ||
        (id - _latestIncomingClipboard!).toSigned(32) > 0)) {
      _latestIncomingClipboard = id;
    }
    _sendStartAck(id, true, 0);
    if (totalChunks == 0) unawaited(_completeIncoming(inc));
  }

  void _handleTransferStartAck(Uint8List data) {
    if (data.length < 7) return;
    final bd = ByteData.sublistView(data);
    final id = bd.getUint32(1, Endian.little);
    final accepted = data[5] != 0;
    final tr = _outgoing[id];
    if (tr == null) return;
    tr.lastActivityMs = DateTime.now().millisecondsSinceEpoch;
    if (!accepted) {
      _closeOutgoing(tr, false);
      if (tr.type == AuxTransferType.fileBatch) {
        _progressCtrl.add(
          AuxTransferProgressEvent(
            isOutgoing: true,
            type: tr.type,
            summaryName: tr.summaryName,
            transferredBytes: 0,
            totalBytes: tr.payload.length,
            completed: false,
            failed: true,
            message: '主机拒绝接收',
          ),
        );
      }
      return;
    }
    tr.startAccepted = true;
    if (tr.streaming) _scheduleWorkspacePump();
  }

  void _handleTransferChunk(Uint8List data) {
    if (data.length < 14) return;
    final bd = ByteData.sublistView(data);
    final id = bd.getUint32(1, Endian.little);
    final wireIndex = bd.getUint32(5, Endian.little);
    final expectedCrc = bd.getUint32(9, Endian.little);
    final payload = Uint8List.sublistView(data, 13);
    if (_crc32(payload) != expectedCrc) return;

    final finished = _finished[id] ?? _finishedPortPackets[id];
    if (finished != null) {
      _sendTransferAck(id, finished.$1, 0, complete: true, superseded: finished.$3);
      return;
    }
    final inc = _incoming[id];
    if (inc == null || inc.baseSeq == inc.totalChunks) return;
    final chunkIndex = inc.workspace != null
        ? _expandChunkIndex(wireIndex, inc.baseSeq)
        : wireIndex;
    if (chunkIndex < 0 ||
        chunkIndex >= inc.totalChunks ||
        payload.length !=
            (inc.totalBytes - chunkIndex * _chunkSize).clamp(0, _chunkSize)) {
      return;
    }
    final now = DateTime.now().millisecondsSinceEpoch;
    inc.lastActivityMs = now;

    if (inc.workspace != null) {
      if (chunkIndex >= inc.baseSeq &&
          chunkIndex < inc.baseSeq + _workspaceWindowSize) {
        inc.outOfOrder.putIfAbsent(
          chunkIndex,
          () => Uint8List.fromList(payload),
        );
        if (!inc.writing) {
          inc.writing = true;
          scheduleMicrotask(() => unawaited(_writeWorkspace(inc)));
        }
      } else if (chunkIndex < inc.baseSeq) {
        inc.ackDirty = true;
      }
      return;
    }

    if (chunkIndex >= inc.baseSeq && chunkIndex < inc.baseSeq + _windowSize) {
      inc.outOfOrder.putIfAbsent(chunkIndex, () => Uint8List.fromList(payload));
      while (inc.outOfOrder.containsKey(inc.baseSeq)) {
        final next = inc.outOfOrder.remove(inc.baseSeq)!;
        inc.assembled.add(next);
        inc.baseSeq++;
        inc.receivedBytes += next.length;
      }
    }

    inc.ackDirty = true;
    inc.chunksSinceAck++;

    if (inc.baseSeq >= inc.totalChunks) {
      inc.ackDirty = false;
      unawaited(_completeIncoming(inc));
    } else if (inc.chunksSinceAck >= 6 || now - inc.lastAckSentMs >= 25) {
      _sendTransferAck(id, inc.baseSeq, _buildSackMask(inc), complete: false);
      inc.ackDirty = false;
      inc.chunksSinceAck = 0;
      inc.lastAckSentMs = now;
    }
  }

  Future<void> _writeWorkspace(_IncomingTransfer inc) async {
    try {
      while (_stillReceiving(inc) && inc.outOfOrder.containsKey(inc.baseSeq)) {
        final bytes = BytesBuilder(copy: false);
        var end = inc.baseSeq;
        while (end - inc.baseSeq < 128 && inc.outOfOrder.containsKey(end)) {
          bytes.add(inc.outOfOrder[end++]!);
        }
        final batch = bytes.takeBytes();
        await inc.workspace!.write(batch);
        if (inc.workspace is ClipboardFileDownload && inc.type == AuxTransferType.fileBatch) {
          _progressCtrl.add(AuxTransferProgressEvent(isOutgoing: false, type: inc.type,
              summaryName: inc.summaryName, transferredBytes: inc.receivedBytes + batch.length,
              totalBytes: inc.totalBytes, completed: inc.receivedBytes + batch.length >= inc.totalBytes));
        }
        if (!_stillReceiving(inc)) return;
        while (inc.baseSeq < end) {
          inc.outOfOrder.remove(inc.baseSeq++);
        }
        inc.receivedBytes += batch.length;
        if (inc.baseSeq == inc.totalChunks) {
          inc.ackDirty = false;
          await _completeIncoming(inc);
          return;
        }
        _sendTransferAck(
          inc.id,
          inc.baseSeq,
          _buildSackMask(inc),
          complete: false,
        );
        inc.ackDirty = false;
      }
    } on Exception {
      _abortIncoming(inc.id, notify: true);
    } finally {
      inc.writing = false;
    }
  }

  void _handleTransferAck(Uint8List data) {
    if (data.length < 18) return;
    final bd = ByteData.sublistView(data);
    final id = bd.getUint32(1, Endian.little);
    final wireBase = bd.getUint32(5, Endian.little);
    final sackLow = bd.getUint32(9, Endian.little);
    final sackHigh = bd.getUint32(13, Endian.little);
    final complete = (data[17] & 0x01) != 0;
    final superseded = complete && (data[17] & 0x02) != 0;

    final tr = _outgoing[id];
    if (tr == null) return;
    tr.lastActivityMs = DateTime.now().millisecondsSinceEpoch;
    tr.startAccepted = true;

    final baseSeq = tr.streaming
        ? _expandChunkIndex(wireBase, tr.baseSeq)
        : wireBase;
    if (baseSeq < 0 ||
        baseSeq > tr.totalChunks ||
        (tr.streaming &&
            (baseSeq > tr.nextSendSeq ||
                (complete && baseSeq != tr.totalChunks)))) {
      return;
    }
    if (baseSeq > tr.baseSeq) {
      for (var seq = tr.baseSeq; seq < baseSeq; seq++) {
        tr.inFlightLastSentMs.remove(seq);
        tr.acked.remove(seq);
        tr.workspaceChunks.remove(seq);
      }
      tr.baseSeq = baseSeq;
    }

    if (_usesSelectiveAck(tr.type)) {
      for (var bit = 0; bit < 32; bit++) {
        final seq = baseSeq + 1 + bit;
        if ((sackLow & (1 << bit)) != 0 && seq < tr.nextSendSeq) {
          tr.acked.add(seq);
        }
        if ((sackHigh & (1 << bit)) != 0 && seq + 32 < tr.nextSendSeq) {
          tr.acked.add(seq + 32);
        }
      }
    }

    if (complete ||
        (!_isClipboard(tr.type) &&
            tr.type != AuxTransferType.portMapping &&
            tr.type != AuxTransferType.fileClipboard &&
            tr.type != AuxTransferType.workspaceControl &&
            tr.type != AuxTransferType.workspaceData &&
            tr.baseSeq >= tr.totalChunks)) {
      _closeOutgoing(tr, true);
      if (tr.type == AuxTransferType.fileBatch && !superseded) {
        _progressCtrl.add(
          AuxTransferProgressEvent(
            isOutgoing: true,
            type: tr.type,
            summaryName: tr.summaryName,
            transferredBytes: tr.payload.length,
            totalBytes: tr.payload.length,
            completed: true,
          ),
        );
      }
    } else if (tr.streaming) {
      _scheduleWorkspacePump();
    } else if (tr.type == AuxTransferType.fileBatch) {
      _progressCtrl.add(
        AuxTransferProgressEvent(
          isOutgoing: true,
          type: tr.type,
          summaryName: tr.summaryName,
          transferredBytes: (tr.baseSeq * _chunkSize).clamp(
            0,
            tr.payload.length,
          ),
          totalBytes: tr.payload.length,
          completed: false,
        ),
      );
    }
  }

  Future<void> _completeIncoming(_IncomingTransfer inc) async {
    final saved = await _finalizeIncoming(inc);
    if (!_stillReceiving(inc)) return;
    _incoming.remove(inc.id);
    if (!saved) {
      final workspace = inc.workspace;
      if (workspace != null) await workspace.abort();
      _sendCancel(inc.id);
      return;
    }
    final finished = inc.type == AuxTransferType.portMapping
        ? _finishedPortPackets
        : _finished;
    if (inc.type != AuxTransferType.portMapping && finished.length >= 256) {
      finished.remove(finished.keys.first);
    }
    finished[inc.id] = (inc.totalChunks, DateTime.now().millisecondsSinceEpoch, inc.superseded);
    _sendTransferAck(inc.id, inc.totalChunks, 0, complete: true, superseded: inc.superseded);
  }

  bool _stillReceiving(_IncomingTransfer inc) =>
      !_disposed && identical(_incoming[inc.id], inc);

  Future<bool> _finalizeIncoming(_IncomingTransfer inc) async {
    final workspace = inc.workspace;
    if (workspace != null) {
      try {
        if (inc.receivedBytes != inc.totalBytes) return false;
        await workspace.commit();
        return true;
      } on Exception {
        return false;
      }
    }
    final bytes = inc.assembled.takeBytes();
    if (inc.type == AuxTransferType.fileClipboard) {
      return _handleFileControl(bytes, await inc.clipboardRevision);
    } else if (inc.type == AuxTransferType.portMapping) {
      return await portPacketReceived?.call(bytes) ?? false;
    } else if (inc.type == AuxTransferType.workspaceControl) {
      final receive = workspaceControlReceived;
      if (receive == null) return false;
      receive(bytes);
      return true;
    } else if (_isClipboard(inc.type)) {
      if (_disposed || !canSendClipboard || bytes.length != inc.totalBytes) return false;
      if (inc.id != _latestIncomingClipboard) {
        inc.superseded = true;
        return true;
      }
      final Object? value;
      if (inc.type == AuxTransferType.clipboardText) {
        value = utf8.decode(bytes, allowMalformed: true);
      } else if (inc.type == AuxTransferType.clipboardImage) {
        value = decodeClipboardBmp(bytes);
      } else {
        try {
          final formats = jsonDecode(utf8.decode(bytes));
          value = switch (formats) {
            [String text, String html] => {'text': text, 'html': html},
            _ => null,
          };
        } on FormatException {
          return false;
        }
      }
      if (value == null) return false;
      try {
        final expected = await inc.clipboardRevision;
        final write = writeClipboard;
        if (write == null) return false;
        final published = await write(value, expected,
          () => _stillReceiving(inc) && inc.id == _latestIncomingClipboard);
        inc.superseded = published == null;
        return published != false;
      } on Exception {
        return false;
      }
    } else if (inc.type == AuxTransferType.desktopWallpaper) {
      if (bytes.isNotEmpty && bytes.length == inc.totalBytes) {
        _desktopWallpaperCtrl.add(bytes);
        return true;
      }
    } else if (inc.type == AuxTransferType.fileBatch && bytes.length >= 4) {
      try {
        final manifestLen = ByteData.sublistView(bytes)
            .getUint32(0, Endian.little);
        if (4 + manifestLen <= bytes.length) {
          final manifest = jsonDecode(
            utf8.decode(bytes.sublist(4, 4 + manifestLen)),
          ) as Map<String, dynamic>;
          final entries = (manifest['items'] ?? manifest['entries']) as List;
          final files = <(String, int, int, bool)>[];
          final names = <String>{};
          var offset = 4 + manifestLen;
          for (final item in entries.cast<Map<String, dynamic>>()) {
            final path = _safeRelativePath(
              (item['rel'] ?? item['relativePath']) as String,
            );
            final size = item['size'] as int;
            final isDir = (item['dir'] ?? item['isDirectory']) == true;
            if (size < 0 ||
                size > bytes.length - offset ||
                (isDir && size != 0) ||
                !names.add(path)) {
              throw const FormatException('Invalid file batch');
            }
            files.add((path, offset, offset + size, isDir));
            offset += size;
          }
          if (offset != bytes.length ||
              files.isEmpty ||
              !_stillReceiving(inc)) {
            return false;
          }
          final dir = await getApplicationDocumentsDirectory();
          if (!_stillReceiving(inc)) return false;
          final outDir = Directory('${dir.path}/OsmiumReceived');
          await outDir.create(recursive: true);
          final batchDir = await outDir.createTemp('Transfer-');
          final savedPaths = <String>{};
          try {
            for (final (path, start, end, isDir) in files) {
              if (!_stillReceiving(inc)) break;
              final output = '${batchDir.path}/$path';
              if (isDir) {
                await Directory(output).create(recursive: true);
              } else {
                final file = File(output);
                await file.parent.create(recursive: true);
                await file.create(exclusive: true);
                await file.writeAsBytes(
                  Uint8List.sublistView(bytes, start, end),
                );
              }
              savedPaths.add('${batchDir.path}/${path.split('/').first}');
            }
          } catch (_) {
            await batchDir.delete(recursive: true);
            rethrow;
          }
          if (!_stillReceiving(inc)) {
            await batchDir.delete(recursive: true);
            return false;
          }
          final roots = savedPaths.toList();
          final expected = await inc.clipboardRevision;
          final write = writeClipboard;
          bool? published = false;
          if (_stillReceiving(inc) && write != null) {
            published = await write(roots, expected,
              () => _stillReceiving(inc));
          }
          if (!_stillReceiving(inc)) {
            if (published != true) await batchDir.delete(recursive: true);
            return false;
          }
          _filesReceivedCtrl.add(roots);
          _progressCtrl.add(
            AuxTransferProgressEvent(
              isOutgoing: false,
              type: AuxTransferType.fileBatch,
              summaryName: inc.summaryName,
              transferredBytes: inc.totalBytes,
              totalBytes: inc.totalBytes,
              completed: true,
            ),
          );
          return true;
        }
      } on Exception {
        return false;
      } on TypeError {
        return false;
      }
    }
    return false;
  }

  static String _safeRelativePath(String value) {
    final path = value.replaceAll('\\', '/');
    if (path.contains(':') ||
        path.contains('\u0000') ||
        path
            .split('/')
            .any((part) => part.isEmpty || part == '.' || part == '..')) {
      throw const FormatException('Invalid transfer path');
    }
    return path;
  }

  void _pump() {
    if (_disposed) return;
    final now = DateTime.now().millisecondsSinceEpoch;
    if (_featureConfig != null && now >= _nextConfigSendMs) {
      _sendFeatureConfig(now, _hostAllowsFiles == null ? 500 : 5000);
    }
    _finished.removeWhere((_, completion) => now - completion.$2 >= 20000);
    _finishedPortPackets.removeWhere(
      (_, completion) => now - completion.$2 >= 20000,
    );
    final expiredIn = _incoming.values
        .where(
          (tr) =>
              now - tr.lastActivityMs >= 20000 ||
              tr.workspace?.allowed == false,
        )
        .toList();
    for (final tr in expiredIn) {
      _abortIncoming(tr.id, notify: tr.workspace != null);
    }

    final expiredOut = <int>[];
    var portBudget = 16;
    for (final tr in _outgoing.values) {
      if (tr.keepSending?.call() == false) {
        expiredOut.add(tr.id);
        continue;
      }
      if (!tr.startAccepted) {
        if (now - tr.createdMs >= 8000) {
          expiredOut.add(tr.id);
        } else if (now - tr.lastStartSendMs >= _startRetransmitMs) {
          tr.lastStartSendMs = now;
          _sendTransferStart(tr);
        }
        continue;
      }

      if (now - tr.lastActivityMs >= 18000) {
        expiredOut.add(tr.id);
        continue;
      }

      if (tr.streaming) continue;

      var burst = 0;
      final portMapping = tr.type == AuxTransferType.portMapping;
      final maxBurst = portMapping ? portBudget.clamp(0, 4) : _maxBurst;
      final winEnd = (tr.baseSeq + _windowSize).clamp(0, tr.totalChunks);

      for (
        var seq = tr.baseSeq;
        seq < tr.nextSendSeq && burst < maxBurst;
        seq++
      ) {
        if (tr.acked.contains(seq)) continue;
        final last = tr.inFlightLastSentMs[seq] ?? 0;
        if (now - last >= _chunkRetransmitMs) {
          tr.inFlightLastSentMs[seq] = now;
          _sendTransferChunk(tr, seq);
          burst++;
        }
      }

      while (tr.nextSendSeq < winEnd && burst < maxBurst) {
        final seq = tr.nextSendSeq++;
        tr.inFlightLastSentMs[seq] = now;
        _sendTransferChunk(tr, seq);
        burst++;
      }
      if (portMapping) portBudget -= burst;
    }
    for (final id in expiredOut) {
      final tr = _outgoing[id];
      if (tr != null) {
        _closeOutgoing(tr, false);
        if (tr.streaming) _sendCancel(id);
      }
      if (tr?.type != AuxTransferType.fileBatch) continue;
      _progressCtrl.add(
        AuxTransferProgressEvent(
          isOutgoing: true,
          type: tr!.type,
          summaryName: tr.summaryName,
          transferredBytes: 0,
          totalBytes: tr.payload.length,
          completed: false,
          failed: true,
          message: '传输超时',
        ),
      );
    }

    _scheduleWorkspacePump();

    for (final inc in _incoming.values) {
      if (inc.ackDirty && now - inc.lastAckSentMs >= 30) {
        _sendTransferAck(
          inc.id,
          inc.baseSeq,
          _buildSackMask(inc),
          complete: false,
        );
        inc.ackDirty = false;
        inc.chunksSinceAck = 0;
        inc.lastAckSentMs = now;
      }
    }
  }

  bool _workspacePumpScheduled = false;

  void _scheduleWorkspacePump() {
    if (_disposed ||
        _workspacePumpScheduled ||
        !_outgoing.values.any((tr) => tr.streaming && tr.startAccepted)) {
      return;
    }
    _workspacePumpScheduled = true;
    Timer.run(() {
      _workspacePumpScheduled = false;
      if (_disposed) return;
      final now = DateTime.now().millisecondsSinceEpoch;
      var continuePumping = false;
      for (final tr in _outgoing.values.toList()) {
        if (!tr.streaming ||
            !tr.startAccepted ||
            tr.keepSending?.call() == false)
          continue;
        try {
          continuePumping = _pumpWorkspaceFile(tr, now) || continuePumping;
        } on FileSystemException {
          _closeOutgoing(tr, false);
          _sendCancel(tr.id);
        }
      }
      if (continuePumping) _scheduleWorkspacePump();
    });
  }

  bool _pumpWorkspaceFile(_OutgoingTransfer tr, int now) {
    if (tr.totalChunks == 0) {
      if (now - tr.lastStartSendMs >= _startRetransmitMs) {
        tr.lastStartSendMs = now;
        _sendTransferStart(tr);
      }
      return false;
    }
    var sent = 0;
    final retryEnd = (tr.baseSeq + 65).clamp(0, tr.nextSendSeq);
    for (var seq = tr.baseSeq; seq < retryEnd && sent < 32; seq++) {
      if (tr.acked.contains(seq) ||
          now - tr.inFlightLastSentMs[seq]! < _chunkRetransmitMs)
        continue;
      if (!_sendTransferChunk(tr, seq)) return false;
      tr.inFlightLastSentMs[seq] = now;
      sent++;
    }
    final end = (tr.baseSeq + _workspaceWindowSize).clamp(0, tr.totalChunks);
    while (tr.nextSendSeq < end && sent < 32) {
      final seq = tr.nextSendSeq;
      tr.workspaceChunks.putIfAbsent(seq, () {
        final length = (tr.totalBytes - seq * _chunkSize).clamp(0, _chunkSize);
        final bytes = tr.batchReader?.read(length) ?? tr.source!.readSync(length);
        if (bytes.length != length)
          throw const FileSystemException('Source changed');
        return bytes;
      });
      if (!_sendTransferChunk(tr, seq)) return false;
      tr.inFlightLastSentMs[seq] = now;
      tr.nextSendSeq++;
      sent++;
    }
    return sent == 32 && tr.nextSendSeq < end;
  }

  void _sendTransferStart(_OutgoingTransfer tr) {
    final nameBytes = utf8.encode(tr.summaryName);
    final trailer = tr.grant != 0 || tr.clipboardRequest != 0 ? 4 : 0;
    final buf = Uint8List(24 + nameBytes.length + trailer);
    final bd = ByteData.sublistView(buf);
    bd.setUint8(0, _kindTransferStart);
    bd.setUint32(1, tr.id, Endian.little);
    bd.setUint8(5, tr.type.wireValue);
    bd.setInt64(6, tr.totalBytes, Endian.little);
    bd.setUint32(14, tr.totalChunks & 0xffffffff, Endian.little);
    bd.setInt32(18, tr.itemCount, Endian.little);
    bd.setUint16(22, nameBytes.length, Endian.little);
    buf.setAll(24, nameBytes);
    if (tr.grant != 0 || tr.clipboardRequest != 0) {
      bd.setUint32(24 + nameBytes.length, tr.grant | tr.clipboardRequest, Endian.little);
    }
    _sendRaw(buf);
  }

  void _sendStartAck(int id, bool accepted, int reason) {
    final bd = ByteData(7)
      ..setUint8(0, _kindTransferStartAck)
      ..setUint32(1, id, Endian.little)
      ..setUint8(5, accepted ? 1 : 0)
      ..setUint8(6, reason);
    _sendRaw(bd.buffer.asUint8List());
  }

  bool _sendTransferChunk(_OutgoingTransfer tr, int seq) {
    var slice = tr.workspaceChunks[seq];
    if (slice == null) {
      final start = seq * _chunkSize;
      final end = (start + _chunkSize).clamp(0, tr.payload.length);
      slice = Uint8List.sublistView(tr.payload, start, end);
    }
    final crc = _crc32(slice);
    final buf = Uint8List(13 + slice.length);
    final bd = ByteData.sublistView(buf);
    bd.setUint8(0, _kindTransferChunk);
    bd.setUint32(1, tr.id, Endian.little);
    bd.setUint32(5, seq & 0xffffffff, Endian.little);
    bd.setUint32(9, crc, Endian.little);
    buf.setAll(13, slice);
    return _sendRaw(buf);
  }

  bool _usesSelectiveAck(AuxTransferType type) =>
      (_peerClipboardCapabilities & _standardSackCapability) != 0 ||
      type == AuxTransferType.workspaceData || type == AuxTransferType.workspaceControl;

  int _buildSackMask(_IncomingTransfer inc) {
    if (!_usesSelectiveAck(inc.type)) return 0; // Older desktop peers disagree on bit zero.
    var mask = 0;
    for (final seq in inc.outOfOrder.keys) {
      final bit = seq - inc.baseSeq - 1;
      if (bit >= 0 && bit < 64) mask |= 1 << bit;
    }
    return mask;
  }

  void _sendTransferAck(
    int id,
    int baseSeq,
    int sackMask, {
    required bool complete,
    bool superseded = false,
  }) {
    final bd = ByteData(18)
      ..setUint8(0, _kindTransferAck)
      ..setUint32(1, id, Endian.little)
      ..setUint32(5, baseSeq & 0xffffffff, Endian.little)
      ..setUint32(9, sackMask & 0xFFFFFFFF, Endian.little)
      ..setUint32(13, (sackMask >> 32) & 0xFFFFFFFF, Endian.little)
      ..setUint8(17, complete ? (superseded ? 3 : 1) : 0);
    _sendRaw(bd.buffer.asUint8List());
  }

  static int _chunkCount(int bytes) => bytes <= 0
      ? 0
      : (bytes - 1) ~/ _chunkSize + 1;

  // Only the low 32 bits travel on the wire. The receive window is smaller
  // than half the sequence space, so its current base disambiguates rollover.
  static int _expandChunkIndex(int wireIndex, int windowBase) =>
      windowBase + (wireIndex - windowBase).toSigned(32);

  static List<int> _buildCrc32Table() {
    final table = List<int>.filled(256, 0);
    for (var i = 0; i < 256; i++) {
      var c = i;
      for (var j = 0; j < 8; j++) {
        c = (c & 1) != 0 ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
      }
      table[i] = c & 0xFFFFFFFF;
    }
    return table;
  }

  static int _crc32(Uint8List data) {
    var crc = 0xFFFFFFFF;
    for (var i = 0; i < data.length; i++) {
      crc = _crc32Table[(crc ^ data[i]) & 0xFF] ^ (crc >>> 8);
    }
    return (crc ^ 0xFFFFFFFF) & 0xFFFFFFFF;
  }

  void dispose() {
    _disposed = true;
    _pumpTimer?.cancel();
    for (final transfer in _outgoing.values.toList()) {
      _closeOutgoing(transfer, false);
    }
    for (final id in _incoming.keys.toList()) {
      _abortIncoming(id);
    }
    _finishedPortPackets.clear();
    writeClipboard = null;
    readClipboardRevision = null;
    _previousOfferTimer?.cancel();
    for (final download in _downloads.values.toList()) {
      unawaited(download.abort());
    }
    _filesReceivedCtrl.close();
    _desktopWallpaperCtrl.close();
    _progressCtrl.close();
  }
}
