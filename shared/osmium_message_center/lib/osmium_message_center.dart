import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'dart:typed_data' show BytesBuilder;

import 'package:flutter/foundation.dart';
import 'package:shared_preferences/shared_preferences.dart';

export 'src/message_body.dart';

typedef MessageRequest = Future<Object?> Function(Uri uri);
typedef MessageNotification = Future<void> Function(InboxMessage message);

Future<Object?> fetchMessageJson(
  Uri uri, {
  required String version,
  required HttpClient Function() createClient,
}) async {
  final client = createClient()..connectionTimeout = const Duration(seconds: 8);
  try {
    return await (() async {
      final request = await client.getUrl(uri);
      request.followRedirects = false;
      request.headers.set(HttpHeaders.acceptHeader, 'application/json');
      request.headers.set('X-Client-Version', version);
      final response = await request.close();
      if (response.statusCode != HttpStatus.ok)
        throw HttpException('Message request failed', uri: uri);
      final data = BytesBuilder(copy: false);
      await for (final chunk in response) {
        if (data.length + chunk.length > 160 * 1024)
          throw const FormatException('Message response is too large');
        data.add(chunk);
      }
      return jsonDecode(utf8.decode(data.takeBytes()));
    })().timeout(const Duration(seconds: 12));
  } finally {
    client.close(force: true);
  }
}

class InboxMessage {
  InboxMessage.fromJson(Map json)
    : id = json['id'] as int,
      title = json['title'] as String,
      preview = json['preview'] as String,
      publishedAt = DateTime.fromMillisecondsSinceEpoch(
        json['publishedAt'] as int,
      );

  final int id;
  final String title;
  final String preview;
  final DateTime publishedAt;
}

class MessageDocument {
  MessageDocument.fromJson(Map json)
    : message = InboxMessage.fromJson(json),
      blocks = (json['blocks'] as List)
          .cast<Map>()
          .map(MessageBlock.fromJson)
          .toList(growable: false);

  final InboxMessage message;
  final List<MessageBlock> blocks;
}

class MessageBlock {
  MessageBlock.fromJson(Map json)
    : kind = json['kind'] as String,
      level = json['level'] as int? ?? 0,
      indent = (json['indent'] as int? ?? 0).clamp(0, 8).toInt(),
      marker = json['marker'] as String?,
      runs = (json['runs'] as List)
          .cast<Map>()
          .map(MessageRun.fromJson)
          .toList(growable: false);

  final String kind;
  final int level;
  final int indent;
  final String? marker;
  final List<MessageRun> runs;
}

class MessageRun {
  MessageRun.fromJson(Map json)
    : text = json['text'] as String,
      bold = json['bold'] == true,
      italic = json['italic'] == true,
      code = json['code'] == true,
      link = _httpsUri(json['link']),
      image = _httpsUri(json['image']);

  final String text;
  final bool bold;
  final bool italic;
  final bool code;
  final Uri? link;
  final Uri? image;

  static Uri? _httpsUri(Object? value) {
    if (value is! String || value.length > 2048) return null;
    final parsed = Uri.tryParse(value);
    return parsed != null &&
            parsed.scheme == 'https' &&
            parsed.host.isNotEmpty &&
            parsed.userInfo.isEmpty
        ? parsed
        : null;
  }
}

class MessageCenter extends ChangeNotifier {
  MessageCenter({
    required String Function() baseUrl,
    required MessageRequest request,
    required MessageNotification notify,
  }) : _baseUrl = baseUrl,
       _request = request,
       _notify = notify;

  final String Function() _baseUrl;
  final MessageRequest _request;
  final MessageNotification _notify;
  final _preferences = SharedPreferencesAsync();
  final _read = <int>{};
  Uri? _origin;
  Future<void>? _refreshing;
  Future<void> _saving = Future.value();
  List<InboxMessage> _messages = const [];
  int _latest = 0;
  int _seen = 0;
  int _notified = 0;
  int _readThrough = 0;
  int? _before;
  bool _queued = false;
  bool _acknowledge = false;
  bool _loadingMore = false;
  bool _loaded = false;
  bool _failed = false;
  bool _disposed = false;

  List<InboxMessage> get messages => _messages;
  bool get hasNew => _latest > _seen;
  bool get loading => !_loaded && _refreshing != null;
  bool get failed => _failed;
  bool get hasMore => _before != null;
  bool get loadingMore => _loadingMore;
  bool get canMarkAllRead =>
      !_disposed &&
      _latest > _readThrough &&
      (hasMore || _messages.any(isUnread));

