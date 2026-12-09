import 'dart:async';
import 'dart:developer' as developer;
import 'dart:io';
import 'dart:typed_data';

import '../engine/platform_bridge.dart';
import 'aux_channel.dart';

export 'aux_channel.dart' show ClipboardContentOffer, ClipboardContentStatus;

typedef _ClipboardFileOffer = ({
  int local,
  int remote,
  ClipboardFileManifest manifest,
});

class SessionClipboard {
  SessionClipboard({
    required this._platform,
    required this._channel,
    required this._canShare,
    required this._canWatch,
    int Function()? inlineLimit,
    Duration Function()? offerLifetime,
    void Function()? onChanged,
  }) : _inlineLimit = inlineLimit,
       _offerLifetime = offerLifetime,
       _onChanged = onChanged {
    _channel.readClipboardRevision = () => _orderedWrite(_platform.readClipboardRevision);
    _channel.writeClipboard = _writeIncoming;
    _channel.clipboardContentChanged = onChanged;
    _channel.outgoingClipboardFileStatus = (phase, progress) {
      _outgoingFileStatus = (phase: phase, progress: progress);
      _onChanged?.call();
    };
    _configureContent();
    _timer = Timer.periodic(const Duration(milliseconds: 250), (_) => _poll());
    unawaited(_enableNativeClipboardFiles());
  }

  final PlatformBridge _platform;
  final AuxTransferChannel _channel;
  final bool Function() _canShare;
  final bool Function() _canWatch;
  final int Function()? _inlineLimit;
  final Duration Function()? _offerLifetime;
  final void Function()? _onChanged;

  void _configureContent() => _channel.configureClipboardContent(
    _inlineLimit?.call() ?? 5 * 1024 * 1024,
    _offerLifetime?.call() ?? const Duration(minutes: 10),
  );

  ClipboardContentOffer? get incomingContentOffer => _channel.incomingContentOffer;
  ClipboardContentStatus? get incomingContentStatus => _channel.incomingContentStatus;
  ClipboardContentStatus? get outgoingContentStatus => _channel.outgoingContentStatus;
  bool get canCancelContentRequest => _channel.canCancelContentRequest;

  Future<bool> requestContent(ClipboardContentOffer offer) =>
      _active ? _channel.requestClipboardContent(offer) : Future.value(false);

  void cancelContentRequest() => _channel.cancelContentRequest();

  static Future<void> _writes = Future.value();

  static Future<T> _orderedWrite<T>(Future<T> Function() write) {
    final result = _writes.then((_) => write());
    _writes = result.then<void>((_) {}, onError: (Object _) {});
    return result;
  }
  static int _localOfferSerial = 0;
  int? _lastFileOfferRevision;
  _ClipboardFileOffer? _incomingOffer;
  final _nativeOffers = <int, _ClipboardFileOffer>{};
  final _activeFileDownloads = <ClipboardFileDownload, ({bool cancelled, double progress})>{};
  StreamSubscription<Map<Object?, Object?>>? _clipboardFileEvents;
  bool _hasFinderPaste = false;
  ({String phase, double? progress})? _incomingFileStatus;
  ({String phase, double? progress})? _outgoingFileStatus;

  bool get hasFileOffer => _incomingOffer != null && _canReceiveClipboardFiles;
  Object? get pendingFileOfferToken => hasFileOffer ? _incomingOffer : null;
  ({String firstName, int count})? get pendingFileOfferSummary {
    final roots = _incomingOffer?.manifest.roots;
    if (!hasFileOffer || roots == null || roots.isEmpty) return null;
    return (firstName: roots.first, count: roots.length);
  }

  ({String phase, double? progress})? get incomingFileStatus => _incomingFileStatus;
  ({String phase, double? progress})? get outgoingFileStatus => _outgoingFileStatus;
  bool get _canReceiveClipboardFiles => _active && _channel.canReceiveFile;

  void _fileStatus(String phase, [double? progress]) {
    if (_timer == null) return;
    _incomingFileStatus = (phase: phase, progress: progress);
    _onChanged?.call();
  }

  void _fileOfferChanged() {
    if (_timer == null) return;
    if (_activeFileDownloads.isEmpty) {
      _fileStatus(hasFileOffer ? 'offered' : 'expired');
    } else {
      _onChanged?.call();
    }
  }

  void _retireNativeOffer(int local) {
    Timer(const Duration(seconds: 15), () {
      if (_incomingOffer?.local != local) _nativeOffers.remove(local);
    });
  }

