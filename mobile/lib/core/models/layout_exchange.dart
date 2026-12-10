import 'dart:convert';
import 'dart:typed_data';

import 'package:osmium_mobile/core/models/account_models.dart';
import 'package:osmium_mobile/core/models/touch_key_layout.dart';

enum LayoutExchangeView { inbox, market, mine }

enum LayoutReaction { like, favorite }

class LayoutPublisher {
  const LayoutPublisher(this.username, this.avatar);

  final String username;
  final Uint8List? avatar;

  static LayoutPublisher? fromJson(Object? data) {
    if (data case {'username': final String username, 'avatar': final avatar}) {
      return LayoutPublisher(
        username,
        decodeAvatarDataUri(
          avatar is String && avatar.length <= 92000 ? avatar : null,
        ),
      );
    }
    return null;
  }
}

class LayoutEngagement {
  const LayoutEngagement({
    required this.uses,
    required this.likes,
    required this.liked,
    required this.favorite,
  });

  final int uses;
  final int likes;
  final bool liked;
  final bool favorite;

  factory LayoutEngagement.fromJson(Map<String, dynamic> json) =>
      LayoutEngagement(
        uses: json['uses'] as int? ?? 0,
        likes: json['likes'] as int? ?? 0,
        liked: json['liked'] == true,
        favorite: json['favorite'] == true,
      );

  LayoutEngagement withUses(int uses) => LayoutEngagement(
    uses: uses,
    likes: likes,
    liked: liked,
    favorite: favorite,
  );
}

class LayoutExchangeItem {
  const LayoutExchangeItem({
    required this.id,
    required this.name,
    required this.description,
    required this.game,
    required this.engagement,
    required this.shares,
    required this.status,
    required this.layout,
    required this.icon,
    this.publisher,
    this.revision,
  });

  final String id;
  final String name;
  final String description;
  final String? game;
  final LayoutEngagement engagement;
  int get uses => engagement.uses;
  final int shares;
  final String? status;
  final TouchLayoutPreset? layout;
  final Uint8List? icon;
  final LayoutPublisher? publisher;
  final int? revision;

  factory LayoutExchangeItem.fromJson(
    Map<String, dynamic> json, {
    LayoutPublisher? publisher,
  }) {
    final layout = json['layout'];
    return LayoutExchangeItem(
      id: json['id'] as String,
      name: json['name'] as String,
      description: json['description'] as String? ?? '',
      game: json['game'] as String?,
      engagement: LayoutEngagement.fromJson(json),
      shares: json['shares'] as int? ?? 0,
      status: json['status'] as String?,
      layout: layout is Map<String, dynamic>
          ? TouchLayoutPreset.fromJson(layout)
          : null,
      icon: _decodeIcon(json['icon']),
      publisher: publisher ?? LayoutPublisher.fromJson(json['publisher']),
      revision: json['revision'] as int?,
    );
  }

  static Uint8List? _decodeIcon(Object? value) {
    if (value is! String || value.length > 128 * 1024) return null;
    try {
      return base64Decode(value);
    } on FormatException {
      return null;
    }
  }

  LayoutExchangeItem withEngagement(LayoutEngagement engagement) =>
      LayoutExchangeItem(
        id: id,
        name: name,
        description: description,
        game: game,
        engagement: engagement,
        shares: shares,
        status: status,
        layout: layout,
        icon: icon,
        publisher: publisher,
        revision: revision,
      );
}

class LayoutGameChoice {
  const LayoutGameChoice(this.id, this.name);

  final String id;
  final String name;
}

class LayoutGamePage {
  const LayoutGamePage(this.items, this.next);

  final List<LayoutGameChoice> items;
  final String? next;

  factory LayoutGamePage.fromJson(Map<String, dynamic> json) => LayoutGamePage(
    (json['items'] as List)
        .cast<Map<String, dynamic>>()
        .map(
          (game) =>
              LayoutGameChoice(game['id'] as String, game['name'] as String),
        )
        .toList(),
    json['next'] as String?,
  );
}

class LayoutExchangePage {
  const LayoutExchangePage(this.items, this.next);

  final List<LayoutExchangeItem> items;
  final String? next;

  factory LayoutExchangePage.fromJson(Map<String, dynamic> json) {
    final publishers = (json['publishers'] as List? ?? const [])
        .map(LayoutPublisher.fromJson)
        .toList();
    return LayoutExchangePage(
      (json['items'] as List).cast<Map<String, dynamic>>().map((item) {
        final index = item['publisherIndex'];
        return LayoutExchangeItem.fromJson(
          item,
          publisher: index is int && index >= 0 && index < publishers.length
              ? publishers[index]
              : null,
        );
      }).toList(),
      json['next'] as String?,
    );
  }
}
