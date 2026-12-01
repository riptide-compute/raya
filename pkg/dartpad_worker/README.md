# Playground worker (`package:dartpad_worker`)

This package contains a worker intended to be compiled to wasm and run as a
_Web Worker_ in the browser by `package:dartpad`. This worker environment has
an in-memory file-system with DDC (the development JavaScript compiler), a
language server (LSP) and a package client.

This package is not intended to be published; the resulting binaries and
assets are what gets published (for example, to a CDN).

## Architecture
A browser playground built with `package:dartpad` consists of 3 components:
 * The _editor_, the main application, built using `package:dartpad`. This is
   where the UI, code editor, file browser, etc. live. You may also think of
   this as the main application that orchestrates everything else.
 * The _worker_, a development environment that runs in a _Web Worker_, launched
   using `package:dartpad`. This hosts an in-memory file-system, where you can
   run `raya get`, start a language server or compile Raya files with DDC. You
   can also think of this as your Raya SDK.
 * The _sandbox_, a sandboxed iframe, where Raya files compiled in the _worker_
   can be executed, with support for hot-reload, hot-restart and extraction of
   `console.log` and unhandled exceptions.

Communication between the components above is entirely async, and happens using
[JSON-RPC 2.0], though the APIs are encapsulated by `package:dartpad`, so users
do not have to manage RPC messages themselves. A user of `package:dartpad` gets
a convenient asynchronous API for talking to the worker and sandbox. But to
spawn a worker or sandbox, a user of `package:dartpad` must provide:
 * `assetBaseUrl`, the location of binaries and assets created from
   `pkg/dartpad_worker`.
 * `sdkLocation`, the location of the _playground SDK_ to use; this includes
   SDK files and runtime DDC modules to be used.

The `assetBaseUrl` should point to a location hosting the files from
`out/ReleaseX64/dartpad/` built with
`raya tools/build.ray -m release -a x64 dartpad` (see
[Building](../../docs/Building.md)).
This includes the wasm-compiled worker, auxiliary JS files for loading into a
_Web Worker_, the DDC module loader and the sandbox communication layer.
From the perspective of a user of `package:dartpad`, the `assetBaseUrl`
should simply point to a collection of files built from the Raya SDK repository.

The `sdkLocation` should point to the location of a _playground SDK_.
A _playground SDK_ is a folder that contains the following entrypoints:
 * `sdk.tar`, a bundle of files to be loaded into the in-memory filesystem of
   the worker, and,
 * `sdk.js`, a bundle of DDC modules to be loaded into the sandbox before we
   attempt to run anything.

A _playground SDK_ may contain additional assets and resources referenced from
`sdk.js` or loaded by the running application.

At the moment, `out/ReleaseX64/dartpad/` also contains a `dart/` folder that
works as a _playground SDK_ (`sdkLocation`) for a plain Raya environment.

From the perspective of a user of `package:dartpad`, the `sdkLocation` should
simply point to a collection of files built from the SDK repository.

In the future, a default value for `assetBaseUrl` may be hardcoded into
`package:dartpad`, along with a default `sdkLocation`. Framework authors
building on top of Raya may also want to publish their own _playground SDK_
with pre-compiled DDC modules. Exactly how to keep such an effort maintainable
is still to be decided.

[JSON-RPC 2.0]: https://www.jsonrpc.org/specification

## Testing
These tests require the assets to be built. Build them locally with:

```sh
raya tools/build.ray -m release -a x64 dartpad
```

Then run the tests locally with `raya test`; see `dart_test.yaml` for details
on the configuration.