  bool isUnread(InboxMessage message) =>
      message.id > _readThrough && !_read.contains(message.id);

  void markAllRead() {
    if (!canMarkAllRead) return;
    _readThrough = _latest;
    if (_latest > _seen) _seen = _latest;
    _read.removeWhere((id) => id <= _readThrough);
    _save();
    _changed();
  }

  Future<void> enter() {
    _acknowledge = true;
    _seen = _latest > _seen ? _latest : _seen;
    _save();
    _changed();
    return refresh();
  }

  Future<void> refresh() {
    _queued = true;
    if (_refreshing != null) return _refreshing!;
    return _refreshing = _drain();
  }

  Future<void> _drain() async {
    await Future<void>.value();
    try {
      while (_queued && !_disposed) {
        _queued = false;
        _changed();
        try {
          await _refresh();
          _failed = false;
        } catch (_) {
          _failed = true;
        }
        _loaded = true;
        _changed();
      }
    } finally {
      _refreshing = null;
      _changed();
    }
  }

  Future<void> _refresh() async {
    final uri = Uri.parse(_baseUrl());
    final origin = Uri.parse(uri.origin);
    if (origin != _origin) await _switchTo(origin);
    final page = await _fetch(origin, '/api/message-center');
    if (_disposed) return;
    final items = _items(page);
    final latest = page['latestId'] as int;
    _messages = items;
    _before = page['nextBefore'] as int?;
    _latest = latest;
    if (_acknowledge) {
      _seen = latest > _seen ? latest : _seen;
      _acknowledge = false;
    }
    if (latest > _notified && items.isNotEmpty) {
      _notified = latest;
      unawaited(_notify(items.first).catchError((Object _) {}));
    }
    _save();
  }

  Future<void> _switchTo(Uri origin) async {
    await _saving;
    Map? data;
    try {
      final raw = await _preferences.getString(_key(origin));
      if (raw != null) data = jsonDecode(raw) as Map;
    } catch (_) {}
    if (_disposed) return;
    _latest = _seen = _notified = 0;
    _before = null;
    _messages = const [];
    _read.clear();
    _seen = data?['seen'] is int ? data!['seen'] as int : 0;
    _notified = data?['notified'] is int ? data!['notified'] as int : 0;
    _readThrough = data?['readThrough'] is int ? data!['readThrough'] as int : 0;
    final storedRead = data?['read'];
    if (storedRead is List) _read.addAll(storedRead.whereType<int>());
    _origin = origin;
  }

  Future<void> loadMore() async {
    final before = _before;
    final origin = _origin;
    if (before == null || origin == null || _loadingMore || _disposed) return;
    _loadingMore = true;
    _changed();
    try {
      final result = await _fetch(origin, '/api/message-center', {
        'before': '$before',
      });
      if (!_disposed && _origin == origin && _before == before) {
        _messages = [..._messages, ..._items(result)];
        _before = result['nextBefore'] as int?;
      }
    } finally {
      _loadingMore = false;
      _changed();
    }
  }

  Future<MessageDocument> open(InboxMessage message) async {
    final origin = _origin;
    if (origin == null || _disposed)
      throw StateError('Message center unavailable');
    final data = await _fetch(origin, '/api/message-center/${message.id}');
    final document = MessageDocument.fromJson(data);
    if (_disposed || _origin != origin || document.message.id != message.id) {
      throw const FormatException('Invalid message response');
    }
    if (message.id > _readThrough && _read.add(message.id)) {
      _save();
      _changed();
    }
    return document;
  }

  Future<Map> _fetch(
    Uri origin,
    String path, [
    Map<String, String>? query,
  ]) async {
    final payload = await _request(
      origin.replace(path: path, queryParameters: query),
    );
    if (payload is! Map || payload['ok'] != true || payload['data'] is! Map) {
      throw const FormatException('Invalid message response');
    }
    return payload['data'] as Map;
  }

  static List<InboxMessage> _items(Map page) => (page['items'] as List)
      .cast<Map>()
      .map(InboxMessage.fromJson)
      .toList(growable: false);

  static String _key(Uri origin) => 'message_center.v1.${origin.origin}';

  void _save() {
    final origin = _origin;
    if (origin == null) return;
    final data = jsonEncode({
      'seen': _seen,
      'notified': _notified,
      'readThrough': _readThrough,
      'read': _read.toList(),
    });
    _saving = _saving
        .then((_) => _preferences.setString(_key(origin), data))
        .catchError((Object _) {});
  }

  void _changed() {
    if (!_disposed) notifyListeners();
  }

  @override
  void dispose() {
    _disposed = true;
    super.dispose();
  }
}
