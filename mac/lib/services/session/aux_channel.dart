import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

import 'package:path_provider/path_provider.dart';

import '../../core/models/osmium_settings.dart' show FileTransferDirection;
import 'clipboard_image.dart';
import 'pinned_clipboard_file.dart';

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

Uint8List _batchHeader(Uint8List manifest) {
  final header = Uint8List(4 + manifest.length);
  ByteData.sublistView(header).setUint32(0, manifest.length, Endian.little);
  header.setAll(4, manifest);
  return header;
}

class ClipboardFileManifest {
  ClipboardFileManifest._(this.bytes, this.entries, this.roots, this.length);

  final Uint8List bytes;
  final Map<String, (int size, bool dir)> entries;
  final List<String> roots;
  final int length;

  static ClipboardFileManifest? parse(Uint8List bytes, {bool legacy = false}) {
    try {
      final json = jsonDecode(utf8.decode(bytes)) as Map<String, dynamic>;
      final roots = legacy ? <String>[] : (json['roots'] as List).cast<String>();
      final entries = <String, (int, bool)>{};
      var length = 4 + bytes.length;
      final items = json['items'] ?? (legacy ? json['entries'] : null);
      for (final value in (items as List).cast<Map<String, dynamic>>()) {
        final name = (value['rel'] ?? (legacy ? value['relativePath'] : null)) as String;
        final path = legacy ? name.replaceAll('\\', '/') : name;
        final size = value['size'] as int;
        final directory = (value['dir'] ?? (legacy ? value['isDirectory'] : null)) == true;
        if (size < 0 || directory && size != 0 || entries.containsKey(path) ||
            path.contains('\0') || path.contains(':') || path.contains('\\') ||
            path.split('/').any((p) => p.isEmpty || p == '.' || p == '..')) return null;
        entries[path] = (size, directory);
        length += size;
        if (length < 0 || length > 8192 * 1024 * 1024) return null;
      }
      if (entries.isEmpty) return null;
      if (legacy) {
        roots.addAll(entries.keys.map((path) => path.split('/').first).toSet());
        return ClipboardFileManifest._(bytes, entries, roots, length);
      }
      final rootSet = roots.toSet();
      if (rootSet.length != roots.length || entries.length > 10000 ||
          entries.keys.map((p) => p.toLowerCase()).toSet().length != entries.length) return null;
      for (final path in entries.keys) {
        final slash = path.lastIndexOf('/');
        if (slash < 0 ? !rootSet.remove(path) : entries[path.substring(0, slash)]?.$2 != true) return null;
      }
      if (rootSet.isNotEmpty) return null;
      return ClipboardFileManifest._(bytes, entries, roots, length);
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
  ClipboardFileDownload(this.manifest, this.directory, this._publish, {this.onProgress}) {
    _items = [
      for (final entry in manifest.entries.entries)
        if (!entry.value.$2 && entry.value.$1 > 0) (entry.key, entry.value.$1),
    ];
    _header = _batchHeader(manifest.bytes);
  }

  final ClipboardFileManifest manifest;
  final Directory directory;
  final Future<bool> Function() _publish;
  final void Function(double)? onProgress;
  final _finished = Completer<bool>();
  late final List<(String, int)> _items;
  late final Uint8List _header;
  int? transfer;
  bool _cancelled = false;
  Future<void>? _io;
  int _headerOffset = 0;
  int _fileIndex = 0;
  int _remaining = 0;
  int _written = 0;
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
    _written += bytes.length;
    onProgress?.call(_written / length);
  }

  @override
  Future<void> commit() => _io = _commit();

  Future<void> _commit() async {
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
    if (!await _publish()) {
      throw const FileSystemException('Could not publish received files');
    }
    if (!_finished.isCompleted) _finished.complete(true);
  }

  @override
  Future<void> abort() async {
    if (_finished.isCompleted || _cancelled) return;
    _cancelled = true;
    try { await _io; } on Exception { }
    if (_finished.isCompleted) return;
    try {
      await _file?.close();
    } on FileSystemException {
      // The transfer has already failed.
    } finally {
      _finished.complete(false);
    }
  }
}

class _FileSource {
  const _FileSource(this.path, this.size, this.modified, this.entryIndex);
  final String path;
  final int size;
  final DateTime modified;
  final int entryIndex;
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

class _ClipboardFileSelection {
  _ClipboardFileSelection(this.revision, this.batch, this.handles, this.ownsClipboard)
      : sizes = {for (final file in batch.files) file.entryIndex: file.size};

  final int revision;
  final _PreparedBatch batch;
  final Map<int, PinnedClipboardFile> handles;
  final Future<bool> Function() ownsClipboard;
  final Map<int, int> sizes;
  int _references = 1;

  void retain() => _references++;

  void release() {
    if (--_references != 0) return;
    for (final handle in handles.values) {
      handle.close();
    }
    handles.clear();
  }
}

class _BatchReader {
  _BatchReader(this.batch, [this.handles]) : prefix = _batchHeader(batch.manifest);

  final _PreparedBatch batch;
  final Map<int, PinnedClipboardFile>? handles;
  final Uint8List prefix;
  int prefixOffset = 0;
  int fileIndex = 0;
  int remaining = 0;
  RandomAccessFile? input;
  PinnedClipboardFile? pinned;
  Uint8List? pinnedBuffer;
  int pinnedBufferOffset = 0;

