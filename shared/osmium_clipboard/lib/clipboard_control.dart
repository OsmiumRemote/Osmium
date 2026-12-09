import 'dart:async';
import 'dart:typed_data';

import 'clipboard_codec.dart';

abstract final class ClipboardControl {
  static const withdraw = 7;
  static const unavailable = 8;
  static const rawOffer = 12;
  static const rawRequest = 13;
  static const headerSize = 9;
  static const maxRawControlBytes =
      headerSize + ClipboardRawManifest.maxMetadataBytes;

  static bool isContent(int kind) =>
      kind == withdraw ||
      kind == unavailable ||
      kind == rawOffer ||
      kind == rawRequest;
}

/// Shared AUX clipboard control header. File-control packets use the same header.
Uint8List clipboardPacket(
  int kind,
  int revision,
  int request, [
  Uint8List? payload,
]) {
  final packet = Uint8List(
    ClipboardControl.headerSize + (payload?.length ?? 0),
  );
  ByteData.sublistView(packet)
    ..setUint8(0, kind)
    ..setUint32(1, revision, Endian.little)
    ..setUint32(5, request, Endian.little);
  if (payload != null) packet.setAll(ClipboardControl.headerSize, payload);
  return packet;
}

class ClipboardContentOffer {
  const ClipboardContentOffer(this.revision, this._manifest);

  final int revision;
  final ClipboardRawManifest _manifest;
  ClipboardFormat get format => ClipboardFormat.raw;
  String get type => format.name;
  int get size => _manifest.size;
}

/// The advertised copy retains the original manifest and a way to reopen its
/// source. Clipboard bytes are reacquired only when the recipient requests them.
class _LocalCopy {
  _LocalCopy(this.offer, this.metadata, this.expires, this.read, this.current);

  final ClipboardContentOffer offer;
  final Uint8List metadata;
  final int expires;
  final Future<Object?> Function() read;
  final bool Function() current;
  int? lastRequest;
  bool serving = false;
}

enum ClipboardReceipt { synced, cancelled, failed }

/// Per-peer clipboard protocol. AUX delivers bytes; this object owns the local
/// offer, matching remote request, expiry and receipts.
class ClipboardExchange {
  ClipboardExchange({
    required this.enabled,
    required this.control,
    required this.body,
    required this.status,
    void Function()? changed,
  }) : received = ClipboardReceiver(
         (phase, type, size) => status(false, phase, type, size),
         changed: changed,
       );

  final ClipboardReceiver received;
  static const maxBytes = ClipboardRawManifest.maxBytes;

  /// Start only carries a wire length. Framing and the manifest have a separate
  /// budget from raw bytes, which are checked after parsing the actual packet.
  static int rawPacketLimit(int rawByteLimit) => rawByteLimit <= 0
      ? 0
      : rawByteLimit.clamp(0, maxBytes) +
            ClipboardRawManifest.headerBytes +
            ClipboardRawManifest.maxMetadataBytes;

  static Map<String, Uint8List>? decodeRawBody(
    Uint8List bytes, {
    required int inlineLimit,
    ClipboardContentRequest? request,
  }) => ClipboardRawManifest.decodePacket(
    bytes,
    rawLimit: request == null ? inlineLimit : maxBytes,
    expected: request?.offer._manifest,
  );

  final bool Function() enabled;
  final Future<bool> Function(
    int kind,
    int revision,
    int request, [
    Uint8List? data,
  ])
  control;
  final Future<ClipboardReceipt> Function(
    ClipboardFormat format,
    Uint8List bytes,
    int request,
    bool Function() allowed,
  )
  body;
  final void Function(bool outgoing, String phase, String type, int size)
  status;
  _LocalCopy? _offer;
  int _revision = 0;
  bool _disposed = false;

  bool _enabled() => !_disposed && enabled();

  void clear({String phase = 'cancelled'}) {
    _revision = _revision % 0xffffffff + 1;
    final old = _offer;
    _offer = null;
    if (old == null) return;
    unawaited(control(ClipboardControl.withdraw, old.offer.revision, 0));
    if (old.lastRequest == null)
      status(true, phase, old.offer.type, old.offer.size);
  }

