// Copyright (c) 2026, SplitClub. Raya: data class equality.
//
// Called by the `==` and `hashCode` of data classes for fields that can hold
// collections (pkg/vm's data_class transformation). Lists compare in order,
// sets and maps regardless of order, all by content and recursively; anything
// else uses its own `==` and `hashCode`.

part of dart._internal;

bool dataEquals(Object? a, Object? b) {
  if (identical(a, b)) return true;
  if (a is List && b is List) {
    if (a.length != b.length) return false;
    for (int i = 0; i < a.length; i++) {
      if (!dataEquals(a[i], b[i])) return false;
    }
    return true;
  }
  if (a is Set && b is Set) {
    if (a.length != b.length) return false;
    outer:
    for (Object? x in a) {
      if (b.contains(x)) continue;
      for (Object? y in b) {
        if (dataEquals(x, y)) continue outer;
      }
      return false;
    }
    return true;
  }
  if (a is Map && b is Map) {
    if (a.length != b.length) return false;
    for (Object? key in a.keys) {
      if (!b.containsKey(key)) return false;
      if (!dataEquals(a[key], b[key])) return false;
    }
    return true;
  }
  return a == b;
}

int dataHash(Object? value) {
  if (value is List) {
    return Object.hashAll(<int>[for (Object? v in value) dataHash(v)]);
  }
  if (value is Set) {
    return Object.hashAllUnordered(<int>[for (Object? v in value) dataHash(v)]);
  }
  if (value is Map) {
    return Object.hashAllUnordered(<int>[
      for (MapEntry entry in value.entries)
        Object.hash(dataHash(entry.key), dataHash(entry.value)),
    ]);
  }
  return value.hashCode;
}