  Uint8List read(int size) {
    if (prefixOffset == 0 && handles != null) {
      for (final file in batch.files) {
        if (file.size == 0) handles![file.entryIndex]!.verify();
      }
    }
    final bytes = Uint8List(size);
    final fromPrefix = (prefix.length - prefixOffset).clamp(0, size);
    bytes.setRange(0, fromPrefix, prefix, prefixOffset);
    prefixOffset += fromPrefix;
    var offset = fromPrefix;
    while (offset < size) {
      if (input == null && pinned == null) {
        while (fileIndex < batch.files.length && batch.files[fileIndex].size == 0) {
          fileIndex++;
        }
        if (fileIndex >= batch.files.length) throw const FileSystemException('Invalid clipboard file size');
        final file = batch.files[fileIndex];
        if (handles == null) {
          if (FileSystemEntity.typeSync(file.path, followLinks: false) != FileSystemEntityType.file ||
              File(file.path).lastModifiedSync() != file.modified) {
            throw const FileSystemException('Clipboard file changed');
          }
          input = File(file.path).openSync();
          if (input!.lengthSync() != file.size) throw const FileSystemException('Clipboard file changed');
        } else {
          pinned = handles![file.entryIndex]!;
        }
        remaining = file.size;
      }
      final count = (size - offset).clamp(0, remaining);
      if (pinned != null) {
        _readPinned(bytes, offset, count);
      } else if (input!.readIntoSync(bytes, offset, offset + count) != count) {
        throw const FileSystemException('Clipboard file was truncated');
      }
      offset += count;
      remaining -= count;
      if (remaining == 0) {
        final file = batch.files[fileIndex++];
        pinned?.verify();
        close();
        if (handles == null && File(file.path).lastModifiedSync() != file.modified) {
          throw const FileSystemException('Clipboard file changed');
        }
      }
    }
    return bytes;
  }

  void _readPinned(Uint8List target, int targetOffset, int count) {
    final fileOffset = batch.files[fileIndex].size - remaining;
    var copied = 0;
    while (copied < count) {
      if (pinnedBuffer == null || pinnedBufferOffset == pinnedBuffer!.length) {
        // Validate each bounded read with fstat without repeating it for each AUX chunk.
        pinnedBuffer = pinned!.read(fileOffset + copied, (remaining - copied).clamp(0, 64 * 1024));
        pinnedBufferOffset = 0;
      }
      final buffer = pinnedBuffer!;
      final available = (count - copied).clamp(0, buffer.length - pinnedBufferOffset);
      final start = targetOffset + copied;
      target.setRange(start, start + available, buffer, pinnedBufferOffset);
      copied += available;
      pinnedBufferOffset += available;
    }
  }

  void close() {
    input?.closeSync();
    input = null;
    pinned = null;
    pinnedBuffer = null;
  }
}

typedef _ChunkSource = ({
  int length,
  Uint8List Function(int) read,
  void Function() close,
});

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
    this.grant = 0,
    this.keepSending,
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
  final _ChunkSource? source;
  final int grant;
  final bool Function()? keepSending;
  final int clipboardRequest;
  final workspaceChunks = <int, Uint8List>{};
  bool get streaming => source != null;
  int get totalBytes => source?.length ?? payload.length;

  bool startAccepted = false;
  bool superseded = false;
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
    this.contentRequest,
  }) : lastActivityMs = DateTime.now().millisecondsSinceEpoch;

  final int id;
  final AuxTransferType type;
  final int totalBytes;
  final int totalChunks;
  final int itemCount;
  final String summaryName;
  final AuxWorkspaceFile? workspace;
  final Future<int?>? clipboardRevision;
  final _ContentRequest? contentRequest;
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

class ClipboardContentOffer {
  const ClipboardContentOffer(this.revision, this.type, this.size);

  final int revision;
  final String type;
  final int size;
}

class ClipboardContentStatus {
  const ClipboardContentStatus(this.phase, this.type, this.size);

  final String phase;
  final String type;
  final int size;
}

class _ContentRequest {
  _ContentRequest(this.id, this.offer, this.expected);

  final int id;
  final ClipboardContentOffer offer;
  final int expected;
  final result = Completer<bool>();
  int? transfer;
  Timer? startTimer;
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
  static const _demandContentCapability = 128;
  static const _mebibyte = 1024 * 1024;
  static const _maxContentBytes = 64 * _mebibyte;
  static const _defaultInlineMiB = 5;
  static const _fileControlHeader = 9;
  static const _maxFileManifest = 4 * 1024 * 1024;
  static const _clipboardRangeRequest = 9;
  static const _clipboardRangeData = 10;
  static const _clipboardRangeClose = 11;
  static const _maxClipboardRange = 256 * 1024;
  static const _clipboardPasteIdleMs = 120000;
  static const _clipboardFileFlag = 2;
  static bool get _richClipboardSupported => Platform.isMacOS || Platform.isLinux;
  int get _localClipboardCapabilities =>
      _standardSackCapability | _demandContentCapability |
      (_richClipboardSupported ? _htmlCapability : 0) |
      (Platform.isMacOS ? _clipboardFileAckCapability | _demandClipboardCapability : 0) |
      (publishClipboardFileOffer != null ? _nativeDemandClipboardCapability : 0);
  int _peerClipboardCapabilities = 0;
  int _localInlineMiB = _defaultInlineMiB;
  int _peerInlineMiB = _defaultInlineMiB;
  bool _peerClipboardFileRanges = false;
  bool _receivedConfigAck = false;
  bool get clipboardPeerReady => _isHost ? _lastPeerConfigSeq >= 0 : _receivedConfigAck;
  bool get _peerSupportsContentOffers =>
      (_peerClipboardCapabilities & _demandContentCapability) != 0;
  Duration _contentOfferLifetime = const Duration(minutes: 10);

  void configureClipboardContent(int inlineLimit, Duration lifetime) {
    _contentOfferLifetime = lifetime;
    final mib = (inlineLimit ~/ _mebibyte).clamp(0, 64);
    if (mib == _localInlineMiB) return;
    _localInlineMiB = mib;
    _refreshClipboardConfig();
  }