  Future<bool> copy(
    ClipboardCodec codec,
    Map<Object?, Object?> snapshot, {
    required bool richText,
    required int inlineLimit,
    required bool Function() current,
    Future<bool> Function()? ownsClipboard,
  }) async {
    if (!_enabled() || !current()) return false;
    clear();
    final revision = _revision;
    bool stillCurrent() => revision == _revision && _enabled() && current();
    final format = codec.select(snapshot, richText: richText);
    if (format == null) {
      status(true, 'failed', 'text', 0);
      return false;
    }
    final bytes = codec.encode(format, snapshot);
    if (bytes == null ||
        bytes.isEmpty ||
        bytes.length > inlineLimit ||
        bytes.length > maxBytes ||
        (ownsClipboard != null && !await ownsClipboard())) {
      if (stillCurrent())
        status(true, 'failed', format.name, bytes?.length ?? 0);
      return false;
    }
    return stillCurrent() &&
        await _deliver(format, revision, bytes, bytes.length, 0, stillCurrent);
  }

  Future<bool> copyRaw(
    Map<Object?, Object?> snapshot, {
    required int inlineLimit,
    required Duration lifetime,
    required bool Function() current,
    required Future<Map<Object?, Object?>?> Function() readSource,
    Future<bool> Function()? ownsClipboard,
  }) async {
    if (!_enabled() || !current()) return false;
    clear();
    final revision = _revision;
    bool stillCurrent() => revision == _revision && _enabled() && current();
    final manifest = ClipboardRawManifest.fromSnapshot(snapshot);
    final metadata = manifest?.encode();
    if (manifest == null ||
        metadata == null ||
        metadata.length > ClipboardRawManifest.maxMetadataBytes) {
      status(true, 'failed', 'raw', -1);
      return false;
    }
    if (ownsClipboard != null && !await ownsClipboard()) return false;
    if (!stillCurrent()) return false;
    final read = _rawSource(readSource, ownsClipboard);
    if (manifest.size <= inlineLimit) {
      Object? formats = snapshot['formats'];
      if (formats == null) formats = await _readSafe(read);
      if (!stillCurrent()) return false;
      final bytes = manifest.encodePacket(formats, metadata);
      if (bytes == null) {
        status(true, 'failed', 'raw', manifest.size);
        return false;
      }
      return _deliver(
        ClipboardFormat.raw,
        revision,
        bytes,
        manifest.size,
        0,
        stillCurrent,
      );
    }

    final offer = ClipboardContentOffer(revision, manifest);
    final expires =
        DateTime.now().millisecondsSinceEpoch + lifetime.inMilliseconds;
    final copy = _LocalCopy(offer, metadata, expires, read, current);
    _offer = copy;
    status(true, 'offered', offer.type, offer.size);
    final sent = await control(
      ClipboardControl.rawOffer,
      revision,
      0,
      metadata,
    );
    if (!sent && identical(copy, _offer) && copy.lastRequest == null)
      clear(phase: 'failed');
    return sent || copy.lastRequest != null;
  }

  Future<Object?> Function() _rawSource(
    Future<Map<Object?, Object?>?> Function() read,
    Future<bool> Function()? ownsClipboard,
  ) => () async {
    final snapshot = await read();
    if (ownsClipboard != null && !await ownsClipboard()) return null;
    return snapshot?['formats'];
  };

  Future<Object?> _readSafe(Future<Object?> Function() read) async {
    try {
      return await read();
    } on Exception {
      // Native access can end while reading a clipboard revision.
      return null;
    }
  }

  Future<bool> _deliver(
    ClipboardFormat format,
    int revision,
    Uint8List bytes,
    int rawSize,
    int request,
    bool Function() allowed,
  ) async {
    status(true, 'transferring', format.name, rawSize);
    ClipboardReceipt receipt;
    try {
      receipt = await body(format, bytes, request, allowed);
    } on Exception {
      receipt = ClipboardReceipt.failed;
    }
    if (_revision == revision && allowed())
      status(true, receipt.name, format.name, rawSize);
    return receipt != ClipboardReceipt.failed;
  }

  Future<void> _serve(int revision, int request) async {
    final copy = _offer;
    void unavailable() =>
        unawaited(control(ClipboardControl.unavailable, revision, request));
    if (copy == null || copy.offer.revision != revision || !_enabled()) {
      unavailable();
      return;
    }
    final last = copy.lastRequest;
    if (last != null && (request - last).toSigned(32) <= 0) return;
    bool current() =>
        identical(copy, _offer) &&
        _enabled() &&
        copy.current() &&
        DateTime.now().millisecondsSinceEpoch < copy.expires;
    if (copy.serving || !current()) {
      unavailable();
      return;
    }
    copy.lastRequest = request;
    copy.serving = true;
    try {
      final formats = await _readSafe(copy.read);
      final bytes = current()
          ? copy.offer._manifest.encodePacket(formats, copy.metadata)
          : null;
      if (bytes == null) {
        if (identical(copy, _offer)) {
          clear();
          status(true, 'failed', copy.offer.type, copy.offer.size);
        }
        unavailable();
        return;
      }
      // Once accepted, the paste owns its bytes independently of later copies.
      if (!await _deliver(
        ClipboardFormat.raw,
        revision,
        bytes,
        copy.offer.size,
        request,
        _enabled,
      )) {
        unavailable();
      }
    } finally {
      copy.serving = false;
    }
  }