  Future<void> _enableNativeClipboardFiles() async {
    _hasFinderPaste = await _platform.clipboardFilePasteAvailable();
    if (_timer == null) return;
    if (_hasFinderPaste) {
      _clipboardFileEvents = _platform.clipboardFileEvents.listen(
        (event) => unawaited(_pasteRequested(event)),
      );
    }
    _channel.enableNativeClipboardFiles(_publishFileOffer);
  }

  Future<void> _withdrawNativeOffer(_ClipboardFileOffer offer) async {
    if (!_nativeOffers.containsKey(offer.local)) return;
    _retireNativeOffer(offer.local);
    await _platform.withdrawClipboardFileOffer(offer.local);
  }

  Future<bool> _publishFileOffer(int remote, Uint8List? bytes, int? expected) => _orderedWrite(() async {
    if (_timer == null) return false;
    final previous = _incomingOffer;
    final last = _lastFileOfferRevision;
    if (last != null && (remote - last).toSigned(32) <= 0) return true;
    if (bytes == null) {
      _lastFileOfferRevision = remote;
      _incomingOffer = null;
      if (previous != null) await _withdrawNativeOffer(previous);
      _fileOfferChanged();
      return true;
    }
    if (!_canReceiveClipboardFiles) return false;
    final manifest = ClipboardFileManifest.parse(bytes);
    if (manifest == null) return false;
    final local = ++_localOfferSerial;
    final offer = (local: local, remote: remote, manifest: manifest);
    if (expected != null && _hasFinderPaste) {
      _nativeOffers[local] = offer;
      final published = await _platform.publishClipboardFileOffer(local, manifest.nativeEntries, expected);
      if (published != 1) _nativeOffers.remove(local);
      if (!_canReceiveClipboardFiles) {
        await _withdrawNativeOffer(offer);
        return false;
      }
    }
    _incomingOffer = offer;
    _lastFileOfferRevision = remote;
    if (previous != null) await _withdrawNativeOffer(previous);
    _fileOfferChanged();
    return true;
  });

  Future<void> _pasteRequested(Map<Object?, Object?> event) async {
    final request = event['requestID'];
    final root = event['stagingRoot'];
    if (event['type'] != 'clipboardFilePaste' || request is! String || root is! String) return;
    final revision = event['offerRevision'];
    final offer = _nativeOffers[revision];
    if (offer == null) return; // Another session owns this native offer.
    if (!_canReceiveClipboardFiles) {
      await _platform.completeClipboardFilePaste(request, false);
      return;
    }
    if (!await _platform.claimClipboardFilePaste(request)) return;

    var ready = false;
    try {
      ready = await _downloadFiles(
        offer,
        Directory(root),
        () => _platform.completeClipboardFilePaste(request, true),
      );
    } finally {
      if (!ready) await _platform.completeClipboardFilePaste(request, false);
    }
  }

  Future<bool> pasteFilesToDirectory(String absoluteDirectory, {Object? expectedOfferToken}) async {
    final offer = _incomingOffer;
    if (offer == null || !_canReceiveClipboardFiles ||
        (expectedOfferToken != null && expectedOfferToken != offer) ||
        !absoluteDirectory.startsWith('/')) return false;
    Directory? staging;
    try {
      final target = await Directory(absoluteDirectory).resolveSymbolicLinks();
      final directory = staging = await Directory(target).createTemp('.osmium-receive-');
      if (offer != _incomingOffer) return false;
      return await _downloadFiles(
        offer,
        directory,
        () => _platform.publishStagedClipboardFiles(
          target, directory.path.split('/').last, offer.manifest.roots,
        ),
      );
    } on FileSystemException {
      _fileStatus('failed');
      return false;
    } finally {
      try {
        await staging?.delete(recursive: true);
      } on FileSystemException {
        // The staging directory may already have been removed.
      }
    }
  }

  Future<bool> _downloadFiles(
    _ClipboardFileOffer offer,
    Directory staging,
    Future<bool> Function() publish,
  ) async {
    if (!_canReceiveClipboardFiles) return false;
    late final ClipboardFileDownload download;
    download = ClipboardFileDownload(offer.manifest, staging, publish, onProgress: (progress) {
      final state = _activeFileDownloads[download];
      if (state == null || state.cancelled) return;
      _activeFileDownloads[download] = (cancelled: false, progress: progress);
      if (_activeFileDownloads.keys.lastOrNull == download) _fileStatus('transferring', progress);
    });
    _activeFileDownloads[download] = (cancelled: false, progress: 0);
    _fileStatus('transferring', 0);
    var succeeded = false;
    try {
      succeeded = await _channel.requestClipboardFiles(offer.remote, download);
      return succeeded;
    } finally {
      final latest = _activeFileDownloads.keys.lastOrNull == download;
      final cancelled = _activeFileDownloads.remove(download)?.cancelled == true;
      if (latest) {
        final remaining = _activeFileDownloads.values.lastOrNull;
        if (remaining != null) {
          _fileStatus('transferring', remaining.progress);
        } else {
          _fileStatus(succeeded ? 'synced' : cancelled ? 'cancelled' : 'failed', succeeded ? 1 : null);
        }
      }
    }
  }

