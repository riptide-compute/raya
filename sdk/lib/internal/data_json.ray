// Copyright (c) 2026, SplitClub. Raya (SP-016): JSON for data classes.
//
// Helpers called by the bodies that pkg/vm's data_json transformation writes
// for `toJson` and `fromJson` on data classes. User code can't import
// raya:_internal, so these are reachable only through that transformation.
// Errors name the class and the JSON key, so a bad payload says where it
// broke.

part of dart._internal;

/// `json[key]`, or a [FormatException] naming [owner] when [json] isn't a
/// JSON object.
@pragma('vm:prefer-inline')
Object? jsonGet(Object? json, String key, String owner) {
  if (json is Map<String, Object?>) return json[key];
  if (json is Map) return json[key];
  throw FormatException('$owner.fromJson: expected a JSON object', json);
}

/// [value] as a JSON object, for a nested `fromJson`.
Map<String, Object?> jsonObject(Object? value, String owner, String key) {
  if (value is Map<String, Object?>) return value;
  if (value is Map) return value.cast<String, Object?>();
  throw FormatException(
    "$owner.fromJson: '$key' should be a JSON object",
    value,
  );
}

T jsonAs<T>(Object? value, String owner, String key) {
  if (value is T) return value;
  throw FormatException(
    "$owner.fromJson: '$key' should be $T, got ${value.runtimeType}",
    value,
  );
}

/// JSON numbers without a fraction decode as `int`; a `double` field takes
/// both.
double jsonDouble(Object? value, String owner, String key) {
  if (value is num) return value.toDouble();
  throw FormatException(
    "$owner.fromJson: '$key' should be a number, got ${value.runtimeType}",
    value,
  );
}

DateTime jsonDateTime(Object? value, String owner, String key) {
  if (value is String) {
    DateTime? parsed = DateTime.tryParse(value);
    if (parsed != null) return parsed;
  }
  throw FormatException(
    "$owner.fromJson: '$key' should be an ISO 8601 date",
    value,
  );
}

String jsonEncodeDateTime(DateTime value) => value.toIso8601String();

T jsonEnum<T extends Enum>(
  Object? value,
  List<T> values,
  T? unknown,
  String owner,
  String key,
) {
  if (value is String) {
    for (T v in values) {
      if (v.name == value) return v;
    }
    // An enum with an `unknown` value takes any name it doesn't know.
    if (unknown != null) return unknown;
  }
  throw FormatException(
    "$owner.fromJson: '$key' should be one of "
    "${values.map((v) => v.name).join(', ')}",
    value,
  );
}

String jsonEncodeEnum(Enum value) => value.name;

List<T> jsonList<T>(
  Object? value,
  T Function(Object?) element,
  String owner,
  String key,
) {
  if (value is List) {
    return List<T>.generate(value.length, (i) => element(value[i]));
  }
  throw FormatException(
    "$owner.fromJson: '$key' should be a JSON array",
    value,
  );
}

Set<T> jsonSet<T>(
  Object? value,
  T Function(Object?) element,
  String owner,
  String key,
) => jsonList<T>(value, element, owner, key).toSet();

Map<String, T> jsonMap<T>(
  Object? value,
  T Function(Object?) element,
  String owner,
  String key,
) {
  if (value is Map) {
    return <String, T>{
      for (MapEntry entry in value.entries)
        entry.key as String: element(entry.value),
    };
  }
  throw FormatException(
    "$owner.fromJson: '$key' should be a JSON object",
    value,
  );
}

List<Object?> jsonEncodeIterable<T>(
  Iterable<T> value,
  Object? Function(T) element,
) => <Object?>[for (T v in value) element(v)];

Map<String, Object?> jsonEncodeMap<T>(
  Map<String, T> value,
  Object? Function(T) element,
) => <String, Object?>{
  for (MapEntry<String, T> entry in value.entries)
    entry.key: element(entry.value),
};

/// Whether [json] has [key], so a missing key keeps a parameter's default.
bool jsonHas(Object? json, String key) => json is Map && json.containsKey(key);
