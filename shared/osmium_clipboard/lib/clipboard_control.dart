import 'dart:async';
import 'dart:convert';
import 'dart:typed_data';

import 'clipboard_codec.dart';

abstract final class ClipboardControl {
  static const offer = 5, request = 6, withdraw = 7, unavailable = 8;
  static const headerSize = 9;
}

/// Shared AUX clipboard control header. File-control packets use the same header.
Uint8List clipboardPacket(
  int kind,
  int revision,
  int request, [
  Uint8List? payload,
]) {
  final packet = Uint8List(ClipboardControl.headerSize + (payload?.length ?? 0));
  ByteData.sublistView(packet)
    ..setUint8(0, kind)
    ..setUint32(1, revision, Endian.little)
    ..setUint32(5, request, Endian.little);
  if (payload != null) packet.setAll(ClipboardControl.headerSize, payload);
  return packet;
}

class ClipboardContentOffer {
  const ClipboardContentOffer(this.revision, this.format, this.size);

  final int revision;
  final ClipboardFormat format;
  String get type => format.name;
  final int size;

  Uint8List encode() => utf8.encode(jsonEncode({'type': type, 'size': size}));

  static ClipboardContentOffer? decode(
    Uint8List packet,
    int revision,
    int maxBytes,
  ) {
    try {
      final value = jsonDecode(utf8.decode(Uint8List.sublistView(packet, ClipboardControl.headerSize)));
      if (value is Map) {
        final type = ClipboardFormat.values.where((format) => format.name == value['type']).firstOrNull;
        final size = value['size'];
        if (type != null &&
            size is int &&
            (size == -1 || size > 0 && size <= maxBytes)) {
          return ClipboardContentOffer(revision, type, size);
        }
      }
    } on FormatException {
      return null;
    }
    return null;
  }
}

/// The advertised copy owns a way to read its source, never the original payload.
class _LocalCopy {
  _LocalCopy(this.offer, this.expires, this.read, this.current);
  final ClipboardContentOffer offer;
  final int expires;
  final Future<Uint8List?> Function() read;
  final bool Function() current;
  int? lastRequest;
  bool serving = false;
}

enum ClipboardReceipt { synced, cancelled, failed }

/// Per-peer clipboard protocol. AUX delivers bytes; this object owns both the
/// local copy and the matching remote offer, request, expiry and receipts.
class ClipboardExchange {
  ClipboardExchange({required this.enabled, required this.control,
      required this.body, required this.status, void Function()? changed})
      : received = ClipboardReceiver((phase, type, size) => status(false, phase, type, size), changed: changed);

  final ClipboardReceiver received;

  static const maxBytes = 64 * 1024 * 1024;
  final bool Function() enabled;
  final Future<bool> Function(int kind, int revision, int request, [Uint8List? data]) control;
  final Future<ClipboardReceipt> Function(ClipboardFormat type, Uint8List bytes, int request, bool Function() allowed) body;
  final void Function(bool outgoing, String phase, String type, int size) status;
  _LocalCopy? _offer;
  int _revision = 0;

  void clear({String phase = 'cancelled'}) {
    _revision = _revision % 0xffffffff + 1;
    final old = _offer;
    _offer = null;
    if (old == null) return;
    unawaited(control(ClipboardControl.withdraw, old.offer.revision, 0));
    if (old.lastRequest == null) status(true, phase, old.offer.type, old.offer.size);
  }

  Future<bool> copy(ClipboardCodec codec, Map<Object?, Object?> snapshot, {
    required bool richText, required int inlineLimit, required bool demand, required Duration lifetime,
    required bool Function() current, Future<Map<Object?, Object?>?> Function()? readSource,
    Future<bool> Function()? ownsClipboard,
  }) async {
    if (!enabled() || !current()) return false;
    clear();
    final revision = _revision;
    bool stillCurrent() => revision == _revision && enabled() && current();
    final format = codec.select(snapshot, richText: richText);
    if (format == null) {
      status(true, 'failed', 'text', 0);
      return false;
    }
    final bytes = await codec.encode(format, snapshot);
    if (!stillCurrent()) return false;
    if (bytes == null || bytes.isEmpty || bytes.length > maxBytes ||
        (ownsClipboard != null && !await ownsClipboard())) {
      if (stillCurrent()) status(true, 'failed', format.name, bytes?.length ?? 0);
      return false;
    }
    if (!stillCurrent()) return false;
    final offer = ClipboardContentOffer(revision, format, bytes.length);
    if (bytes.length <= inlineLimit) {
      return _deliver(offer, bytes, 0, stillCurrent);
    }
    if (!demand || readSource == null) {
      status(true, 'failed', offer.type, offer.size);
      return false;
    }
    final copy = _LocalCopy(offer, DateTime.now().millisecondsSinceEpoch + lifetime.inMilliseconds,
        codec.loader(format, readSource, ownsClipboard), current);
    _offer = copy;
    status(true, 'offered', offer.type, offer.size);
    final sent = await control(ClipboardControl.offer, revision, 0, offer.encode());
    if (!sent && identical(copy, _offer) && copy.lastRequest == null) clear(phase: 'failed');
    return sent || copy.lastRequest != null;
  }

