# raya_sources

The build hook protocol extension for **hook-generated Raya libraries** (Raya
patch SP-026, `RAYA_PATCHES.md`). Raya's own package, not vendored from
upstream.

A build hook that depends on this package can write Raya libraries and declare
them as part of its package. Every Raya tool then sees them: the analyzer (CLI
and IDE), the front end in every mode (`raya run/test/compile`, the
frontend_server behind hot reload), and the Evelyn tool. `package:<pkg>/<path>`
and relative imports from the package's `lib/` reach them, but they are never
committed and never live in `lib/`.

```dart
import 'raya:io';

import 'package:hooks/hooks.ray';
import 'package:raya_sources/raya_sources.ray';

void main(List<String> args) async {
  await build(args, (input, output) async {
    if (input.config.buildRayaSources) {
      final file = input.outputDirectoryShared.resolve('bindings.g.ray');
      await File.fromUri(file).writeAsString(generate());
      output.assets.rayaSources.add(
        RayaSource(path: 'src/bindings.g.ray', file: file),
      );
      output.dependencies.add(input.packageRoot.resolve('bindings.idl'));
    }
    if (input.config.buildCodeAssets) {
      // Native work, as before.
    }
  });
}
```

## How it runs

- **The sources pass.** `hooks_runner`'s `NativeAssetsBuildRunner.buildRayaSources`
  runs the build hook of every package that has one and depends on
  `raya_sources`, with this extension only: `buildRayaSources` is `true` and no
  other asset type is set (no OS, architecture or link mode), so there is one
  cache entry per package (`.raya_tool/hooks_runner/shared/<pkg>/raya_sources/`).
  An unchanged package costs a few file reads and no hook process. Native builds
  see `buildRayaSources == false`.
- **Where the files go.** Each declared file is copied to
  `.raya_tool/raya_generated/<pkg>/<path>` only when its bytes changed, files
  no longer declared are deleted, the list is written to
  `.raya_tool/raya_generated/index.json`, and the package's `rayaGenerated`
  entry in `package_config.json` is updated in place when the list changes.
  `raya pub get` keeps that entry.
- **Who runs it.** `raya pub get` (workspace members and path dependencies),
  `raya analyze`, `raya run`, `raya test`, `raya compile`, `raya build`, and
  `raya hooks sources [--watch]`. A failing hook fails the command, and the last
  good generated files stay.

## Rules (checked by the validator)

- `path` is relative to `lib/`, POSIX, has no empty, `.` or `..` segment, ends
  in `.ray`, and is declared once.
- `file` is absolute and exists.
- Sources belong to the hook's own package; they can't be routed to another
  hook.
- A declared path that also exists in `lib/` fails the pass ("hook output
  `src/x.g.ray` collides with `lib/src/x.g.ray`: delete the committed copy").

Stock Dart ignores the `rayaGenerated` field, so a package that imports
generated libraries needs Raya, like one that uses `data class`.
