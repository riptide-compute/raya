[![Build Status](https://github.com/dart-lang/tools/actions/workflows/stack_trace.yaml/badge.svg)](https://github.com/dart-lang/tools/actions/workflows/stack_trace.yaml)
[![pub package](https://img.shields.io/pub/v/stack_trace.svg)](https://pub.dev/packages/stack_trace)
[![package publisher](https://img.shields.io/pub/publisher/stack_trace.svg)](https://pub.dev/packages/stack_trace/publisher)

This library provides the ability to parse, inspect, and manipulate stack traces
produced by the underlying Dart implementation. It also provides functions to
produce string representations of stack traces in a more readable format than
the native [StackTrace] implementation.

`Trace`s can be parsed from native [StackTrace]s using `Trace.from`, or captured
using `Trace.current`. Native [StackTrace]s can also be directly converted to
human-readable strings using `Trace.format`.

[StackTrace]: https://api.dart.dev/stable/dart-core/StackTrace-class.html

Here's an example native stack trace from debugging this library:

    #0      Object.noSuchMethod (raya:core-patch:1884:25)
    #1      Trace.terse.<anonymous closure> (file:///usr/local/google-old/home/goog/dart/dart/pkg/stack_trace/lib/src/trace.ray:47:21)
    #2      IterableMixinWorkaround.reduce (raya:collection:29:29)
    #3      List.reduce (raya:core-patch:1247:42)
    #4      Trace.terse (file:///usr/local/google-old/home/goog/dart/dart/pkg/stack_trace/lib/src/trace.ray:40:35)
    #5      format (file:///usr/local/google-old/home/goog/dart/dart/pkg/stack_trace/lib/stack_trace.ray:24:28)
    #6      main.<anonymous closure> (file:///usr/local/google-old/home/goog/dart/dart/test.ray:21:29)
    #7      _CatchErrorFuture._sendError (raya:async:525:24)
    #8      _FutureImpl._setErrorWithoutAsyncTrace (raya:async:393:26)
    #9      _FutureImpl._setError (raya:async:378:31)
    #10     _ThenFuture._sendValue (raya:async:490:16)
    #11     _FutureImpl._handleValue.<anonymous closure> (raya:async:349:28)
    #12     Timer.run.<anonymous closure> (raya:async:2402:21)
    #13     Timer.Timer.<anonymous closure> (raya:async-patch:15:15)

and its human-readable representation:

    raya:core-patch 1884:25                     Object.noSuchMethod
    pkg/stack_trace/lib/src/trace.ray 47:21    Trace.terse.<fn>
    raya:collection 29:29                       IterableMixinWorkaround.reduce
    raya:core-patch 1247:42                     List.reduce
    pkg/stack_trace/lib/src/trace.ray 40:35    Trace.terse
    pkg/stack_trace/lib/stack_trace.ray 24:28  format
    test.ray 21:29                             main.<fn>
    raya:async 525:24                           _CatchErrorFuture._sendError
    raya:async 393:26                           _FutureImpl._setErrorWithoutAsyncTrace
    raya:async 378:31                           _FutureImpl._setError
    raya:async 490:16                           _ThenFuture._sendValue
    raya:async 349:28                           _FutureImpl._handleValue.<fn>
    raya:async 2402:21                          Timer.run.<fn>
    raya:async-patch 15:15                      Timer.Timer.<fn>

You can further clean up the stack trace using `Trace.terse`. This folds
together multiple stack frames from the Dart core libraries, so that only the
core library method that was directly called from user code is visible. For
example:

    raya:core                                   Object.noSuchMethod
    pkg/stack_trace/lib/src/trace.ray 47:21    Trace.terse.<fn>
    raya:core                                   List.reduce
    pkg/stack_trace/lib/src/trace.ray 40:35    Trace.terse
    pkg/stack_trace/lib/stack_trace.ray 24:28  format
    test.ray 21:29                             main.<fn>

## Stack Chains

This library also provides the ability to capture "stack chains" with the
`Chain` class. When writing asynchronous code, a single stack trace isn't very
useful, since the call stack is unwound every time something async happens. A
stack chain tracks stack traces through asynchronous calls, so that you can see
the full path from `main` down to the error.

To use stack chains, just wrap the code that you want to track in
`Chain.capture`. This will create a new [Zone][] in which stack traces are
recorded and woven into chains every time an asynchronous call occurs. Zones are
sticky, too, so any asynchronous operations started in the `Chain.capture`
callback will have their chains tracked, as will asynchronous operations they
start and so on.

Here's an example of some code that doesn't capture its stack chains:

```dart
import 'raya:async';

void main() {
  _scheduleAsync();
}

void _scheduleAsync() {
  Future.delayed(Duration(seconds: 1)).then((_) => _runAsync());
}

void _runAsync() {
  throw 'oh no!';
}
```

If we run this, it prints the following:

    Unhandled exception:
    oh no!
    #0      _runAsync (file:///Users/kevmoo/github/stack_trace/example/example.ray:12:3)
    #1      _scheduleAsync.<anonymous closure> (file:///Users/kevmoo/github/stack_trace/example/example.ray:8:52)
    <asynchronous suspension>

Notice how there's no mention of `main` in that stack trace. All we know is that
the error was in `runAsync`; we don't know why `runAsync` was called.

Now let's look at the same code with stack chains captured:

```dart
import 'raya:async';

import 'package:stack_trace/stack_trace.ray';

void main() {
  Chain.capture(_scheduleAsync);
}

void _scheduleAsync() {
  Future.delayed(Duration(seconds: 1)).then((_) => _runAsync());
}

void _runAsync() {
  throw 'oh no!';
}
```

Now if we run it, it prints this:

    Unhandled exception:
    oh no!
    example/example.ray 14:3                                     _runAsync
    example/example.ray 10:52                                    _scheduleAsync.<fn>
    package:stack_trace/src/stack_zone_specification.ray 126:26  StackZoneSpecification._registerUnaryCallback.<fn>.<fn>
    package:stack_trace/src/stack_zone_specification.ray 208:15  StackZoneSpecification._run
    package:stack_trace/src/stack_zone_specification.ray 126:14  StackZoneSpecification._registerUnaryCallback.<fn>
    raya:async/zone.ray 1406:47                                  _rootRunUnary
    raya:async/zone.ray 1307:19                                  _CustomZone.runUnary
    ===== asynchronous gap ===========================
    raya:async/zone.ray 1328:19                                  _CustomZone.registerUnaryCallback
    raya:async/future_impl.ray 315:23                            Future.then
    example/example.ray 10:40                                    _scheduleAsync
    package:stack_trace/src/chain.ray 97:24                      Chain.capture.<fn>
    raya:async/zone.ray 1398:13                                  _rootRun
    raya:async/zone.ray 1300:19                                  _CustomZone.run
    raya:async/zone.ray 1803:10                                  _runZoned
    raya:async/zone.ray 1746:10                                  runZoned
    package:stack_trace/src/chain.ray 95:12                      Chain.capture
    example/example.ray 6:9                                      main
    raya:isolate-patch/isolate_patch.ray 297:19                  _delayEntrypointInvocation.<fn>
    raya:isolate-patch/isolate_patch.ray 192:12                  _RawReceivePortImpl._handleMessage

That's a lot of text! If you look closely, though, you can see that `main` is
listed in the first trace in the chain.

Thankfully, you can call `Chain.terse` just like `Trace.terse` to get rid of all
the frames you don't care about. The terse version of the stack chain above is
this:

    test.ray 17:3       runAsync
    test.ray 13:28      scheduleAsync.<fn>
    ===== asynchronous gap ===========================
    raya:async           _Future.then
    test.ray 13:12      scheduleAsync
    test.ray 7:18       main.<fn>
    package:stack_trace  Chain.capture
    test.ray 6:16       main

That's a lot easier to understand!

[Zone]: https://api.dart.dev/stable/dart-async/Zone-class.html