  int? _latestIncomingContent;
  bool get canSendClipboardHtml =>
      _richClipboardSupported && (_peerClipboardCapabilities & _htmlCapability) != 0;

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
    _refreshClipboardConfig();
  }

  void _refreshClipboardConfig() {
    if (_disposed) return;
    final config = _featureConfig;
    if (config != null) {
      config[12] = _localClipboardCapabilities;
      config[13] = _localInlineMiB;
      ByteData.sublistView(config).setUint32(1, ++_configSeq, Endian.little);
      _sendFeatureConfig(DateTime.now().millisecondsSinceEpoch, 500);
    } else if (_isHost && _lastPeerConfigSeq >= 0) {
      _sendFeatureConfigAck(_lastPeerConfigSeq);
    }
  }

  void _sendFeatureConfigAck(int seq) {
    final ack = ByteData(9)
      ..setUint8(0, _kindFeatureConfigAck)
      ..setUint32(1, seq, Endian.little)
      ..setUint8(5, !_isHost || _fileEnabled ? 1 : 0)
      ..setUint8(6, _localClipboardCapabilities)
      ..setUint8(7, _localInlineMiB)
      ..setUint8(8, 1);
    _sendRaw(ack.buffer.asUint8List());
  }
  final Map<int, ClipboardFileDownload> _downloads = {};
  int _nextClipboardRequest = 0;
  void Function(String phase, double? progress)? outgoingClipboardFileStatus;

  Future<bool> requestClipboardFiles(int revision, ClipboardFileDownload download) async {
    if (!canReceiveFile) return false;
    final request = ++_nextClipboardRequest;
    _downloads[request] = download;
    _fileProgress(false, '准备粘贴', download.length);
    unawaited(_sendFileControl(3, revision, request).then((sent) {
      if (!sent) unawaited(download.abort());
    }));
    final timer = Timer(const Duration(seconds: 15), () {
      if (download.transfer == null) unawaited(download.abort());
    });
    try {
      final success = await download.result;
      if (!success && !_disposed) {
        _fileProgress(false, '文件粘贴', download.length, error: '无法完成文件粘贴');
      }
      return success;
    } finally {
      timer.cancel();
      _downloads.remove(request);
    }
  }
  void cancelClipboardFiles(ClipboardFileDownload download) {
    final transfer = download.transfer;
    if (transfer != null) _abortIncoming(transfer, notify: true);
    unawaited(download.abort());
  }

  _ClipboardFileSelection? _offeredFiles;
  int _offeredFileExpiresMs = 0;
  int _fileOfferRevision = 0;
  final Set<int> _fileRequests = {};
  final _clipboardRangePastes = <int, (_ClipboardFileSelection, int)>{};
  final _closedClipboardRangePastes = <(int, int)>{};
  int _clipboardRangeResponses = 0;

  _ClipboardFileSelection? _findClipboardFiles(int revision) =>
      _offeredFiles?.revision == revision ? _offeredFiles : null;

  Future<bool> _canStartClipboardPaste(_ClipboardFileSelection selection) async =>
      identical(_offeredFiles, selection) &&
      await selection.ownsClipboard() &&
      canSendFile &&
      identical(_offeredFiles, selection) &&
      DateTime.now().millisecondsSinceEpoch < _offeredFileExpiresMs;

  void _expireClipboardFiles(int now) {
    final current = _offeredFiles;
    if (current != null && now >= _offeredFileExpiresMs) {
      _offeredFiles = null;
      current.release();
      outgoingClipboardFileStatus?.call('expired', null);
      unawaited(_sendFileControl(2, ++_fileOfferRevision, 0));
    }
    _clipboardRangePastes.removeWhere((_, paste) {
      if (paste.$2 > now) return false;
      paste.$1.release();
      return true;
    });
  }
  bool get canReceiveFile =>
      !_disposed &&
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

  void _fileProgress(bool outgoing, String name, int total,
      {int transferred = 0, bool completed = false, String error = ''}) {
    _progressCtrl.add(AuxTransferProgressEvent(
      isOutgoing: outgoing, type: AuxTransferType.fileBatch, summaryName: name,
      transferredBytes: transferred, totalBytes: total, completed: completed,
      failed: error.isNotEmpty, message: error,
    ));
  }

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
    final bd = ByteData(15);
    bd.setUint8(0, _kindFeatureConfig);
    bd.setUint8(12, _localClipboardCapabilities);
    bd.setUint8(13, _localInlineMiB);
    bd.setUint8(14, 1);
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
    if (!canSendClipboard) {
      withdrawClipboardContent();
      _setIncomingContentOffer(null);
      cancelContentRequest();
    }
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

  Future<bool> sendClipboardText(String text, bool Function() keepSending,
      {Future<Map<Object?, Object?>?> Function()? readSource}) {
    return _sendClipboard(AuxTransferType.clipboardText, utf8.encode(text), keepSending,
        load: _clipboardLoader(AuxTransferType.clipboardText, readSource));
  }

  Future<bool> sendClipboardBmp(Uint8List bmp, bool Function() keepSending,
      {Future<Map<Object?, Object?>?> Function()? readSource}) {
    final bytes = encodeClipboardBmp(bmp);
    return bytes == null
        ? Future.value(false)
        : _sendClipboard(AuxTransferType.clipboardImage, bytes, keepSending,
            load: _clipboardLoader(AuxTransferType.clipboardImage, readSource));
  }

  Future<bool> sendClipboardHtml(String text, String html, bool Function() keepSending,
      {Future<Map<Object?, Object?>?> Function()? readSource}) {
    if (!canSendClipboardHtml) return Future.value(false);
    final rich = utf8.encode(jsonEncode([text, html]));
    return _sendClipboard(AuxTransferType.clipboardHtml, rich, keepSending,
        load: _clipboardLoader(AuxTransferType.clipboardHtml, readSource));
  }

  Future<Uint8List?> Function()? _clipboardLoader(
    AuxTransferType type,
    Future<Map<Object?, Object?>?> Function()? readSource,
  ) {
    if (readSource == null) return null;
    return () async {
      final snapshot = await readSource();
      final text = snapshot?['text'];
      final html = snapshot?['html'];
      final bmp = snapshot?['bmp'];
      return switch (type) {
        AuxTransferType.clipboardText when text is String => utf8.encode(text),
        AuxTransferType.clipboardHtml when html is String =>
          utf8.encode(jsonEncode([text is String ? text : '', html])),
        AuxTransferType.clipboardImage when bmp is Uint8List => encodeClipboardBmp(bmp),
        _ => null,
      };
    };
  }

  int get _inlineBytes =>
      (_localInlineMiB < _peerInlineMiB ? _localInlineMiB : _peerInlineMiB) * _mebibyte;

  ClipboardContentOffer? _incomingContentOffer;
  ClipboardContentOffer? get incomingContentOffer => _incomingContentOffer;
  bool get canCancelContentRequest => _contentRequest != null;
  int? _incomingOfferRevision;
  Timer? _incomingOfferTimer;
  _ContentRequest? _contentRequest;
  int _nextContentRequest = 0;
  int? _lastPeerContentRequest;
  bool _servingContent = false;
  int _contentOfferRevision = 0;
  int _outgoingContentGeneration = 0;
  ({
    int revision, AuxTransferType type, int size, bool Function() current,
    Future<Uint8List?> Function() load,
  })? _offeredContent;
  Timer? _contentOfferTimer;
  ClipboardContentStatus? outgoingContentStatus;
  ClipboardContentStatus? incomingContentStatus;
  void Function()? clipboardContentChanged;

  void markClipboardContentUnavailable(String type, int size) {
    withdrawClipboardContent();
    _outgoingContentGeneration++;
    _contentStatus(true, 'failed', type, size);
  }

  void pauseClipboardContent() {
    if (outgoingContentStatus?.phase == 'paused') return;
    final previous = outgoingContentStatus;
    withdrawClipboardContent();
    _outgoingContentGeneration++;
    _contentStatus(true, 'paused', previous?.type ?? 'text', previous?.size ?? -1);
  }

  void _contentStatus(bool outgoing, String phase, String type, int size) {
    final status = ClipboardContentStatus(phase, type, size);
    if (outgoing) {
      outgoingContentStatus = status;
    } else {
      incomingContentStatus = status;
    }
    clipboardContentChanged?.call();
  }

  void _setIncomingContentOffer(ClipboardContentOffer? offer) {
    if (identical(offer, _incomingContentOffer)) return;
    _incomingOfferTimer?.cancel();
    _incomingContentOffer = offer;
    if (offer == null) {
      clipboardContentChanged?.call();
      return;
    }
    _incomingOfferTimer = Timer(_contentOfferLifetime, () {
      _setIncomingContentOffer(null);
      if (_contentRequest == null) {
        _contentStatus(false, 'expired', offer.type, offer.size);
      }
    });
    if (_contentRequest == null) _contentStatus(false, 'offered', offer.type, offer.size);
  }

  Future<bool> requestClipboardContent(ClipboardContentOffer offer) async {
    if (_disposed || !canSendClipboard || !identical(_incomingContentOffer, offer) ||
        _contentRequest != null) return false;
    final expected = await readClipboardRevision?.call();
    if (expected == null || _disposed || !canSendClipboard ||
        !identical(_incomingContentOffer, offer) || _contentRequest != null) return false;
    _nextContentRequest = (_nextContentRequest + 1) & 0xffffffff;
    if (_nextContentRequest == 0) _nextContentRequest++;
    final pending = _ContentRequest(_nextContentRequest, offer, expected);
    _contentRequest = pending;
    _contentStatus(false, 'transferring', offer.type, offer.size);
    pending.startTimer = Timer(const Duration(seconds: 12), () {
      if (pending.transfer == null) _completeContentRequest(pending, false);
    });
    unawaited(_sendFileControl(6, offer.revision, pending.id).then((sent) {
      if (!sent && pending.transfer == null) _completeContentRequest(pending, false);
    }));
    return pending.result.future;
  }

  void cancelContentRequest() {
    final pending = _contentRequest;
    if (pending == null) return;
    final transfer = pending.transfer;
    _completeContentRequest(pending, false, phase: 'cancelled');
    if (transfer != null) _abortIncoming(transfer, notify: true);
  }

  void _completeContentRequest(_ContentRequest pending, bool sent, {String? phase}) {
    if (!identical(_contentRequest, pending)) return;
    _contentRequest = null;
    pending.startTimer?.cancel();
    pending.result.complete(sent);
    if (sent && identical(_incomingContentOffer, pending.offer)) {
      _setIncomingContentOffer(null);
    }
    final next = _incomingContentOffer;
    if (next != null && !identical(next, pending.offer)) {
      _contentStatus(false, 'offered', next.type, next.size);
      return;
    }
    _contentStatus(false, phase ?? (sent ? 'synced' : 'failed'), pending.offer.type, pending.offer.size);
  }

  void withdrawClipboardContent({bool expired = false}) {
    final offer = _offeredContent;
    if (offer == null) return;
    _contentOfferTimer?.cancel();
    _offeredContent = null;
    if (!_disposed) unawaited(_sendFileControl(7, ++_contentOfferRevision, 0));
    if (outgoingContentStatus?.phase == 'offered') {
      _outgoingContentGeneration++;
      _contentStatus(true, expired ? 'expired' : 'cancelled', _contentType(offer.type), offer.size);
    }
  }

  static String _contentType(AuxTransferType type) => switch (type) {
    AuxTransferType.clipboardText => 'text',
    AuxTransferType.clipboardHtml => 'html',
    AuxTransferType.clipboardImage => 'image',
    _ => throw ArgumentError.value(type),
  };

  Future<bool> _sendClipboard(
    AuxTransferType type,
    List<int> bytes,
    bool Function() current, {
    Future<Uint8List?> Function()? load,
  }) async {
    if (_disposed || !canSendClipboard || !current() || bytes.isEmpty) return false;
    if (bytes.length > _maxContentBytes) {
      markClipboardContentUnavailable(_contentType(type), bytes.length);
      return false;
    }
    if (bytes.length <= _inlineBytes && (_peerSupportsContentOffers || _fitsClipboardLimit(bytes.length))) {
      withdrawClipboardContent();
      final payload = bytes is Uint8List ? bytes : Uint8List.fromList(bytes);
      return _sendContentBody(type, payload, current);
    }
    if (!_peerSupportsContentOffers || load == null) {
      markClipboardContentUnavailable(_contentType(type), bytes.length);
      return false;
    }
    withdrawClipboardContent();
    final revision = ++_contentOfferRevision;
    _outgoingContentGeneration++;
    _offeredContent = (revision: revision, type: type, size: bytes.length, current: current, load: load);
    _contentOfferTimer = Timer(_contentOfferLifetime, () => withdrawClipboardContent(expired: true));
    _contentStatus(true, 'offered', _contentType(type), bytes.length);
    final manifest = utf8.encode(jsonEncode({'type': _contentType(type), 'size': bytes.length}));
    final sent = await _sendFileControl(5, revision, 0, manifest);
    if (!sent && _offeredContent?.revision == revision) withdrawClipboardContent();
    return sent;
  }

  Future<bool> _sendContentBody(AuxTransferType type, Uint8List bytes,
      bool Function() keepSending, [int request = 0]) async {
    if (_disposed || !canSendClipboard || !keepSending()) return false;
    final completion = Completer<bool>();
    final generation = ++_outgoingContentGeneration;
    final transfer = _startOutgoing(type, bytes, 1, '', completion, keepSending, null, request);
    _contentStatus(true, 'transferring', _contentType(type), bytes.length);
    final sent = await completion.future;
    if (!_disposed && generation == _outgoingContentGeneration && keepSending()) {
      _contentStatus(true, transfer.superseded ? 'cancelled' : sent ? 'synced' : 'failed',
          _contentType(type), bytes.length);
    }
    return sent;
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

  Future<bool> offerClipboardFiles(
    List<String> paths,
    bool Function() current,
    Future<bool> Function() ownsClipboard,
  ) async {
    if (!canAutomaticallySendFile) return false;
    final batch = await _prepareFiles(paths, current);
    if (batch == null || !current() || !canAutomaticallySendFile) return false;
    final selection = _ClipboardFileSelection(++_fileOfferRevision, batch, {}, ownsClipboard);
    var retained = false;
    try {
      for (var index = 0; index < batch.files.length; index++) {
        if (!current() || !canAutomaticallySendFile) return false;
        final file = batch.files[index];
        selection.handles[file.entryIndex] = PinnedClipboardFile.open(file.path, file.size, file.modified);
        if ((index + 1) % 64 == 0) await Future<void>.delayed(Duration.zero);
      }
      if (!await ownsClipboard() || !current() || !canAutomaticallySendFile) return false;
      _offeredFiles?.release();
      _offeredFiles = selection;
      _offeredFileExpiresMs = DateTime.now().millisecondsSinceEpoch + _contentOfferLifetime.inMilliseconds;
      retained = true;
      final sent = await _sendFileControl(1, selection.revision, 0, batch.manifest);
      if (identical(_offeredFiles, selection)) {
        outgoingClipboardFileStatus?.call(sent ? 'offered' : 'failed', null);
      }
      return sent;
    } finally {
      if (!retained) selection.release();
    }
  }

  void withdrawClipboardFiles() {
    if (_offeredFiles == null) return;
    _offeredFiles!.release();
    _offeredFiles = null;
    outgoingClipboardFileStatus?.call('cancelled', null);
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
        files.add(_FileSource(path, size, stat!.modified, entries.length - 1));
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

  Future<bool> _sendPreparedFiles(_PreparedBatch batch, int request, [_ClipboardFileSelection? selection]) {
    if (!canSendFile) return Future.value(false);
    final completion = Completer<bool>();
    final reader = _BatchReader(batch, selection?.handles);
    selection?.retain();
    _startOutgoing(AuxTransferType.fileBatch, Uint8List(0), batch.roots.length,
        batch.summary, completion, () => canSendFile,
        (length: batch.length, read: reader.read, close: () {
          try {
            reader.close();
          } finally {
            selection?.release();
          }
        }), request);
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
    if (_peerClipboardFileRanges && kind == _clipboardRangeRequest && packet.length == 29 && request != 0) {
      return _sendClipboardRange(revision, request, header);
    }
    if (_peerClipboardFileRanges && kind == _clipboardRangeClose && request != 0 &&
        packet.length == _fileControlHeader) {
      _closedClipboardRangePastes.add((revision, request));
      if (_closedClipboardRangePastes.length > 128) {
        _closedClipboardRangePastes.remove(_closedClipboardRangePastes.first);
      }
      final paste = _clipboardRangePastes[request];
      if (paste != null && paste.$1.revision == revision) {
        _clipboardRangePastes.remove(request);
        paste.$1.release();
        if (identical(_offeredFiles, paste.$1)) outgoingClipboardFileStatus?.call('offered', null);
      }
      return true;
    }
    if (kind == 3 && request != 0 && packet.length == _fileControlHeader) {
      if (!_fileRequests.add(request)) return true;
      if (_fileRequests.length > 64) _fileRequests.remove(_fileRequests.first);
      final selection = _findClipboardFiles(revision);
      if (!canSendFile || selection == null || !await _canStartClipboardPaste(selection) ||
          !identical(_offeredFiles, selection)) {
        unawaited(_sendFileControl(4, revision, request));
      } else {
        outgoingClipboardFileStatus?.call('transferring', 0);
        unawaited(_sendPreparedFiles(selection.batch, request, selection).then((sent) {
          if (!sent) unawaited(_sendFileControl(4, revision, request));
          if (identical(_offeredFiles, selection)) {
            outgoingClipboardFileStatus?.call(sent ? 'synced' : 'failed', sent ? 1 : null);
          }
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

  Future<bool> _sendClipboardRange(int revision, int request, ByteData header) async {
    final entry = header.getUint32(9, Endian.little);
    final offset = header.getInt64(13, Endian.little);
    final count = header.getUint32(21, Endian.little);
    final pasteId = header.getUint32(25, Endian.little);
    if (_clipboardRangeResponses >= 8) return false;

    var paste = _clipboardRangePastes[pasteId];
    final selection = paste?.$1 ?? _findClipboardFiles(revision);
    Uint8List? bytes;
    final pasteKey = (revision, pasteId);
    if (canSendFile && pasteId != 0 && selection?.revision == revision &&
        !_closedClipboardRangePastes.contains(pasteKey) &&
        (paste != null || _clipboardRangePastes.length < 16) &&
        count > 0 && count <= _maxClipboardRange && offset >= 0) {
      final handle = selection!.handles[entry];
      final size = selection.sizes[entry];
      if (handle != null && size != null && offset <= size && count <= size - offset) {
        final accepted = paste != null || await _canStartClipboardPaste(selection);
        // Another range for this paste may have opened its lease during the clipboard read.
        paste = _clipboardRangePastes[pasteId];
        if (_clipboardRangeResponses >= 8) return false;
        if (_closedClipboardRangePastes.contains(pasteKey)) return false;
        if (paste != null && paste.$1 != selection) return false;
        if (paste == null && (!accepted || !identical(_offeredFiles, selection) ||
            _clipboardRangePastes.length >= 16)) {
          return _sendClipboardRangeResponse(revision, request);
        }
        try {
          bytes = handle.read(offset, count);
          if (paste == null) {
            selection.retain();
            if (identical(_offeredFiles, selection)) {
              outgoingClipboardFileStatus?.call('transferring', 0);
            }
          }
          _clipboardRangePastes[pasteId] = (selection,
              DateTime.now().millisecondsSinceEpoch + _clipboardPasteIdleMs);
        } on FileSystemException {
          // The source no longer has this range.
        }
      }
    }
    return _sendClipboardRangeResponse(revision, request, bytes);
  }

  bool _sendClipboardRangeResponse(int revision, int request, [Uint8List? bytes]) {
    if (_clipboardRangeResponses >= 8) return false;
    _clipboardRangeResponses++;
    unawaited(_sendFileControl(_clipboardRangeData, revision, request, bytes).whenComplete(() {
      _clipboardRangeResponses--;
    }));
    return true;
  }

  bool _handleContentControl(Uint8List packet, int transfer) {
    if (!_peerSupportsContentOffers || !canSendClipboard ||
        packet.length < _fileControlHeader || packet.length > _fileControlHeader + 256) return false;
    final header = ByteData.sublistView(packet);
    final kind = packet[0];
    final revision = header.getUint32(1, Endian.little);
    final request = header.getUint32(5, Endian.little);
    if (revision == 0) return false;
    if (kind == 5 || kind == 7) {
      if (request != 0 || (kind == 7 && packet.length != _fileControlHeader)) return false;
      final lastRevision = _incomingOfferRevision;
      if (lastRevision != null) {
        final order = (revision - lastRevision).toSigned(32);
        if (order < 0 || (order == 0 &&
            (kind == 5 || _incomingContentOffer?.revision != revision))) return true;
      }
      final latest = _latestIncomingContent;
      if (kind == 5 && latest != null && (transfer - latest).toSigned(32) <= 0) return true;
      ClipboardContentOffer? offer;
      if (kind == 5) {
        try {
          final wire = jsonDecode(utf8.decode(Uint8List.sublistView(packet, _fileControlHeader)));
          if (wire is! Map || !const {'text', 'html', 'image'}.contains(wire['type'])) return false;
          final size = wire['size'];
          final type = wire['type'] as String;
          if (size is! int || (size != -1 && (size < 1 || size > _maxContentBytes))) return false;
          if (!_richClipboardSupported && type != 'text') return false;
          offer = ClipboardContentOffer(revision, type, size);
        } on FormatException {
          return false;
        }
      }
      _incomingOfferRevision = revision;
      if (latest == null || (transfer - latest).toSigned(32) > 0) {
        _latestIncomingContent = transfer;
      }
      final previous = _incomingContentOffer;
      _setIncomingContentOffer(offer);
      if (offer == null && previous != null && _contentRequest == null) {
        _contentStatus(false, 'expired', previous.type, previous.size);
      }
      return true;
    }
    if (request == 0 || packet.length != _fileControlHeader) return false;
    if (kind == 6) {
      final last = _lastPeerContentRequest;
      if (last != null && (request - last).toSigned(32) <= 0) return true;
      _lastPeerContentRequest = request;
      unawaited(_serveContentRequest(revision, request));
      return true;
    }
    if (kind == 8) {
      final pending = _contentRequest;
      if (pending != null && pending.id == request && pending.offer.revision == revision &&
          pending.transfer == null) {
        if (identical(_incomingContentOffer, pending.offer)) _setIncomingContentOffer(null);
        _completeContentRequest(pending, false);
      }
      return true;
    }
    return false;
  }

  Future<void> _serveContentRequest(int revision, int request) async {
    final offer = _offeredContent;
    if (!_servingContent && offer != null && offer.revision == revision && offer.current()) {
      _servingContent = true;
      Uint8List? bytes;
      try {
        try {
          bytes = await offer.load();
        } on Exception {
          // A platform clipboard read can fail while another application owns it.
        }
        if (_offeredContent?.revision == offer.revision && offer.current()) {
          if (bytes != null && bytes.length == offer.size) {
            if (await _sendContentBody(offer.type, bytes, () => canSendClipboard, request)) return;
          } else {
            withdrawClipboardContent(expired: true);
          }
        }
      } finally {
        _servingContent = false;
      }
    }
    unawaited(_sendFileControl(8, revision, request));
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
    final completion = Completer<bool>();
    _startOutgoing(AuxTransferType.workspaceData, Uint8List(0), 1, '',
        completion, keepSending,
        (length: size, read: source.readSync, close: source.closeSync), 0, grant);
    return completion.future;
  }

  void _closeOutgoing(_OutgoingTransfer tr, bool success) {
    _outgoing.remove(tr.id);
    try {
      tr.source?.close();
    } on FileSystemException {
      // The receive-side commit determines success.
    }
    tr.completion?.complete(success);
  }

  void _abortIncoming(int id, {bool notify = false}) {
    final inc = _incoming.remove(id);
    final requested = inc?.contentRequest;
    if (requested != null) _completeContentRequest(requested, false);
    if (inc != null && requested == null && _isClipboard(inc.type) &&
        inc.id == _latestIncomingContent && _contentRequest == null) {
      _contentStatus(false, 'failed', _contentType(inc.type), inc.totalBytes);
    }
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

  _OutgoingTransfer _startOutgoing(
    AuxTransferType type,
    Uint8List payload,
    int itemCount,
    String summary, [
    Completer<bool>? completion,
    bool Function()? keepSending,
    _ChunkSource? source,
    int clipboardRequest = 0,
    int grant = 0,
  ]) {
    final id = _nextId;
    _nextId += 2; // Odd IDs for client/controller
    if (_isClipboard(type) && clipboardRequest == 0) {
      for (final transfer in _outgoing.values.toList()) {
        if (_isClipboard(transfer.type) && transfer.clipboardRequest == 0) {
          _closeOutgoing(transfer, false);
          _sendCancel(transfer.id);
        }
      }
    }
    final totalChunks = source != null ? _chunkCount(source.length) :
        (payload.isEmpty ? 1 : _chunkCount(payload.length));
    final tr = _OutgoingTransfer(
      id: id,
      type: type,
      payload: payload,
      itemCount: itemCount,
      summaryName: summary,
      totalChunks: totalChunks,
      completion: completion,
      keepSending: keepSending,
      source: source,
      grant: grant,
      clipboardRequest: clipboardRequest,
    );
    _outgoing[id] = tr;
    _sendTransferStart(tr);
    tr.lastStartSendMs = DateTime.now().millisecondsSinceEpoch;

    if (type == AuxTransferType.fileBatch) {
      _fileProgress(true, summary, tr.totalBytes);
    }
    return tr;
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
            _peerInlineMiB = data.length > 13 && _peerSupportsContentOffers
                ? data[13].clamp(0, 64) : _defaultInlineMiB;
            _peerClipboardFileRanges = data.length > 14 && (data[14] & 1) != 0;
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
          _sendFeatureConfigAck(seq);
        }
        break;
      case _kindFeatureConfigAck:
        if (!_isHost &&
            data.length >= 6 &&
            ByteData.sublistView(data).getUint32(1, Endian.little) ==
                _configSeq) {
          _hostAllowsFiles = data[5] != 0;
          _receivedConfigAck = true;
          _peerClipboardCapabilities = data.length > 6 ? data[6] : 0;
          _peerInlineMiB = data.length > 7 && _peerSupportsContentOffers
              ? data[7].clamp(0, 64) : _defaultInlineMiB;
          _peerClipboardFileRanges = data.length > 8 && (data[8] & 1) != 0;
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
            _fileProgress(true, outgoing.summaryName, outgoing.totalBytes, error: '接收端未能保存文件');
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
    final requestOffset = 24 + summaryLen;
    final clipboard = _isClipboard(type);
    _ContentRequest? contentRequest;
    if (clipboard && data.length != requestOffset) {
      final pending = _contentRequest;
      if (data.length != requestOffset + 4 || !_peerSupportsContentOffers || pending == null ||
          pending.transfer != null || bd.getUint32(requestOffset, Endian.little) != pending.id ||
          pending.offer.type != _contentType(type) ||
          (pending.offer.size > 0 && pending.offer.size != totalBytes)) {
        _sendStartAck(id, false, 4);
        return;
      }
      contentRequest = pending;
    }
    final localInlineBytes = _localInlineMiB * _mebibyte;
    final inlineReceiveLimit = !_peerSupportsContentOffers && _maxClipBytes < localInlineBytes
        ? _maxClipBytes : localInlineBytes;
    final clipboardLimit = contentRequest != null ? _maxContentBytes : inlineReceiveLimit;
    final limit = switch (type) {
      AuxTransferType.desktopWallpaper when !_isHost => 4 * 1024 * 1024,
      AuxTransferType.portMapping
          when portPacketReceived != null &&
              _finishedPortPackets.length < 32768 =>
        maxPortPacketBytes,
      AuxTransferType.clipboardText ||
      AuxTransferType.clipboardImage => canSendClipboard ? clipboardLimit : 0,
      AuxTransferType.clipboardHtml =>
        _richClipboardSupported && canSendClipboard ? clipboardLimit : 0,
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
      AuxTransferType.workspaceData || AuxTransferType.fileClipboard => 8,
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
      if (pending == null || !pending.allowed || pending.transfer != null || pending.length != totalBytes) {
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
        clipboardRevision: isFile || type == AuxTransferType.fileClipboard ||
                (clipboard && contentRequest == null) ? readClipboardRevision?.call() : null,
        contentRequest: contentRequest,
      ),
    );
    if (contentRequest != null) {
      contentRequest.transfer = id;
      contentRequest.startTimer?.cancel();
    } else if (clipboard) {
      final latest = _latestIncomingContent;
      if (latest == null || (id - latest).toSigned(32) > 0) {
        _latestIncomingContent = id;
        _setIncomingContentOffer(null);
        if (_contentRequest == null) _contentStatus(false, 'transferring', _contentType(type), totalBytes);
      }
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
        _fileProgress(true, tr.summaryName, tr.totalBytes, error: '主机拒绝接收');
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
        if (!_stillReceiving(inc)) return;
        while (inc.baseSeq < end) {
          inc.outOfOrder.remove(inc.baseSeq++);
        }
        inc.receivedBytes += batch.length;
        if (inc.type == AuxTransferType.fileBatch) {
          _fileProgress(false, inc.summaryName, inc.totalBytes, transferred: inc.receivedBytes);
        }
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
      tr.superseded = superseded;
      _closeOutgoing(tr, true);
      if (tr.type == AuxTransferType.fileBatch && !superseded) {
        _fileProgress(true, tr.summaryName, tr.totalBytes, transferred: tr.totalBytes, completed: true);
      }
    } else {
      if (tr.streaming) _scheduleWorkspacePump();
      if (tr.type == AuxTransferType.fileBatch) {
        _fileProgress(true, tr.summaryName, tr.totalBytes,
            transferred: (tr.baseSeq * _chunkSize).clamp(0, tr.totalBytes));
      }
    }
  }

  Future<void> _completeIncoming(_IncomingTransfer inc) async {
    final saved = await _finalizeIncoming(inc);
    if (!_stillReceiving(inc)) return;
    _incoming.remove(inc.id);
    final requested = inc.contentRequest;
    if (requested != null) {
      _completeContentRequest(requested, saved && !inc.superseded);
    } else if (_isClipboard(inc.type) && inc.id == _latestIncomingContent &&
        _contentRequest == null) {
      _contentStatus(false, saved && !inc.superseded ? 'synced' : 'failed',
          _contentType(inc.type), inc.totalBytes);
    }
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
    if (inc.type == AuxTransferType.fileBatch && !inc.superseded) {
      _fileProgress(false, inc.summaryName, inc.totalBytes, transferred: inc.totalBytes, completed: true);
    }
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
      if (bytes.isNotEmpty && bytes[0] >= 5 && bytes[0] <= 8) {
        return _handleContentControl(bytes, inc.id);
      }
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
      final requested = inc.contentRequest;
      bool isCurrent() => _stillReceiving(inc) && (requested != null
          ? identical(_contentRequest, requested)
          : inc.id == _latestIncomingContent);
      if (!isCurrent()) {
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
        final expected = requested?.expected ?? await inc.clipboardRevision;
        final write = writeClipboard;
        if (write == null) return false;
        final published = await write(value, expected, isCurrent);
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
    } else if (inc.type == AuxTransferType.fileBatch) {
      return _saveReceivedFiles(inc, bytes);
    }
    return false;
  }

  Future<bool> _saveReceivedFiles(_IncomingTransfer inc, Uint8List bytes) async {
    if (bytes.length < 4 || bytes.length != inc.totalBytes) return false;
    final length = ByteData.sublistView(bytes).getUint32(0, Endian.little);
    if (length > _maxFileManifest || length > bytes.length - 4) return false;
    final manifest = ClipboardFileManifest.parse(Uint8List.sublistView(bytes, 4, length + 4), legacy: true);
    if (manifest == null || manifest.length != bytes.length || !_stillReceiving(inc)) return false;

    Directory? staging;
    ClipboardFileDownload? download;
    var retained = false;
    try {
      final documents = await getApplicationDocumentsDirectory();
      if (!_stillReceiving(inc)) return false;
      final target = await Directory('${documents.path}/OsmiumReceived').create(recursive: true);
      final directory = staging = await target.createTemp('Transfer-');
      download = ClipboardFileDownload(manifest, directory, () async {
        final roots = manifest.roots.map((root) => '${directory.path}/$root').toList();
        final expected = await inc.clipboardRevision;
        if (!_stillReceiving(inc)) return false;
        final published = await writeClipboard?.call(roots, expected, () => _stillReceiving(inc));
        final current = _stillReceiving(inc);
        retained = published == true || current;
        if (current) _filesReceivedCtrl.add(roots);
        return retained;
      });
      await download.write(bytes);
      await download.commit();
      return _stillReceiving(inc);
    } on Exception {
      await download?.abort();
      return false;
    } finally {
      if (!retained && staging != null) {
        try { await staging.delete(recursive: true); } on FileSystemException { }
      }
    }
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
    _expireClipboardFiles(now);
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
      _fileProgress(true, tr!.summaryName, tr.totalBytes, error: '传输超时');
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
        final bytes = tr.source!.read(length);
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
    clipboardContentChanged = null;
    withdrawClipboardContent();
    _setIncomingContentOffer(null);
    cancelContentRequest();
    for (final transfer in _outgoing.values.toList()) {
      _closeOutgoing(transfer, false);
    }
    for (final id in _incoming.keys.toList()) {
      _abortIncoming(id);
    }
    _finishedPortPackets.clear();
    writeClipboard = null;
    readClipboardRevision = null;
    publishClipboardFileOffer = null;
    outgoingClipboardFileStatus = null;
    _offeredFiles?.release();
    _offeredFiles = null;
    for (final paste in _clipboardRangePastes.values) {
      paste.$1.release();
    }
    _clipboardRangePastes.clear();
    for (final download in _downloads.values.toList()) {
      unawaited(download.abort());
    }
    _filesReceivedCtrl.close();
    _desktopWallpaperCtrl.close();
    _progressCtrl.close();
  }
}
