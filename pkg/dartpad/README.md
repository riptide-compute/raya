# Raya playground (`package:dartpad`)

`package:dartpad` is a library for building web applications that let users
prototype Raya code in the browser.

This package provides the functionality for running a Raya development
environment in the browser, by letting you launch and communicate with:
 * A **worker**, a _Web Worker_ compiled with Raya to wasm (`raya compile wasm`),
   featuring:
   * An in-memory file system,
   * The Raya language server (LSP),
   * DDC, the development JavaScript compiler,
   * A subset of `raya pub` commands for dependency resolution.
 * A **sandbox**, an isolated `iframe` containing bootstrap code necessary to:
   * Run, hot-reload and hot-restart DDC-compiled Raya code, and,
   * Proxy console output and _unhandled exceptions_ out of the iframe.

To build a custom playground, you launch the worker, connect the _language
server_ to your editor, compile code and tell the sandbox to run that code,
while presenting console output to the user.

## Assets

To launch a _Web Worker_, a pre-compiled `worker.wasm` and associated assets are
available inside `web/` in `package:dartpad`. You must extract and host these
files to provide an absolute URL for `DartPad.create`.

## Example

```raya
import 'package:dartpad/dartpad.ray';

Future<void> main() async {
  final dartpad = await DartPad.create(
    // Absolute URL for files in web/ folder of package:dartpad
    assetBaseUrl: Uri.base.resolve('web/'),
    sdkLocation: Uri.parse('dart/'), // relative to assetBaseUrl
  );

  final ws = await dartpad.createWorkspace();
  await ws.writeFileFromText(
    'main.ray',
    'void main() => print("hello world");',
  );
}
```

## Limitations
At the moment there is no support for:

 * Build hooks,
 * Code generation with `build_runner`.

Some of these features may be supported in the future.
