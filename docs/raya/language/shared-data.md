# Shared data

> **Status:** in `main` (patch SP-003 in [RAYA_PATCHES.md](../../../RAYA_PATCHES.md)) and in the 0.0.1 SDK.
> Behind the VM flag `--experimental-shared-data`: `raya --experimental-shared-data run main.ray`. The
> feature is experimental upstream, where it is allowed only on the dev and main channels; Raya allows
> it on every build.

Isolates are Raya's threads, and by design they share nothing: each has its own heap, and they talk by
sending messages. Shared data lets you mark a top-level or static field as **one field for the whole
process**, seen by every isolate, and gives you a mutex and a condition variable to coordinate access.

- [Why](#why)
- [Share a field](#share-a-field)
- [What can be shared](#what-can-be-shared)
- [Mutex and ConditionVariable](#mutex-and-conditionvariable)
- [Rules and errors](#rules-and-errors)
- [Compiled executables](#compiled-executables)
- [When to use it](#when-to-use-it)

## Why

Without shared data, every isolate gets its own copy of every static field. This program starts four
isolates that each add 1000 to a counter, and the main isolate still sees 0, because each isolate changed
its own copy:

<!-- run: raya run -->
```raya
import 'raya:isolate';
import 'raya:typed_data';

final Int64List hits = Int64List(1);

Future<void> main() async {
  await Future.wait([
    for (var i = 0; i < 4; i++) Isolate.run(() => hits[0] += 1000),
  ]);
  print('hits: ${hits[0]}');
}
```

```text
hits: 0
```

The usual fix is message passing: each isolate sends its result back, and one isolate adds them up. That
is the right design most of the time. It stops working well when the data is large (a lookup table, an
image, a model's weights) and every isolate needs to read it, because each message copies it, or when
many isolates update one structure often, because every update becomes a round trip.

## Share a field

Mark the field with `@pragma('vm:shared')` and run with the flag. Now there is one counter, and a
`Mutex` makes the increments safe:

<!-- run: raya --experimental-shared-data run -->
```raya
import 'raya:concurrent';
import 'raya:isolate';
import 'raya:typed_data';

// One counter and one lock for the whole process, not one per isolate.
@pragma('vm:shared')
final Int64List hits = Int64List(1);

@pragma('vm:shared')
final Mutex lock = Mutex();

void work(int n) {
  for (var i = 0; i < n; i++) {
    lock.runLocked(() => hits[0]++);
  }
}

Future<void> main() async {
  await Future.wait([
    for (var i = 0; i < 4; i++) Isolate.run(() => work(100000)),
  ]);
  print('hits: ${hits[0]}');
}
```

```text
hits: 400000
```

Without `lock.runLocked`, two isolates can read the same old value and both write it back plus one, and
some increments are lost.

## What can be shared

The field itself must be `final`. What it points to must be one of:

- an immutable value: numbers, `bool`, strings, `null`, and `const` lists, maps and sets;
- typed data (`Int64List`, `Float64List`, `Uint8List`, ...): its elements can change, and every isolate
  sees the change;
- a `Mutex` or `ConditionVariable` from `raya:concurrent`.

<!-- run: raya --experimental-shared-data run -->
```raya
import 'raya:isolate';
import 'raya:typed_data';

@pragma('vm:shared')
final String name = 'raya';

@pragma('vm:shared')
final List<int> table = const [1, 2, 3];

@pragma('vm:shared')
final Float64List data = Float64List(4);

Future<void> main() async {
  await Isolate.run(() {
    data[0] = 1.5;
    print('$name $table');
  });
  print(data[0]);
}
```

```text
raya [1, 2, 3]
1.5
```

Ordinary objects (a growable `List`, a `Map` literal that isn't `const`, an instance of your class) can't
be shared: the VM's garbage collector manages them per isolate. Share their data as typed data instead, or
keep them in one isolate and send messages.

## Mutex and ConditionVariable

`raya:concurrent` has two classes:

| Class | Member | What it does |
|---|---|---|
| `Mutex` | `R runLocked<R>(R Function() action)` | Takes the lock, runs `action`, releases the lock, returns `action`'s result. |
| `ConditionVariable` | `wait(Mutex mutex, [int timeout = 0])` | Releases `mutex` (which you must hold) and blocks until notified, or until `timeout` milliseconds pass (0: no timeout). |
| | `notify()` | Wakes at least one waiting thread. |
| | `notifyAll()` | Wakes every waiting thread. |

`runLocked` takes a synchronous function. Don't `await` inside it: the lock would be held across the gap.

A condition variable lets an isolate wait for something without spinning. Here one isolate produces three
numbers through a one-value slot and another consumes them:

<!-- run: raya --experimental-shared-data run -->
```raya
import 'raya:concurrent';
import 'raya:isolate';
import 'raya:typed_data';

// slot[0]: 1 when a value is waiting; slot[1]: the value.
@pragma('vm:shared')
final Int64List slot = Int64List(2);

@pragma('vm:shared')
final Mutex lock = Mutex();

@pragma('vm:shared')
final ConditionVariable changed = ConditionVariable();

void producer() {
  for (var i = 1; i <= 3; i++) {
    lock.runLocked(() {
      while (slot[0] == 1) {
        changed.wait(lock);
      }
      slot[1] = i * i;
      slot[0] = 1;
      changed.notifyAll();
    });
  }
}

int consumeOne() => lock.runLocked(() {
  while (slot[0] == 0) {
    changed.wait(lock);
  }
  slot[0] = 0;
  changed.notifyAll();
  return slot[1];
});

Future<void> main() async {
  final done = Isolate.run(producer);
  final got = await Isolate.run(() => [consumeOne(), consumeOne(), consumeOne()]);
  await done;
  print(got);
}
```

```text
[1, 4, 9]
```

Always wait in a `while` loop that re-checks the condition: a thread can wake up without the condition
being true.

## Rules and errors

A shared field must be `final` and not `late`. Anything else is a compile-time error:

<!-- run: raya --experimental-shared-data run -->
<!-- file: notfinal.ray -->
<!-- expect-exit: 254 -->
```raya
@pragma('vm:shared')
int count = 0;

void main() {
  count++;
  print(count);
}
```

```text
notfinal.ray:2:5: Error: Shared fields must be final non-late.
Add the 'final' modifier to this field, and remove 'late' modifier from this field.
int count = 0;
    ^
```

A value that can't be shared is an error when the field is first read, with exit code 255:

<!-- run: raya --experimental-shared-data run -->
<!-- output: partial -->
<!-- file: growable.ray -->
<!-- expect-exit: 255 -->
```raya
import 'raya:isolate';

@pragma('vm:shared')
final List<int> items = [];

Future<void> main() async {
  await Isolate.run(() => items.add(1));
  print(items);
}
```

```text
Unhandled exception:
Invalid argument(s): Only trivially-immutable values are allowed: Instance(length:0) of '_GrowableList'.
```

Forgetting the VM flag stops the VM before your program starts, with an error that names the flag (exit
code 254):

```text
error: file:///home/me/counter/bin/main.ray imports raya:concurrent, which needs the VM flag --experimental-shared-data. Run: raya --experimental-shared-data run <file>
```

`@pragma('vm:shared')` without the flag says the same: `@pragma('vm:shared') in <library>, which needs the VM
flag --experimental-shared-data`. (SDKs before 0.4.1 stopped with a crash report: "Encountered raya:concurrent when
functionality is disabled. Pass --experimental-shared-data".)

Put the flag before `run`: `raya --experimental-shared-data run main.ray`.

## Compiled executables

On the 0.0.1 SDK, `raya compile exe` doesn't support shared data out of the box. A plain compile stops
with the same error (exit code 254), because the flag has to reach the
AOT compiler. Passing it there produces an executable, but that executable refuses to start, because the
runtime inside it has shared data turned off:

```sh
raya compile exe --extra-gen-snapshot-options=--experimental-shared-data main.ray -o counter
./counter
```

```text
Snapshot not compatible with the current VM configuration: the snapshot requires 'product no-asan no-msan no-tsan shared_data no-code_comments no-dwarf_stack_traces arm64 macos no-compressed-pointers' but the VM has 'product no-asan no-msan no-tsan no-shared_data no-code_comments no-dwarf_stack_traces arm64 macos no-compressed-pointers'
```

The runtime also reads extra VM flags from an environment variable (its name is in
`runtime/bin/main_options.cc`). Putting `--experimental-shared-data` in that variable before running
`./counter` makes it start and print `hits: 400000`.

Treat that as a workaround for experiments, not something to ship: whoever runs the program has to set
the variable. Until compiled executables support the flag directly, use shared data in programs you run
with `raya run`.

## When to use it

- **Use message passing first.** It can't race, and `Isolate.run` makes it short.
- **Use shared data** for large read-mostly data every isolate needs (fill a typed-data table once, then
  let every isolate read it with no copying), and for counters or buffers many isolates update.
- **Keep the locked sections short**, and never `await` inside one.
- **Remember that it is experimental upstream.** The API (`vm:shared`, `raya:concurrent`) may change when
  upstream changes it. Raya keeps whatever upstream decides, so code you write now may need edits later.

## See also

- [Experiments and VM flags](../tools/experiments.md#shared-data)
- [Migrating existing code](../migrating.md#shared-data-works-on-stable-builds)