  void cancelFileRequest() {
    final download = _activeFileDownloads.keys.lastOrNull;
    if (download == null) return;
    _activeFileDownloads[download] = (cancelled: true, progress: _activeFileDownloads[download]!.progress);
    _channel.cancelClipboardFiles(download);
  }

  Future<bool?> _writeIncoming(Object value, int? expected, bool Function() isCurrent) {
    if (expected == null) return Future.value(false);
    return _orderedWrite(() async {
      if (!isCurrent()) return null;
      if (!_active || !(value is List<String> ? _channel.canReceiveFile : _channel.canSendClipboard)) return false;
      return _platform.writeSessionClipboard(value, expectedRevision: expected);
    });
  }

  Timer? _timer;
  int? _revision;
  int? _observedRevision;
  bool _polling = false;
  int _generation = 0;
  int? _readRetryRevision;
  int _readAttempts = 0;
  static const _maxAttempts = 3;

  bool get _active => _timer != null && _canShare();

  Future<void> _poll() async {
    _configureContent();
    final offer = _incomingOffer;
    if (!_canReceiveClipboardFiles && offer != null) {
      _incomingOffer = null;
      unawaited(_withdrawNativeOffer(offer));
      _fileOfferChanged();
    }
    if (!_active ||
        (!_channel.canSendClipboard && !_channel.canAutomaticallySendFile)) {
      _channel.withdrawClipboardContent();
      _channel.withdrawClipboardFiles();
      _revision = null;
      _observedRevision = null;
      return;
    }
    if (!_channel.canAutomaticallySendFile || !_canWatch()) {
      _channel.withdrawClipboardFiles();
    }
    if (_polling || !_channel.clipboardPeerReady) return;
    _polling = true;
    final readGeneration = _generation;
    try {
      final watch = _canWatch();
      final snapshot = await _platform.readSessionClipboard(
        previousRevision: _revision,
        manual: watch && _revision == null,
        includeTextAndImage: watch && _channel.canSendClipboard,
        includeFiles: watch && _channel.canAutomaticallySendFile,
      );
      if (!_active || readGeneration != _generation || snapshot == null) return;
      if (snapshot['unavailable'] == true) {
        if (_channel.outgoingContentStatus?.phase != 'paused') {
          if (_channel.outgoingContentStatus?.phase == 'offered') _revision = null;
          _generation++;
          _channel.pauseClipboardContent();
          _channel.withdrawClipboardFiles();
        }
        return;
      }
      final revision = snapshot['revision'] as int?;
      if (revision == null) return;
      if (!watch || !_canWatch()) {
        if (_observedRevision == revision) return;
        _observedRevision = revision;
        _generation++;
        _channel.withdrawClipboardContent();
        _channel.withdrawClipboardFiles();
        return;
      }
      _observedRevision = revision;
      if (revision == _revision) return;
      if (snapshot['retry'] == true) {
        if (revision != _readRetryRevision) {
          _readRetryRevision = revision;
          _readAttempts = 0;
          _generation++;
          _channel.withdrawClipboardContent();
          _channel.withdrawClipboardFiles();
        }
        if (++_readAttempts >= _maxAttempts) {
          _revision = revision;
          developer.log('Clipboard sync stopped: could not read the selected format',
              name: 'osmium.clipboard');
        }
        return;
      }
      _readRetryRevision = null;
      _revision = revision;
      final generation = ++_generation;
      _channel.withdrawClipboardContent();
      _channel.withdrawClipboardFiles();
      final paths = (snapshot['paths'] as List?)?.whereType<String>().toList();
      if (paths != null && paths.isNotEmpty && _channel.canSendFile) {
        unawaited(_sendFiles(paths, generation, revision));
      } else {
        unawaited(_sendContent(snapshot, generation));
      }
    } on Exception {
      // A copied file can disappear before the transfer starts.
    } finally {
      _polling = false;
    }
  }

