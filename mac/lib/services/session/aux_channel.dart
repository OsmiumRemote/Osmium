import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:typed_data';

import 'package:osmium_clipboard/clipboard_control.dart';
import 'package:osmium_clipboard/clipboard_source.dart';
import 'package:path_provider/path_provider.dart';

import '../../core/models/osmium_settings.dart' show FileTransferDirection;
import 'pinned_clipboard_file.dart';

export 'package:osmium_clipboard/clipboard_control.dart'
    show ClipboardCopyHistory, ClipboardStamp;

enum AuxTransferType {
  fileBatch(3),
  desktopWallpaper(4),
  fileClipboard(5),
  portMapping(6),
  workspaceControl(7),
  workspaceData(8),
  clipboardRaw(10);

  const AuxTransferType(this.wireValue);
  final int wireValue;

  static AuxTransferType? fromWire(int v) => switch (v) {
    3 => AuxTransferType.fileBatch,
    4 => AuxTransferType.desktopWallpaper,
    5 => AuxTransferType.fileClipboard,
    6 => AuxTransferType.portMapping,
    7 => AuxTransferType.workspaceControl,
    8 => AuxTransferType.workspaceData,
    10 => AuxTransferType.clipboardRaw,
    _ => null,
  };
}

const _maxClipboardRange = 256 * 1024;
const _maxClipboardFileBytes = 0x7fffffffffffffff;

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
  ClipboardFileManifest._(this.entries, this.roots, this.length);

  final Map<String, (int size, bool dir)> entries;
  final List<String> roots;
  final int length;

  static ClipboardFileManifest? parse(Uint8List bytes) {
    try {
      final json = jsonDecode(utf8.decode(bytes)) as Map<String, dynamic>;
      final roots = (json['roots'] as List).cast<String>();
      final items = (json['items'] as List).cast<Map<String, dynamic>>();
      if (items.isEmpty || items.length > 10000) return null;
      final entries = <String, (int, bool)>{};
      var length = 0;
      for (final item in items) {
        final name = item['rel'] as String;
        if (name.contains('\\')) return null;
        final path = AuxTransferChannel._safeRelativePath(name);
        final size = item['size'] as int;
        final directory = item['dir'] == true;
        if (size < 0 || directory && size != 0 || entries.containsKey(path) ||
            size > _maxClipboardFileBytes - length) {
          return null;
        }
        entries[path] = (size, directory);
        length += size;
      }
      final rootSet = roots.toSet();
      if (rootSet.length != roots.length ||
          entries.keys.map((path) => path.toLowerCase()).toSet().length != entries.length) return null;
      for (final path in entries.keys) {
        final slash = path.lastIndexOf('/');
        if (slash < 0 ? !rootSet.remove(path) : entries[path.substring(0, slash)]?.$2 != true) return null;
      }
      if (rootSet.isNotEmpty) return null;
      return ClipboardFileManifest._(entries, roots, length);
    } on Object {
      return null; // Untrusted offer metadata.
    }
  }

  List<Map<String, Object>> get nativeEntries => [
    for (final entry in entries.entries)
      {'relativePath': entry.key, 'size': entry.value.$1, 'isDirectory': entry.value.$2}
  ];

  bool matches(ClipboardFileManifest other) {
    if (entries.length != other.entries.length || roots.length != other.roots.length) return false;
    for (var i = 0; i < roots.length; i++) {
      if (roots[i] != other.roots[i]) return false;
    }
    final expected = other.entries.entries.iterator;
    for (final entry in entries.entries) {
      expected.moveNext();
      if (entry.key != expected.current.key || entry.value != expected.current.value) return false;
    }
    return true;
  }
}

class ClipboardFileDownload {
  ClipboardFileDownload(this.manifest, this.directory, this._publish, {this.onProgress});

  final ClipboardFileManifest manifest;
  final Directory directory;
  final Future<bool> Function() _publish;
  final void Function(double)? onProgress;
  bool cancelledByUser = false;
  bool _cancelled = false;
  int _written = 0;

  double get progress => manifest.length == 0 ? 0 : _written / manifest.length;