  bool handleControl(Uint8List packet, int transfer, Duration lifetime) {
    if (!_enabled() ||
        packet.length < ClipboardControl.headerSize ||
        packet.length > ClipboardControl.maxRawControlBytes)
      return false;
    final header = ByteData.sublistView(packet);
    final kind = packet[0];
    final revision = header.getUint32(1, Endian.little);
    final request = header.getUint32(5, Endian.little);
    final hasPayload = packet.length > ClipboardControl.headerSize;
    if (revision == 0) return false;
    switch (kind) {
      case ClipboardControl.rawOffer:
        if (request != 0 || !hasPayload) return false;
        final manifest = ClipboardRawManifest.decode(
          Uint8List.sublistView(packet, ClipboardControl.headerSize),
        );
        if (manifest == null) return false;
        if (received._acceptOffer(revision, transfer, withdraw: false)) {
          received.set(ClipboardContentOffer(revision, manifest), lifetime);
        }
        return true;
      case ClipboardControl.rawRequest:
        if (request == 0 || hasPayload) return false;
        unawaited(_serve(revision, request));
        return true;
      case ClipboardControl.withdraw:
        if (request != 0 || hasPayload) return false;
        final previous = received.offer;
        if (received._acceptOffer(revision, transfer, withdraw: true)) {
          received.set(null, lifetime);
          if (previous != null && received.pending == null) {
            status(false, 'cancelled', previous.type, previous.size);
          }
        }
        return true;
      case ClipboardControl.unavailable:
        if (request == 0 || hasPayload) return false;
        final active = received.pending;
        if (active != null &&
            active.id == request &&
            active.offer.revision == revision &&
            active.transfer == null) {
          received.finish(active, 'failed', discard: true);
        }
        return true;
      default:
        return false;
    }
  }

  Future<ClipboardContentRequest?> request(
    ClipboardContentOffer offer,
    Future<int?> Function() readRevision,
  ) => received.start(
    offer,
    _enabled,
    readRevision,
    (revision, id) => control(ClipboardControl.rawRequest, revision, id),
  );

  void dispose() {
    _disposed = true;
    _offer = null;
    received.clear();
  }

  void expire(int now) {
    received.expire(now);
    final copy = _offer;
    if (copy != null && !copy.serving && now >= copy.expires)
      clear(phase: 'expired');
  }
}

class ClipboardContentRequest {
  ClipboardContentRequest(this.id, this.offer, this.expected)
      : startDeadline = DateTime.now().millisecondsSinceEpoch + 12000;
  final int id;
  final ClipboardContentOffer offer;
  final int expected;
  final int startDeadline;
  final result = Completer<bool>();
  late final Future<void> dispatched;
  int? transfer;
}

/// A request retains its own offer if another copy arrives while it is reading.
class ClipboardReceiver {
  ClipboardReceiver(this._emit, {this.changed});
  final void Function(String phase, String type, int size) _emit;
  void _offerStatus(String phase, ClipboardContentOffer offer) => _emit(phase, offer.type, offer.size);
  final void Function()? changed;
  ClipboardContentOffer? offer;
  ClipboardContentRequest? pending;
  int _expires = 0;
  int _serial = 0;
  bool _checking = false;
  bool get canRequest => offer != null && pending == null && !_checking;

  int? _latestTransfer;
  int? _offerRevision;
  bool _offerWithdrawn = false;
  int? get latestTransfer => _latestTransfer;
  bool _newer(int transfer) => _latestTransfer == null || (transfer - _latestTransfer!).toSigned(32) > 0;

