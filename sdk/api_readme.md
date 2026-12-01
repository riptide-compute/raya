# Raya API reference

This is the API reference for Raya's core libraries, generated from the SDK source. They include:

  * `raya:core`: strings, numbers, collections, errors, dates and URIs.
  * `raya:io`: files, sockets, HTTP and processes, for programs that don't run on the web.
  * `raya:async`: futures, streams and zones.
  * `raya:typed_data`: lists of fixed-size numbers and SIMD types.
  * `raya:concurrent`: data shared between isolates.
  * `raya:ffi`: calling C, and being called from C.
  * `raya:js_interop`: a sound type hierarchy and helpers for calling JavaScript.

Every library except `raya:core` is imported before use:

```raya
import 'raya:math';
```

## Learn Raya

The [Raya documentation](https://github.com/riptide-compute/raya/tree/main/docs/raya) covers getting started,
the language (value classes, data classes, shared data), performance, exact maths, the `raya` tool and packages.

This reference is generated from the SDK source at
[riptide-compute/raya](https://github.com/riptide-compute/raya). To report a problem or improve it, see
[Contributing](https://github.com/riptide-compute/raya/blob/main/CONTRIBUTING.md).
