// Copyright (c) 2026, SplitClub. Raya (SP-016): JSON for data classes.
// SharedOptions=--enable-experiment=raya-data-classes

import 'raya:convert';

import 'package:expect/expect.dart';

enum Role { owner, member }

enum Status { active, closed, unknown }

data class Ticket(
  final Status status,
  @pragma('raya:json-key', 'ticketID') final int id,
);

data class Tag(final String label);

@pragma('raya:json-keys', 'snake_case')
data class Member(
  final int userId,
  final String displayName,
  final double rating,
  final DateTime joinedAt,
  final Role role,
  final Tag? favorite,
  final List<Tag> tags,
  final Set<int> scores,
  final Map<String, Role> roles,
  {final String? nickname, final int visits = 3});

data class Custom(final Uri link);

void main() {
  final member = Member(
    7,
    'Ada',
    4.5,
    DateTime.utc(2026, 11, 17, 9, 30),
    Role.owner,
    Tag('blue'),
    [Tag('a'), Tag('b')],
    {1, 2},
    {'x': Role.member},
    nickname: null,
    visits: 9,
  );

  // toJson: snake_case keys, nested objects, enums by name, ISO dates.
  final json = member.toJson();
  Expect.equals(7, json['user_id']);
  Expect.equals('Ada', json['display_name']);
  Expect.equals('owner', json['role']);
  Expect.equals('2026-11-17T09:30:00.000Z', json['joined_at']);
  Expect.deepEquals({'label': 'blue'}, json['favorite']);
  Expect.deepEquals([{'label': 'a'}, {'label': 'b'}], json['tags']);
  Expect.deepEquals([1, 2], json['scores']);
  Expect.deepEquals({'x': 'member'}, json['roles']);
  Expect.isNull(json['nickname']);
  Expect.equals(9, json['visits']);

  // Round trip through a JSON string.
  final back = Member.fromJson(
    jsonDecode(jsonEncode(json)) as Map<String, Object?>,
  );
  Expect.equals(member, back);

  // A double field takes a JSON integer; a missing key keeps the default.
  final minimal = Member.fromJson({
    'user_id': 1,
    'display_name': 'B',
    'rating': 5,
    'joined_at': '2026-01-01T00:00:00.000Z',
    'role': 'member',
    'favorite': null,
    'tags': [],
    'scores': [],
    'roles': {},
  });
  Expect.equals(5.0, minimal.rating);
  Expect.equals(3, minimal.visits);
  Expect.isNull(minimal.nickname);

  // Errors name the class and the key.
  final bad = Map<String, Object?>.of(json)..['role'] = 'admin';
  Expect.throws<FormatException>(
    () => Member.fromJson(bad),
    (e) => e.message.contains("Member.fromJson: 'role'"),
  );
  final wrongType = Map<String, Object?>.of(json)..['user_id'] = 'seven';
  Expect.throws<FormatException>(
    () => Member.fromJson(wrongType),
    (e) => e.message.contains("'user_id' should be int"),
  );

  // An enum with an `unknown` value takes names it doesn't know; a field's
  // own key wins.
  final ticket = Ticket.fromJson({'status': 'archived', 'ticketID': 4});
  Expect.equals(Status.unknown, ticket.status);
  Expect.equals(4, ticket.id);
  Expect.deepEquals({'status': 'unknown', 'ticketID': 4}, ticket.toJson());
  Expect.equals(
    Status.closed,
    Ticket.fromJson({'status': 'closed', 'ticketID': 1}).status,
  );

  // A type JSON doesn't support: the members exist but say why they throw.
  Expect.throws<UnsupportedError>(
    () => Custom(Uri.parse('https://x')).toJson(),
    (e) => '${e.message}'.contains("field 'link' has type Uri"),
  );
}
