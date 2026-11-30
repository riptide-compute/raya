# Raya to wasm

`raya compile wasm` compiles a Raya program to a WebAssembly module that uses WasmGC (the garbage-collected
WebAssembly proposal). The output runs in current browsers, in Node.js and in d8. This page covers how to
compile, how to run the output, and what doesn't work on wasm yet.

- [Compile](#compile)
- [Run the output](#run-the-output)
- [Standalone modules](#standalone-modules)
- [Known limits](#known-limits)

## Compile

```sh
raya compile wasm bin/main.ray -o main.wasm
```

This writes two files: `main.wasm`, the module, and `main.mjs`, a small JavaScript file that loads it and
supplies the imports it needs (the JavaScript interop, strings, timers). Ship them together.

| Option | Effect |
|---|---|
| `-o`, `--output=<file>` | The module to write (default: next to the entry point, `.wasm`). |
| `-O0` … `-O4` | Optimization level (default `-O1`). Higher levels are smaller and faster but take longer. |
| `--[no-]source-maps` | Write a source map (`main.wasm.map`; on by default). |
| `--enable-asserts` | Keep `assert` statements. |
| `-D`, `--define=<key=value>` | A compile-time environment value. |

`raya compile wasm -h -v` lists the rest, including the options for the Raya to wasm compiler's phases.

## Run the output

The module needs a WasmGC-capable engine: Chrome or Edge 119+, Firefox 120+, Safari 18.2+, Node.js 22+,
or a current d8.

**Node.js.** Save this runner as `run_wasm.mjs` next to the output:

```js
import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

const [mjs, wasm] = process.argv.slice(2);
const module = await import(pathToFileURL(mjs).href);
const compiled = await module.compile(readFileSync(wasm));
(await compiled.instantiate({})).invokeMain();
```

```sh
node run_wasm.mjs main.mjs main.wasm
```

**Browser.** Serve `main.mjs` and `main.wasm` from the same place (any static file server; browsers don't
load modules from `file://`) and load them from a page:

```html
<script type="module">
  import {compileStreaming} from './main.mjs';
  const compiled = await compileStreaming(fetch('main.wasm'));
  (await compiled.instantiate({})).invokeMain();
</script>
```

**d8.** The SDK's test runner uses d8; with a d8 build of your own, run the module the same way as with
Node.js, through a runner that imports `main.mjs` and calls `compile`, `instantiate` and `invokeMain`.

## Standalone modules

`raya compile wasm --standalone` (experimental; shown with `-h -v`) writes a module without JavaScript
interop and without the `.mjs` file. It still imports a few Raya-specific host functions, so the embedder
must provide them, and they may change between Raya releases. Use the default (JavaScript-hosted) output
unless you are writing your own host.

## Known limits

Checked with the Raya 0.4.0 SDK.

| Limit | What happens | What to do |
|---|---|---|
| Value-class equality isn't generated on wasm | For a class marked `@pragma('raya:value')`, `==` compares identity on wasm: `Money(750) == Money(750)` is `false` in the browser and `true` on the VM. | Compare the fields yourself, or write `operator ==` and `hashCode` by hand, in code that must also run on wasm. |
| Programs that use `riptide_cas` produce an invalid module | The compiler emits a call whose parameter types don't match (`call param types must match`: `_I8List…firstWhere` calls `_isSqrt` with a boxed `int`; the same for 32- and 64-bit lists), and the engine rejects the module. | Run computer-algebra code on the VM or as a native executable for now. |

raya2js (`raya compile js`) has a different limit worth knowing when you choose a web target: its
integers are JavaScript numbers (53 bits of precision), so literals such as `2^53 + 1` are rejected and
`9007199254740992 + 1 == 9007199254740992`. Raya to wasm has exact 64-bit integers, as on the VM.

See also: [the `raya` command](cli.md#raya-compile).