  Future<bool> _deliver(ClipboardContentOffer offer, Uint8List bytes, int request, bool Function() allowed) async {
    status(true, 'transferring', offer.type, offer.size);
    ClipboardReceipt receipt;
    try {
      receipt = await body(offer.format, bytes, request, allowed);
    } on Exception {
      receipt = ClipboardReceipt.failed;
    }
    if (_revision == offer.revision && allowed()) status(true, receipt.name, offer.type, offer.size);
    return receipt != ClipboardReceipt.failed;
  }

  Future<void> _serve(int revision, int request) async {
    final copy = _offer;
    void unavailable() => unawaited(control(ClipboardControl.unavailable, revision, request));
    if (copy == null || copy.offer.revision != revision || !enabled()) {
      unavailable();
      return;
    }
    final last = copy.lastRequest;
    if (last != null && (request - last).toSigned(32) <= 0) return;
    bool current() => identical(copy, _offer) && enabled() && copy.current() &&
        DateTime.now().millisecondsSinceEpoch < copy.expires;
    if (copy.serving || !current()) {
      unavailable();
      return;
    }
    copy.lastRequest = request;
    copy.serving = true;
    try {
      Uint8List? bytes;
      try {
        bytes = await copy.read();
      } on Exception {
        // Native access can end while reading the advertised revision.
      }
      if (!current() || bytes == null || bytes.length != copy.offer.size) {
        if (identical(copy, _offer)) {
          clear();
          status(true, 'failed', copy.offer.type, copy.offer.size);
        }
        unavailable();
        return;
      }
      // Once accepted, the paste owns its bytes independently of later copies.
      if (!await _deliver(copy.offer, bytes, request, enabled)) unavailable();
    } finally {
      copy.serving = false;
    }
  }

  bool handleControl(Uint8List packet, int transfer, Duration lifetime, {bool richContent = true}) {
    if (!enabled() || packet.length < ClipboardControl.headerSize || packet.length > ClipboardControl.headerSize + 256) {
      return false;
    }
    final header = ByteData.sublistView(packet);
    final kind = packet[0];
    final revision = header.getUint32(1, Endian.little);
    final request = header.getUint32(5, Endian.little);
    if (revision == 0 || kind != ClipboardControl.offer && packet.length != ClipboardControl.headerSize) {
      return false;
    }
    switch (kind) {
      case ClipboardControl.offer:
        if (request != 0) return false;
        final next = ClipboardContentOffer.decode(packet, revision, maxBytes);
        if (next == null || !richContent && next.type != 'text') return false;
        if (received._acceptOffer(revision, transfer, withdraw: false)) received.set(next, lifetime);
        return true;
      case ClipboardControl.withdraw:
        if (request != 0) return false;
        final previous = received.offer;
        if (received._acceptOffer(revision, transfer, withdraw: true)) {
          received.set(null, lifetime);
          if (previous != null && received.pending == null) status(false, 'cancelled', previous.type, previous.size);
        }
        return true;
      case ClipboardControl.request:
        if (request == 0) return false;
        unawaited(_serve(revision, request));
        return true;
      case ClipboardControl.unavailable:
        if (request == 0) return false;
        final active = received.pending;
        if (active != null && active.id == request && active.offer.revision == revision && active.transfer == null) {
          received.finish(active, 'failed', discard: true);
        }
        return true;
      default:
        return false;
    }
  }

  Future<ClipboardContentRequest?> request(ClipboardContentOffer offer, Future<int?> Function() readRevision) =>
      received.start(offer, enabled, readRevision, (revision, id) => control(ClipboardControl.request, revision, id));

  void dispose() {
    _offer = null;
    received.clear();
  }

  void expire(int now) {
    received.expire(now);
    final copy = _offer;
    if (copy != null && !copy.serving && now >= copy.expires) clear(phase: 'expired');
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
  int? get latestTransfer => _latestTransfer;
  bool _newer(int transfer) => _latestTransfer == null || (transfer - _latestTransfer!).toSigned(32) > 0;

  // Content and offers share the transfer sequence. A withdrawal can refer to
  // the currently advertised revision after a newer transfer has started.
  bool _acceptOffer(int revision, int transfer, {required bool withdraw}) {
    final last = _offerRevision;
    if (last != null) {
      final difference = (revision - last).toSigned(32);
      if (difference < 0 || difference == 0 && (!withdraw || offer?.revision != revision)) return false;
    }
    if (_newer(transfer)) {
      _latestTransfer = transfer;
    } else if (!withdraw) {
      return false;
    }
    _offerRevision = revision;
    return true;
  }

  ClipboardContentRequest? matchResponse(ByteData header, int offset, ClipboardFormat format, int size) {
    final request = pending;
    if (header.lengthInBytes != offset + 4 || request == null || request.transfer != null ||
        header.getUint32(offset, Endian.little) != request.id || request.offer.format != format ||
        (request.offer.size >= 0 && request.offer.size != size)) return null;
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
    bool current() => active() && (request == null ? transfer == _latestTransfer : identical(request, pending));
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
