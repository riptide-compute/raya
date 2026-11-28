# Value classes

> **Status:** in `main` (patch SP-002 in [RAYA_PATCHES.md](../../../RAYA_PATCHES.md)). No experiment flag.

A value class is a small immutable class with **no identity**: two instances with the same fields are the
same value, the way two `3.0`s are the same number. Because nothing can tell two equal instances apart,
the AOT compiler is free to keep them in registers instead of allocating them on the heap.

- [Why](#why)
- [Declare one](#declare-one)
- [Equality is generated](#equality-is-generated)
- [What a value class may hold](#what-a-value-class-may-hold)
- [Values of values](#values-of-values)
- [What the compiler does with them](#what-the-compiler-does-with-them)
- [`identical`](#identical)
- [Coming next: inline fields and `StructList`](#coming-next-inline-fields-and-structlist)

## Why

Geometry, physics, colours, fixed-point numbers and money are full of small objects: a 2D vector, a
rotation, a fraction. In Dart, every `a + b` on such a class allocates a new object. In a hot loop that is
millions of allocations, and the garbage collector has to clean them all up.

The compiler can't simply skip the allocation, because an ordinary object has identity: some code
somewhere might call `identical(a, b)`, or keep a reference and compare it later. A value class removes
that possibility. Once identity is gone, a `Vec2` is just two doubles, and two doubles fit in two
registers.

## Declare one

Mark a `final class` with `@pragma('raya:value')`:

<!-- run: raya run -->
```raya
@pragma('raya:value')
final class Vec2 {
  const Vec2(this.x, this.y);
  final double x, y;

  Vec2 operator +(Vec2 o) => Vec2(x + o.x, y + o.y);
  Vec2 operator *(double s) => Vec2(x * s, y * s);
  double get length2 => x * x + y * y;
}

void main() {
  var position = const Vec2(0, 0);
  const velocity = Vec2(1.5, -0.5);
  for (var step = 0; step < 4; step++) {
    position = position + velocity * 0.5;
  }
  print('${position.x}, ${position.y}');
  print(position == Vec2(3, -1));
  print(position.hashCode == Vec2(3, -1).hashCode);
  print(identical(position, Vec2(3, -1)));
}
```

```text
3.0, -1.0
true
true
true
```

The program is ordinary Dart-style code. You write it the clear way, with operators and new instances, and
the compiler removes the cost. Compiled with `raya compile exe`, the same program prints the same four
lines; the loop no longer allocates.

## Equality is generated

`Vec2` above declares no `==` and no `hashCode`, yet `position == Vec2(3, -1)` is `true`. When a value
class declares neither, Raya generates both from its fields (lane by lane for SIMD fields). That is the
only sensible equality for something without identity.

You may declare your own, for a different notion of "the same value". You must then declare **both**:

<!-- run: raya run -->
```raya
@pragma('raya:value')
final class Angle {
  const Angle(this.degrees);
  final int degrees;

  // Angles that differ by whole turns are the same angle.
  @override
  bool operator ==(Object other) =>
      other is Angle && (other.degrees - degrees) % 360 == 0;

  @override
  int get hashCode => degrees % 360;
}

void main() {
  print(const Angle(90) == const Angle(450));
  print({const Angle(10), const Angle(370), const Angle(20)}.length);
}
```

```text
true
2
```

Declaring only one of them is an error, because a class whose `==` and `hashCode` disagree breaks sets and
maps:

<!-- run: raya run -->
<!-- file: onlyeq.ray -->
<!-- expect-exit: 254 -->
```raya
@pragma('raya:value')
final class Id {
  const Id(this.value);
  final int value;

  @override
  bool operator ==(Object o) => o is Id && o.value == value;
}

void main() => print(Id(1) == Id(1));
```

```text
onlyeq.ray:7:17: Error: The value class 'Id' must declare both '==' and 'hashCode', or neither (then both are generated from its fields).
See RAYA_PATCHES.md (SP-002) for what a value class may hold.
  bool operator ==(Object o) => o is Id && o.value == value;
                ^
```

## What a value class may hold

The compiler checks every value class on every compile, JIT and AOT, so a mistake is a compile-time error,
never a silent slowdown. The rules all follow from "no identity, no mutable state":

| Rule | Why |
|---|---|
| It is a `final class` | A subclass could add identity or mutable fields. |
| It extends `Object` only, and nothing extends it | Same reason. |
| It has no type parameters | The compiler must know each field's layout. |
| Every field is `final` and not `late` | A value never changes; a `late` field has hidden state. |
| Fields are `int`, `double`, `num`, `bool`, `String`, `Float32x4`, `Float64x2`, `Int32x4` or another value class, possibly nullable (except SIMD types) | These have no identity themselves. A `List` field would bring a mutable object with identity back in. |
| It declares both `==` and `hashCode`, or neither | See above. |

Static fields and methods are fine; they are not part of the value.

The errors say what is wrong and where:

<!-- run: raya run -->
<!-- file: bad.ray -->
<!-- expect-exit: 254 -->
```raya
@pragma('raya:value')
final class Particle {
  Particle(this.x);
  double x;
}

void main() => print(Particle(1).x);
```

```text
bad.ray:4:10: Error: The field 'x' of the value class 'Particle' must be 'final' and not 'late'.
See RAYA_PATCHES.md (SP-002) for what a value class may hold.
  double x;
         ^
```

<!-- run: raya run -->
<!-- file: bad2.ray -->
<!-- expect-exit: 254 -->
```raya
@pragma('raya:value')
final class Polygon {
  const Polygon(this.points);
  final List<double> points;
}

void main() => print(Polygon(const [1, 2]).points);
```

```text
bad2.ray:4:22: Error: The field 'points' of the value class 'Polygon' has the type 'List<double>'; a value class holds only int, double, num, bool, String, Float32x4, Float64x2, Int32x4 and other value classes.
See RAYA_PATCHES.md (SP-002) for what a value class may hold.
  final List<double> points;
                     ^
```

<!-- run: raya run -->
<!-- file: bad3.ray -->
<!-- expect-exit: 254 -->
```raya
@pragma('raya:value')
class Meters {
  const Meters(this.value);
  final double value;
}

void main() => print(Meters(1).value);
```

```text
bad3.ray:2:7: Error: The value class 'Meters' must be a 'final class'.
See RAYA_PATCHES.md (SP-002) for what a value class may hold.
class Meters {
      ^
```

A SIMD field and a nullable field together:

<!-- run: raya run -->
```raya
import 'raya:typed_data';

@pragma('raya:value')
final class Color {
  const Color(this.rgba, this.name);
  final Float32x4 rgba; // four lanes: r, g, b, a
  final String? name;

  Color mix(Color o) => Color((rgba + o.rgba).scale(0.5), null);
}

void main() {
  final red = Color(Float32x4(1, 0, 0, 1), 'red');
  final blue = Color(Float32x4(0, 0, 1, 1), 'blue');
  final purple = red.mix(blue);
  print('${purple.rgba.x} ${purple.rgba.y} ${purple.rgba.z} ${purple.rgba.w}');
  print(purple == Color(Float32x4(0.5, 0, 0.5, 1), null));
}
```

```text
0.5 0.0 0.5 1.0
true
```

## Values of values

A value class may hold other value classes. The compiler flattens them: a `Ray` of two `Vec2`s is four
doubles.

<!-- run: raya run -->
```raya
@pragma('raya:value')
final class Vec2 {
  const Vec2(this.x, this.y);
  final double x, y;
  Vec2 operator +(Vec2 o) => Vec2(x + o.x, y + o.y);
  Vec2 operator *(double s) => Vec2(x * s, y * s);
}

@pragma('raya:value')
final class Ray {
  const Ray(this.origin, this.direction);
  final Vec2 origin, direction;
  Ray step(double t) => Ray(origin + direction * t, direction);
}

void main() {
  var r = const Ray(Vec2(0, 0), Vec2(1, 2));
  for (var i = 0; i < 10; i++) {
    r = r.step(0.5);
  }
  print('${r.origin.x}, ${r.origin.y}');
}
```

```text
5.0, 10.0
```

In AOT code the loop above allocates nothing: the guarding test checks that no allocation is left in it.

## What the compiler does with them

You don't need this section to use value classes. It explains what to expect.

- **JIT (`raya run`)**: instances are ordinary objects. The checks and the generated `==`/`hashCode` apply,
  so behaviour is identical to AOT.
- **AOT (`raya compile exe`)**:
  - a value class's members are always inlined;
  - a variable that carries a value around a loop is split into one variable per field, so the fields live
    in registers;
  - when a value *escapes* (you store it in a list or map, pass it to code the compiler can't see, capture
    it in a closure, send it to another isolate), it is allocated right there, at the escape. If the escape
    is on a rare path, the common path still allocates nothing.

So it is always safe to put a value in a collection. You pay for the allocation only where you do it.

## `identical`

Like numbers, value-class instances have no stable identity:

- When the static type is the value class, `identical(a, b)` is compiled as `a == b`, so JIT and AOT agree.
  That is why the first example prints `true` for `identical(position, Vec2(3, -1))`.
- Through `Object` or `dynamic`, the result of `identical` is unspecified, as it is for numbers. Don't rely
  on it.

## Coming next: inline fields and `StructList`

> **Status:** merged into `main` after the 0.0.1 SDK (SP-005); not in a released SDK yet.

Today a value-class field inside an ordinary class is a reference to a separate object. The next step
stores it inline, one unboxed slot per scalar field, and adds `StructList<C>`, which stores value-class
elements contiguously in C layout so their bytes can go to native code without copying.

## See also

- [Records as values](records-as-values.md): records get the same treatment, without a declaration.
- [Data classes](data-classes.md): generated `==` and `copyWith` for classes that do need identity, or
  hold lists and maps.