  // Content and offers share the transfer sequence. A withdrawal can refer to
  // the currently advertised revision after a newer transfer has started.
  bool _acceptOffer(int revision, int transfer, {required bool withdraw}) {
    final last = _offerRevision;
    if (last != null) {
      final difference = (revision - last).toSigned(32);
      if (difference < 0 || difference == 0 && (!withdraw || _offerWithdrawn)) return false;
    }
    if (_newer(transfer)) {
      _latestTransfer = transfer;
    } else if (!withdraw) {
      return false;
    }
    _offerRevision = revision;
    _offerWithdrawn = withdraw;
    return true;
  }

  ClipboardContentRequest? matchResponse(ByteData header, int offset, ClipboardFormat format, int size) {
    final request = pending;
    if (header.lengthInBytes != offset + 4 || request == null || request.transfer != null ||
        header.getUint32(offset, Endian.little) != request.id || request.offer.format != format ||
        size <= request.offer.size + ClipboardRawManifest.headerBytes ||
        size > ClipboardExchange.rawPacketLimit(request.offer.size)) return null;
    return request;
  }

  bool beginTransfer(int id, ClipboardContentRequest? request, ClipboardFormat format, int size, Duration lifetime) {
    if (request != null) {
      request.transfer = id;
      return true;
    }
    if (!_newer(id)) return false;
    _latestTransfer = id;
    set(null, lifetime);
    if (pending == null) _emit('transferring', format.name, size);
    return true;
  }

  void endTransfer(int id, ClipboardContentRequest? request, ClipboardFormat format, int size, String phase) {
    if (request != null) {
      finish(request, phase, discard: phase == 'cancelled');
    } else if (id == _latestTransfer && pending == null && offer == null) {
      _emit(phase, format.name, size);
    }
  }

  Future<ClipboardReceipt> deliver(int transfer, ClipboardContentRequest? request, Future<int?>? revision,
      bool Function() active, Future<bool?> Function(int revision, bool Function() current) write) async {
    bool current() => active() && (request == null
        ? transfer == _latestTransfer
        : identical(request, pending));
    try {
      final expected = request?.expected ?? await revision;
      if (!active() || expected == null) return ClipboardReceipt.failed;
      if (!current()) return ClipboardReceipt.cancelled;
      return switch (await write(expected, current)) {
        true => ClipboardReceipt.synced,
        false => ClipboardReceipt.failed,
        null => ClipboardReceipt.cancelled,
      };
    } on Exception {
      return ClipboardReceipt.failed;
    }
  }

  void set(ClipboardContentOffer? next, Duration lifetime) {
    if (identical(next, offer)) return;
    offer = next;
    if (next != null) {
      _expires = DateTime.now().millisecondsSinceEpoch + lifetime.inMilliseconds;
      if (pending == null) {
        _offerStatus('offered', next);
        return;
      }
    }
    changed?.call();
  }

  Future<ClipboardContentRequest?> start(ClipboardContentOffer selected,
      bool Function() allowed, Future<int?> Function() revision,
      Future<bool> Function(int revision, int id) send) async {
    if (!canRequest || !identical(selected, offer) || !allowed()) return null;
    _checking = true;
    int? expected;
    try {
      expected = await revision();
    } on Exception {
      // A native platform can lose access while resolving the revision.
    } finally {
      _checking = false;
    }
    if (!allowed() || !identical(selected, offer) || pending != null) return null;
    if (expected == null) {
      _offerStatus('failed', selected);
      return null;
    }
    _serial = _serial % 0xffffffff + 1;
    final request = ClipboardContentRequest(_serial, selected, expected);
    pending = request;
    _offerStatus('transferring', selected);
    request.dispatched = send(selected.revision, request.id).then((sent) {
      if (!sent && request.transfer == null) finish(request, 'failed');
    });
    return request;
  }

  void finish(ClipboardContentRequest request, String phase, {bool discard = false}) {
    if (!identical(request, pending)) return;
    pending = null;
    final ok = phase == 'synced';
    request.result.complete(ok);
    if ((ok || discard) && identical(request.offer, offer)) offer = null;
    final newest = offer;
    if (newest != null && !identical(newest, request.offer)) {
      _offerStatus('offered', newest);
    } else {
      _offerStatus(phase, request.offer);
    }
  }

  void expire(int now) {
    final current = offer;
    if (current != null && now >= _expires) {
      offer = null;
      if (pending == null) _offerStatus('expired', current);
      changed?.call();
    }
    final request = pending;
    if (request != null && request.transfer == null && now >= request.startDeadline) {
      finish(request, 'failed');
    }
  }

  void clear() {
    offer = null;
    final request = pending;
    if (request != null) finish(request, 'cancelled');
  }
}