  Future<bool> push() async {
    if (!_active || !_channel.clipboardPeerReady || !_channel.canSendClipboard) return false;
    final generation = ++_generation;
    for (var attempt = 1; attempt <= _maxAttempts && _active; attempt++) {
      Map<Object?, Object?>? snapshot;
      try {
        snapshot = await _platform.readSessionClipboard(manual: true);
      } on Exception {
        // Native clipboard access can briefly fail during a local copy.
      }
      if (!_active || generation != _generation) return false;
      if (snapshot?['unavailable'] == true) {
        _channel.pauseClipboardContent();
        return false;
      }
      if (snapshot != null && snapshot['retry'] != true) {
        _revision = snapshot['revision'] as int?;
        _observedRevision = _revision;
        _channel.withdrawClipboardContent();
        return _sendContent(snapshot, generation);
      }
      if (attempt < _maxAttempts) {
        await Future<void>.delayed(Duration(milliseconds: 60 * attempt));
      }
    }
    return false;
  }

  Future<void> _sendFiles(List<String> paths, int generation, int revision) async {
    bool isCurrent() =>
        _active && _canWatch() && generation == _generation && _channel.canAutomaticallySendFile;
    Future<bool> ownsClipboard() async =>
        isCurrent() && await _platform.readClipboardRevision() == revision && isCurrent();

    for (var attempt = 1; attempt <= _maxAttempts && isCurrent(); attempt++) {
      try {
        if (await _channel.offerClipboardFiles(paths, isCurrent, ownsClipboard)) return;
      } on FileSystemException {
        // The file selection can change before the transfer starts.
      } on FormatException {
        break;
      }
      if (attempt < _maxAttempts && isCurrent()) {
        await Future<void>.delayed(Duration(milliseconds: 150 * attempt));
      }
    }
    if (isCurrent()) {
      _outgoingFileStatus = (phase: 'failed', progress: null);
      _onChanged?.call();
    }
  }

  Future<bool> _sendContent(Map<Object?, Object?> snapshot, int generation) async {
    if (snapshot['tooLarge'] == true) {
      final type = snapshot['type'];
      final size = snapshot['size'];
      _channel.markClipboardContentUnavailable(type is String ? type : 'text', size is int ? size : -1);
      return false;
    }
    final text = snapshot['text'];
    final html = snapshot['html'];
    final bmp = snapshot['bmp'];
    final isCurrent = _contentRoute(generation);
    if (html is! String && text is! String && bmp is! Uint8List) return false;
    final revision = snapshot['revision'] as int?;
    if (!isCurrent() || revision == null) return false;
    final readSource = _clipboardSource(revision, isCurrent);

    Future<bool> send() {
      if (html is String && _channel.canSendClipboardHtml) {
        return _channel.sendClipboardHtml(
          text is String ? text : '',
          html,
          isCurrent,
          readSource: readSource,
        );
      }
      if (text is String) return _channel.sendClipboardText(text, isCurrent, readSource: readSource);
      if (bmp is Uint8List) return _channel.sendClipboardBmp(bmp, isCurrent, readSource: readSource);
      return Future.value(false);
    }

    for (var attempt = 1; attempt <= _maxAttempts && isCurrent(); attempt++) {
      final sent = await send();
      if (sent) return true;
      if (attempt < _maxAttempts && isCurrent()) {
        await Future<void>.delayed(Duration(milliseconds: 150 * attempt));
      }
    }
    if (isCurrent()) {
      developer.log('Clipboard sync stopped: peer did not confirm delivery',
          name: 'osmium.clipboard');
    }
    return false;
  }

  bool Function() _contentRoute(int generation) =>
      () => _active && _channel.canSendClipboard && generation == _generation;

  Future<Map<Object?, Object?>?> Function() _clipboardSource(int revision, bool Function() current) =>
      () async {
        if (!current() || await _platform.readClipboardRevision() != revision) return null;
        final snapshot = await _platform.readSessionClipboard(manual: true);
        if (!current() || snapshot?['revision'] != revision || snapshot?['retry'] == true ||
            snapshot?['tooLarge'] == true) {
          return null;
        }
        return snapshot;
      };

  void dispose() {
    _timer?.cancel();
    _timer = null;
    _channel.clipboardContentChanged = null;
    _channel.withdrawClipboardContent();
    _channel.cancelContentRequest();
    unawaited(_clipboardFileEvents?.cancel());
    final offer = _incomingOffer;
    _incomingOffer = null;
    if (offer != null) unawaited(_withdrawNativeOffer(offer));
    _nativeOffers.clear();
    for (final download in _activeFileDownloads.keys.toList()) {
      _channel.cancelClipboardFiles(download);
    }
    _channel.outgoingClipboardFileStatus = null;
  }
}