  Future<bool> _receive(
    Future<Uint8List?> Function(int index, int offset, int count) read,
    bool Function() allowed,
  ) async {
    bool active() => !_cancelled && allowed();
    var index = 0;
    for (final entry in manifest.entries.entries) {
      if (!active()) return false;
      final path = '${directory.path}/${entry.key}';
      final (size, isDirectory) = entry.value;
      if (isDirectory) {
        await Directory(path).create(recursive: true);
      } else {
        final file = File(path);
        await file.parent.create(recursive: true);
        await file.create(exclusive: true);
        if (size > 0) {
          final output = await file.open(mode: FileMode.writeOnly);
          try {
            for (var offset = 0; offset < size;) {
              if (!active()) return false;
              final count = (size - offset).clamp(0, _maxClipboardRange);
              final data = await read(index, offset, count);
              if (data == null || !active()) return false;
              await output.writeFrom(data);
              offset += data.length;
              _written += data.length;
              onProgress?.call(progress);
            }
          } finally {
            await output.close();
          }
        }
      }
      index++;
    }
    return active() && await _publish();
  }
}

typedef _FileSource = ({String path, int size, DateTime modified, int entryIndex});

class _ClipboardFileOfferData {
  const _ClipboardFileOfferData(this.manifest, this.files, this.directories);

  final Uint8List manifest;
  final List<_FileSource> files;
  final List<String> directories;
}

class _ClipboardFileSelection {
  _ClipboardFileSelection(this.revision, this.batch, this.ownsClipboard);

  final int revision;
  final _ClipboardFileOfferData batch;
  final handles = <int, PinnedClipboardFile>{};
  final Future<bool> Function() ownsClipboard;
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
  final workspaceChunks = <int, Uint8List>{};
  bool get streaming => source != null;
  int get totalBytes => source == null ? payload.length : fileBytes;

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
    Future<Uint8List>? clipboardSource,
  }) : _isHost = isHost,
       _nextId = isHost ? 2 : 1,
       _startRetransmitMs = reliableUnderlyingTransport ? 600 : 200,
       _chunkRetransmitMs = reliableUnderlyingTransport ? 600 : 140,
       _maxBurst = reliableUnderlyingTransport ? 20 : 10 {
    _sendRaw = sendRaw;
    unawaited(_loadClipboardIdentity(
      clipboardSource ?? clipboardSourceUuid(getApplicationSupportDirectory),
    ));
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
  bool _clipboardFileDirectionValid = true;
  int _peerMaxFileBytes = 0;
  static const _standardSackCapability = 8;
  static const _nativeDemandClipboardCapability = 64;
  static const _clipboardFileRangesFeature = 0x01;
  static const _rawClipboardFeature = 0x08;
  static const _clipboardFeatures = _clipboardFileRangesFeature | _rawClipboardFeature;
  static const _mebibyte = 1024 * 1024;
  static const _defaultInlineMiB = 5;
  static const _fileControlHeader = 9;
  static const _maxFileManifest = 4 * 1024 * 1024;
  static const _clipboardRangeRequest = 9;
  static const _clipboardRangeData = 10;
  static const _clipboardRangeClose = 11;
  static const _clipboardPasteIdleMs = 120000;
  static const _clipboardLeaseEntry = 0xffffffff;
  int get _localClipboardCapabilities =>
      _standardSackCapability |
      (publishClipboardFileOffer != null ? _nativeDemandClipboardCapability : 0);
  int _peerClipboardCapabilities = 0;
  int _localInlineMiB = _defaultInlineMiB;
  int _peerInlineMiB = _defaultInlineMiB;
  int _peerClipboardFeatures = 0;
  Uint8List? _localClipboardUuid;
  Uint8List? _peerClipboardUuid;
  ClipboardSourceLease? _clipboardSourceLease;
  static ClipboardStamp? _lastClipboardStamp;
  void Function(Uint8List source)? onClipboardSourceDisconnected;
  int get _localClipboardFeatures => _localClipboardUuid == null ? 0 : _clipboardFeatures;
  bool get _peerClipboardFileRanges =>
      clipboardPeerReady && (_peerClipboardFeatures & _clipboardFileRangesFeature) != 0;
  bool get peerSupportsRawClipboard => _localClipboardUuid != null &&
      _peerClipboardUuid != null && (_peerClipboardFeatures & _rawClipboardFeature) != 0;
  bool _receivedConfigAck = false;
  bool get clipboardPeerReady => !_disposed && peerSupportsRawClipboard &&
      (_isHost ? _lastPeerConfigSeq >= 0 : _receivedConfigAck);

  Future<void> _loadClipboardIdentity(Future<Uint8List> source) async {
    try {
      final uuid = await source;
      if (_disposed || !ClipboardStamp.validSource(uuid)) return;
      _localClipboardUuid = Uint8List.fromList(uuid).asUnmodifiableView();
      _refreshClipboardConfig();
    } on Exception {
      // The clipboard remains disabled when its source ID cannot be loaded.
    }
  }

  void _bindPeerClipboardIdentity(Uint8List packet, int featureOffset) {
    final uuidOffset = featureOffset + 1;
    _peerClipboardFeatures = 0;
    if (packet.length < uuidOffset + ClipboardStamp.sourceBytes ||
        (packet[featureOffset] & _rawClipboardFeature) == 0) return;
    final uuid = Uint8List.sublistView(packet, uuidOffset, uuidOffset + ClipboardStamp.sourceBytes);
    if (!ClipboardStamp.validSource(uuid)) return;
    final existing = _peerClipboardUuid;
    if (existing != null && !ClipboardStamp.sameSource(existing, uuid)) return;
    _peerClipboardUuid ??= Uint8List.fromList(uuid).asUnmodifiableView();
    _clipboardSourceLease ??= ClipboardSourceLease(_peerClipboardUuid!);
    _peerClipboardFeatures = packet[featureOffset] & _clipboardFeatures;
  }

  ClipboardStamp? clipboardStampFor(int copyId) {
    final source = _localClipboardUuid;
    if (!clipboardPeerReady || source == null) return null;
    final previous = _lastClipboardStamp;
    if (previous != null && previous.copyId == copyId && previous.matchesSource(source)) {
      return previous;
    }
    return _lastClipboardStamp = ClipboardStamp(
      DateTime.now().millisecondsSinceEpoch, source, copyId,
    );
  }

  bool acceptsClipboardStamp(ClipboardStamp stamp) =>
      clipboardPeerReady && stamp.matchesSource(_peerClipboardUuid);

  bool get canSendClipboard =>
      clipboardPeerReady && _clipboardEnabled && (!_isHost || _peerClipboard);
  bool get canSendFile =>
      !_disposed &&
      _fileEnabled &&
      (_isHost
          ? _peerFiles &&
                _fileDirection != FileTransferDirection.controllerToHost
          : _hostAllowsFiles != false &&
                _fileDirection != FileTransferDirection.hostToController);
  bool get canSendClipboardFiles =>
      !_disposed &&
      canSendClipboard &&
      _peerClipboardFileRanges &&
      (_peerClipboardCapabilities & _nativeDemandClipboardCapability) != 0 &&
      _clipboardFileDirectionValid &&
      _fileDirection != (_isHost
          ? FileTransferDirection.controllerToHost
          : FileTransferDirection.hostToController);

  bool get canReceiveClipboardFiles =>
      !_disposed &&
      canSendClipboard &&
      _peerClipboardFileRanges &&
      publishClipboardFileOffer != null &&
      _clipboardFileDirectionValid &&
      _fileDirection != (_isHost
          ? FileTransferDirection.hostToController
          : FileTransferDirection.controllerToHost);

  Future<bool> Function(int revision, Uint8List? manifest, int? expected, ClipboardStamp?)?
      publishClipboardFileOffer;

  void enableNativeClipboardFiles(
    Future<bool> Function(int, Uint8List?, int?, ClipboardStamp?) publish,
  ) {
    if (_disposed) return;
    publishClipboardFileOffer = publish;
    _refreshClipboardConfig();
  }

  void _refreshClipboardConfig() {
    if (_disposed) return;
    var config = _featureConfig;
    if (config != null) {
      final uuid = _localClipboardUuid;
      if (uuid != null && config.length == 15) {
        final previous = config;
        _featureConfig = config = Uint8List(15 + ClipboardStamp.sourceBytes)
          ..setRange(0, 15, previous)
          ..setAll(15, uuid);
      }
      config[12] = _localClipboardCapabilities;
      config[13] = _localInlineMiB;
      config[14] = _localClipboardFeatures;
      ByteData.sublistView(config).setUint32(1, ++_configSeq, Endian.little);
      _sendFeatureConfig(DateTime.now().millisecondsSinceEpoch, 500);
    } else if (_isHost && _lastPeerConfigSeq >= 0) {
      _sendFeatureConfigAck(_lastPeerConfigSeq);
    }
  }

  void _sendFeatureConfigAck(int seq) {
    final uuid = _localClipboardUuid;
    final ack = ByteData(9 + (uuid?.length ?? 0))
      ..setUint8(0, _kindFeatureConfigAck)
      ..setUint32(1, seq, Endian.little)
      ..setUint8(5, !_isHost || _fileEnabled ? 1 : 0)
      ..setUint8(6, _localClipboardCapabilities)
      ..setUint8(7, _localInlineMiB)
      ..setUint8(8, _localClipboardFeatures);
    final packet = ack.buffer.asUint8List();
    if (uuid != null) packet.setAll(9, uuid);
    _sendRaw(packet);
  }
  final _downloads = <int, ({int revision, ClipboardFileDownload download})>{};
  final _pendingClipboardRanges = <int, ({
    int revision,
    int pasteId,
    int length,
    Completer<Uint8List?> result,
  })>{};
  ClipboardFileDownload? get latestClipboardDownload => _downloads.values.lastOrNull?.download;
  int _nextClipboardRequest = 0;
  void Function(String phase, double? progress)? outgoingClipboardFileStatus;

  int _nextFileRequest() {
    _nextClipboardRequest = (_nextClipboardRequest + 1) & 0xffffffff;
    if (_nextClipboardRequest == 0) _nextClipboardRequest = 1;
    return _nextClipboardRequest;
  }

  Future<bool> requestClipboardFiles(int revision, ClipboardFileDownload download) async {
    if (!canReceiveClipboardFiles || _downloads.length >= 4) return false;
    final pasteId = _nextFileRequest();
    _downloads[pasteId] = (revision: revision, download: download);
    bool allowed() => canReceiveClipboardFiles && !download._cancelled;
    try {
      final grant = await _requestClipboardRange(revision, pasteId, _clipboardLeaseEntry, 0, 0);
      if (grant == null || grant.single != 1 || !allowed()) return false;
      return await download._receive(
        (index, offset, count) => _requestClipboardRange(revision, pasteId, index, offset, count),
        allowed,
      );
    } on FileSystemException {
      return false;
    } finally {
      _closeClipboardDownload(pasteId);
    }
  }

  Future<Uint8List?> _requestClipboardRange(
    int revision, int pasteId, int index, int offset, int count,
  ) async {
    final request = _nextFileRequest();
    final result = Completer<Uint8List?>();
    _pendingClipboardRanges[request] = (
      revision: revision, pasteId: pasteId, length: count == 0 ? 1 : count, result: result,
    );
    final payload = ByteData(20)
      ..setUint32(0, index, Endian.little)
      ..setInt64(4, offset, Endian.little)
      ..setUint32(12, count, Endian.little)
      ..setUint32(16, pasteId, Endian.little);
    unawaited(_sendFileControl(
      _clipboardRangeRequest, revision, request, payload.buffer.asUint8List(),
    ).then((sent) {
      if (!sent && !result.isCompleted) result.complete(null);
    }));
    try {
      return await result.future.timeout(const Duration(seconds: 30), onTimeout: () => null);
    } finally {
      _pendingClipboardRanges.remove(request);
    }
  }
  void cancelAllClipboardDownloads() {
    for (final paste in _downloads.values.toList()) {
      cancelClipboardFiles(paste.download);
    }
  }

  void _closeClipboardDownload(int pasteId) {
    final paste = _downloads.remove(pasteId);
    if (paste != null) {
      unawaited(_sendFileControl(_clipboardRangeClose, paste.revision, pasteId));
    }
  }

  void cancelClipboardFiles(ClipboardFileDownload download) {
    download._cancelled = true;
    for (final entry in _downloads.entries.toList()) {
      if (!identical(entry.value.download, download)) continue;
      for (final pending in _pendingClipboardRanges.values) {
        if (pending.pasteId == entry.key && !pending.result.isCompleted) {
          pending.result.complete(null);
        }
      }
      _closeClipboardDownload(entry.key);
    }
  }

  _ClipboardFileSelection? _offeredFiles;
  int _fileOfferRevision = 0;
  final _clipboardRangePastes = <int, (_ClipboardFileSelection, int)>{};
  final _closedClipboardRangePastes = <(int, int)>{};
  int _clipboardRangeResponses = 0;

  _ClipboardFileSelection? _findClipboardFiles(int revision) =>
      _offeredFiles?.revision == revision ? _offeredFiles : null;

  Future<bool> _canStartClipboardPaste(_ClipboardFileSelection selection) async =>
      identical(_offeredFiles, selection) &&
      await selection.ownsClipboard() &&
      canSendClipboardFiles &&
      identical(_offeredFiles, selection);

  void _expireClipboardRanges(int now) {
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
  Future<bool?> Function(Object, int?, bool Function(), {Uint8List? stamp})?
      writeClipboard;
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
    int clipboardInlineLimitBytes = _defaultInlineMiB * _mebibyte,
  }) {
    if (_disposed) return;
    _clipboardEnabled = sharedClipboard;
    _fileEnabled = fileTransfer;
    if (!_isHost) _fileDirection = direction;
    _maxFileBytes = maxFileMb.clamp(1, 8192) * 1024 * 1024;
    final inlineLimit = (clipboardInlineLimitBytes ~/ _mebibyte).clamp(0, 64);
    final limitChanged = inlineLimit != _localInlineMiB;
    _localInlineMiB = inlineLimit;
    _pruneTransfers();
    if (_isHost) {
      if (limitChanged) _refreshClipboardConfig();
      return;
    }
    _configSeq++;
    final uuid = _localClipboardUuid;
    final bd = ByteData(15 + (uuid?.length ?? 0));
    bd.setUint8(0, _kindFeatureConfig);
    bd.setUint8(12, _localClipboardCapabilities);
    bd.setUint8(13, _localInlineMiB);
    bd.setUint8(14, _localClipboardFeatures);
    bd.setUint32(1, _configSeq, Endian.little);
    bd.setUint8(5, sharedClipboard ? 1 : 0);
    bd.setUint8(6, fileTransfer ? 1 : 0);
    bd.setUint8(7, direction.index);
    bd.setUint16(8, maxFileMb.clamp(1, 8192), Endian.little);
    bd.setUint16(10, _localInlineMiB, Endian.little);
    final packet = bd.buffer.asUint8List();
    if (uuid != null) packet.setAll(15, uuid);
    _featureConfig = packet;
    _sendFeatureConfig(DateTime.now().millisecondsSinceEpoch, 500);
  }

  void _pruneTransfers() {
    if (!canReceiveClipboardFiles) cancelAllClipboardDownloads();
    if (!canSendClipboardFiles) {
      withdrawClipboardFiles();
      for (final paste in _clipboardRangePastes.values) {
        paste.$1.release();
      }
      _clipboardRangePastes.clear();
    }
    if (!canSendClipboard) withdrawClipboardContent();
    bool allowed(AuxTransferType type, bool filesAllowed) => switch (type) {
      AuxTransferType.clipboardRaw => canSendClipboard,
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

  Future<bool> sendClipboardSnapshot(
    Map<Object?, Object?> snapshot, ClipboardStamp stamp, bool Function() current, {
    Future<bool> Function()? ownsClipboard,
  }) {
    final limit = clipboardInlineLimit;
    return _clipboard.copyRaw(
      snapshot, stamp: stamp, inlineLimit: limit,
      current: () => current() && clipboardInlineLimit == limit,
      ownsClipboard: ownsClipboard,
    );
  }

  int get clipboardInlineLimit =>
      (_localInlineMiB < _peerInlineMiB ? _localInlineMiB : _peerInlineMiB) * _mebibyte;

  ClipboardReceiver get _receiver => _clipboard.received;
  late final _clipboard = ClipboardExchange(
    enabled: () => !_disposed && canSendClipboard,
    body: _sendContentBody,
    status: _contentStatus,
  );
  String? _outgoingClipboardPhase;
  void Function(bool outgoing, String phase)? clipboardContentChanged;

  void pauseClipboardContent() {
    if (_outgoingClipboardPhase == 'paused') return;
    withdrawClipboardContent();
    _contentStatus(true, 'paused', 'raw', -1);
  }

  void _contentStatus(bool outgoing, String phase, String type, int size) {
    if (outgoing) _outgoingClipboardPhase = phase;
    clipboardContentChanged?.call(outgoing, phase);
  }

  void withdrawClipboardContent() => _clipboard.clear();

  Future<ClipboardReceipt> _sendContentBody(Uint8List bytes, bool Function() allowed) async {
    final completion = Completer<bool>();
    final transfer = _startOutgoing(AuxTransferType.clipboardRaw, bytes, 1, '', completion, allowed);
    final sent = await completion.future;
    return transfer.superseded ? ClipboardReceipt.cancelled : sent ? ClipboardReceipt.synced : ClipboardReceipt.failed;
  }

  static bool _isClipboard(AuxTransferType type) => type == AuxTransferType.clipboardRaw;

  Future<void> sendFile(File file) => sendFiles([file.path]);

  Future<void> sendFiles(List<String> paths) async {
    if (_disposed || !canSendFile || paths.isEmpty) return;
    int limit() => _isHost && _peerMaxFileBytes < _maxFileBytes
        ? _peerMaxFileBytes
        : _maxFileBytes;
    final roots = <String>[];
    final names = <String>{};
    final entries = <Map<String, Object>>[];
    final files = <(File, int)>[];
    var total = 0;

    Future<void> add(String path, String relative, int depth) async {
      if (_disposed || !canSendFile) return;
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
      final size = isDir ? 0 : await File(path).length();
      total += size;
      if (total > limit()) throw const FileSystemException('文件过大');
      entries.add({'rel': relative, 'size': size, 'dir': isDir});
      if (isDir) {
        await for (final file in Directory(path).list(followLinks: false)) {
          await add(file.path, '$relative/${_baseName(file.path)}', depth + 1);
          if (_disposed || !canSendFile) break;
        }
      } else {
        files.add((File(path), size));
      }
    }

    for (final path in paths) {
      final name = _baseName(path);
      final before = entries.length;
      await add(path, name, 0);
      if (entries.length > before) roots.add(name);
    }
    if (_disposed || !canSendFile || roots.isEmpty) return;
    final manifest = utf8.encode(
      jsonEncode({'roots': roots, 'items': entries}),
    );
    final header = ByteData(4)..setUint32(0, manifest.length, Endian.little);
    if (4 + manifest.length + total > limit()) {
      throw const FileSystemException('文件过大');
    }
    final builder = BytesBuilder(copy: false)
      ..add(header.buffer.asUint8List())
      ..add(manifest);
    for (final (file, length) in files) {
      if (_disposed || !canSendFile) return;
      if (await FileSystemEntity.type(file.path, followLinks: false) !=
              FileSystemEntityType.file ||
          await file.length() != length) {
        throw const FileSystemException('文件在传输前发生变化');
      }
      final bytes = await file
          .openRead(0, length)
          .fold(BytesBuilder(copy: false), (b, chunk) => b..add(chunk));
      if (bytes.length != length) throw const FileSystemException('文件在传输前发生变化');
      builder.add(bytes.takeBytes());
    }
    if (_disposed || !canSendFile || builder.length > limit()) return;
    _startOutgoing(
      AuxTransferType.fileBatch,
      builder.takeBytes(),
      roots.length,
      roots.length == 1 ? roots.single : '${roots.length} 个项目',
    );
  }

  Future<bool> offerClipboardFiles(
    List<String> paths,
    bool Function() current,
    Future<bool> Function() ownsClipboard,
    ClipboardStamp stamp,
  ) async {
    bool allowed() => current() && canSendClipboardFiles;
    if (!allowed()) return false;
    final batch = await _prepareClipboardFiles(paths, allowed);
    if (batch == null || !allowed()) return false;
    final selection = _ClipboardFileSelection(++_fileOfferRevision, batch, ownsClipboard);
    var retained = false;
    try {
      for (var index = 0; index < batch.files.length; index++) {
        if (!allowed()) return false;
        final file = batch.files[index];
        selection.handles[file.entryIndex] = PinnedClipboardFile.open(file.path, file.size, file.modified);
        if ((index + 1) % 64 == 0) await Future<void>.delayed(Duration.zero);
      }
      if (!await ownsClipboard() || !allowed()) return false;
      _offeredFiles?.release();
      _offeredFiles = selection;
      retained = true;
      final payload = Uint8List(ClipboardStamp.headerBytes + batch.manifest.length)
        ..setAll(0, stamp.encode())
        ..setAll(ClipboardStamp.headerBytes, batch.manifest);
      final sent = await _sendFileControl(1, selection.revision, 0, payload);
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

  Future<_ClipboardFileOfferData?> _prepareClipboardFiles(List<String> paths, bool Function() allowed) async {
    if (!allowed() || paths.isEmpty) return null;
    final roots = <String>[];
    final names = <String>{};
    final entries = <Map<String, Object>>[];
    final files = <_FileSource>[];
    final directories = <String>[];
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
      if (size > _maxClipboardFileBytes - total) throw const FileSystemException('文件过大');
      total += size;
      entries.add({'rel': relative, 'size': size, 'dir': isDir});
      if (isDir) {
        directories.add(path);
        await for (final file in Directory(path).list(followLinks: false)) {
          await add(file.path, '$relative/${_baseName(file.path)}', depth + 1);
          if (!allowed()) break;
        }
      } else {
        files.add((path: path, size: size, modified: stat!.modified, entryIndex: entries.length - 1));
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
    if (manifest.length > _maxFileManifest) {
      throw const FileSystemException('文件过大');
    }
    return _ClipboardFileOfferData(manifest, files, directories);
  }

  Future<bool> _sendFileControl(int kind, int revision, int request, [Uint8List? payload]) {
    if (_disposed) return Future.value(false);
    final packet = clipboardPacket(kind, revision, request, payload);
    final done = Completer<bool>();
    _startOutgoing(AuxTransferType.fileClipboard, packet, 1, '', done);
    return done.future;
  }

  Future<bool> _handleFileControl(Uint8List packet, Future<int?>? expected) async {
    if (!_peerClipboardFileRanges || packet.length < _fileControlHeader) return false;
    final header = ByteData.sublistView(packet);
    final kind = header.getUint8(0);
    final revision = header.getUint32(1, Endian.little);
    final request = header.getUint32(5, Endian.little);
    if (kind == _clipboardRangeRequest && packet.length == 29 && request != 0) {
      return _sendClipboardRange(revision, request, header);
    }
    if (kind == _clipboardRangeData && request != 0) {
      final pending = _pendingClipboardRanges[request];
      if (pending != null && pending.revision == revision && !pending.result.isCompleted) {
        final length = packet.length - _fileControlHeader;
        pending.result.complete(length == pending.length
            ? Uint8List.sublistView(packet, _fileControlHeader) : null);
      }
      return true;
    }
    if (kind == _clipboardRangeClose && request != 0 && packet.length == _fileControlHeader) {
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
    const manifestOffset = _fileControlHeader + ClipboardStamp.headerBytes;
    if (kind == 1 && request == 0 && packet.length > manifestOffset && canReceiveClipboardFiles) {
      final stamp = ClipboardStamp.decode(packet, offset: _fileControlHeader);
      if (stamp == null || !acceptsClipboardStamp(stamp)) return false;
      return await publishClipboardFileOffer?.call(
          revision, Uint8List.sublistView(packet, manifestOffset), await expected, stamp) ?? false;
    }
    if (kind == 2 && request == 0 && packet.length == _fileControlHeader) {
      return await publishClipboardFileOffer?.call(revision, null, null, null) ?? true;
    }
    return false;
  }

  bool _sendClipboardRange(int revision, int request, ByteData header) {
    if (_clipboardRangeResponses >= 8) return false;
    _clipboardRangeResponses++;
    Future<void> respond() async {
      try {
        Uint8List? bytes;
        try {
          bytes = await _readClipboardRange(revision, header);
        } on FileSystemException {
          // An empty range response tells the reader its source is unavailable.
        }
        await _sendFileControl(_clipboardRangeData, revision, request, bytes);
      } finally {
        _clipboardRangeResponses--;
      }
    }
    unawaited(respond());
    return true;
  }

  Future<Uint8List?> _readClipboardRange(int revision, ByteData header) async {
    final entry = header.getUint32(9, Endian.little);
    final offset = header.getInt64(13, Endian.little);
    final count = header.getUint32(21, Endian.little);
    final pasteId = header.getUint32(25, Endian.little);
    final opening = entry == _clipboardLeaseEntry && offset == 0 && count == 0;
    if (!canSendClipboardFiles || pasteId == 0 ||
        (!opening && (offset < 0 || count == 0 || count > _maxClipboardRange))) {
      return null;
    }

    var paste = _clipboardRangePastes[pasteId];
    final selection = paste?.$1 ?? (opening ? _findClipboardFiles(revision) : null);
    if (selection == null || selection.revision != revision) return null;
    if (paste == null) {
      final accepted = await _canStartClipboardPaste(selection);
      // A concurrent read may already have retained the source for this paste.
      paste = _clipboardRangePastes[pasteId];
      if (paste == null && (!accepted || !identical(_offeredFiles, selection) ||
          _clipboardRangePastes.length >= 16)) return null;
    }
    if (!canSendClipboardFiles || (paste != null && paste.$1 != selection) ||
        _closedClipboardRangePastes.contains((revision, pasteId))) {
      return null;
    }
    Uint8List? bytes;
    if (paste == null) {
      if (selection.batch.directories.any((path) =>
          FileSystemEntity.typeSync(path, followLinks: false) != FileSystemEntityType.directory)) {
        return null;
      }
      for (final file in selection.handles.values) {
        file.verify();
      }
      selection.retain();
      outgoingClipboardFileStatus?.call('transferring', 0);
    }
    if (opening) {
      bytes = Uint8List.fromList([1]);
    } else {
      bytes = selection.handles[entry]?.read(offset, count);
    }
    if (bytes == null) return null;
    _clipboardRangePastes[pasteId] = (selection, DateTime.now().millisecondsSinceEpoch + _clipboardPasteIdleMs);
    return bytes;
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
    } on FileSystemException {
      // The receive-side commit determines success.
    }
    tr.completion?.complete(success);
  }

  void _abortIncoming(int id, {bool notify = false}) {
    final inc = _incoming.remove(id);
    if (inc != null && _isClipboard(inc.type)) {
      _receiver.endTransfer(id, inc.totalBytes, 'failed');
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
  ]) {
    final id = _nextId;
    _nextId += 2; // Odd IDs for client/controller
    final totalChunks = payload.isEmpty ? 1 : _chunkCount(payload.length);
    final tr = _OutgoingTransfer(
      id: id,
      type: type,
      payload: payload,
      itemCount: itemCount,
      summaryName: summary,
      totalChunks: totalChunks,
      completion: completion,
      keepSending: keepSending,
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
            _bindPeerClipboardIdentity(data, 14);
            _peerInlineMiB = _peerClipboardFeatures != 0
                ? data[13].clamp(0, 64) : _defaultInlineMiB;
            final direction = FileTransferDirection.values.elementAtOrNull(
              data[7],
            );
            _peerFiles = data[6] != 0 && direction != null;
            _clipboardFileDirectionValid = direction != null;
            _fileDirection = direction ?? FileTransferDirection.bidirectional;
            _peerMaxFileBytes =
                config.getUint16(8, Endian.little) * 1024 * 1024;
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
          _bindPeerClipboardIdentity(data, 8);
          _peerInlineMiB = _peerClipboardFeatures != 0
              ? data[7].clamp(0, 64) : _defaultInlineMiB;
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
    final clipboard = _isClipboard(type);
    if (clipboard && (!canSendClipboard || data.length != 24 + summaryLen)) {
      _sendStartAck(id, false, 1);
      return;
    }
    final limit = switch (type) {
      AuxTransferType.desktopWallpaper when !_isHost => 4 * 1024 * 1024,
      AuxTransferType.portMapping
          when portPacketReceived != null &&
              _finishedPortPackets.length < 32768 =>
        maxPortPacketBytes,
      AuxTransferType.clipboardRaw => ClipboardExchange.rawPacketLimit(clipboardInlineLimit),
      AuxTransferType.fileBatch => canReceiveFile ? _maxFileBytes : 0,
      AuxTransferType.fileClipboard =>
        _fileControlHeader + ClipboardStamp.headerBytes + _maxFileManifest,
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
    if (clipboard && !_receiver.beginTransfer(id, totalBytes)) {
      _sendStartAck(id, false, 4);
      return;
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
        clipboardRevision: type == AuxTransferType.fileClipboard || clipboard
            ? readClipboardRevision?.call() : null,
      ),
    );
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
    if (_isClipboard(inc.type)) {
      _receiver.endTransfer(inc.id, inc.totalBytes,
          inc.superseded ? 'cancelled' : saved ? 'synced' : 'failed');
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
      return _handleFileControl(bytes, inc.clipboardRevision);
    } else if (inc.type == AuxTransferType.portMapping) {
      return await portPacketReceived?.call(bytes) ?? false;
    } else if (inc.type == AuxTransferType.workspaceControl) {
      final receive = workspaceControlReceived;
      if (receive == null) return false;
      receive(bytes);
      return true;
    } else if (_isClipboard(inc.type)) {
      final peer = _peerClipboardUuid;
      if (_disposed || !canSendClipboard || peer == null || bytes.length != inc.totalBytes) return false;
      final content = ClipboardExchange.decodeRawBody(
        bytes, inlineLimit: clipboardInlineLimit, peerSource: peer,
      );
      final write = writeClipboard;
      if (content == null || write == null) return false;
      final receipt = await _receiver.deliver(inc.id, inc.clipboardRevision,
          () => canSendClipboard && _stillReceiving(inc), (revision, current) async {
        return write({'formats': content.formats}, revision, current,
            stamp: content.stamp.encode());
      });
      inc.superseded = receipt == ClipboardReceipt.cancelled;
      return receipt != ClipboardReceipt.failed;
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
          _filesReceivedCtrl.add(savedPaths.toList());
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
    _expireClipboardRanges(now);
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
        final bytes = tr.source!.readSync(length);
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
    final buf = Uint8List(24 + nameBytes.length + (tr.grant == 0 ? 0 : 4));
    final bd = ByteData.sublistView(buf);
    bd.setUint8(0, _kindTransferStart);
    bd.setUint32(1, tr.id, Endian.little);
    bd.setUint8(5, tr.type.wireValue);
    bd.setInt64(6, tr.totalBytes, Endian.little);
    bd.setUint32(14, tr.totalChunks & 0xffffffff, Endian.little);
    bd.setInt32(18, tr.itemCount, Endian.little);
    bd.setUint16(22, nameBytes.length, Endian.little);
    buf.setAll(24, nameBytes);
    if (tr.grant != 0)
      bd.setUint32(24 + nameBytes.length, tr.grant, Endian.little);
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
    if (_disposed) return;
    _disposed = true;
    _pumpTimer?.cancel();
    clipboardContentChanged = null;
    _clipboard.clear();
    final peer = _peerClipboardUuid;
    if (peer != null && (_clipboardSourceLease?.close() ?? false)) {
      onClipboardSourceDisconnected?.call(peer);
    }
    onClipboardSourceDisconnected = null;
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
    cancelAllClipboardDownloads();
    _filesReceivedCtrl.close();
    _desktopWallpaperCtrl.close();
    _progressCtrl.close();
  }
}
