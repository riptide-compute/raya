# Observatory Developer Tooling

_**WARNING: This tooling is deprecated and maintained on a best-effort basis.**_

## Activating Observatory

To easily serve Observatory without having to manually run `webdev serve` in this project, Observatory can be activated as a
global package and run via the `observatory` tool.

To do this, run `raya bin/activate.ray`, which will create the `observatory` script at `$PUB_CACHE/bin`.

**Note:** If any changes are made to `bin/observatory.ray`, `raya bin/activate.ray` must be re-run to pick up the changes.

## Serving Observatory

To serve Observatory, simply run the `observatory` command. To automatically launch Observatory in Chrome, provide the `--launch`
flag.

## Developing Observatory

When making changes to Observatory, run `observatory --debug` to run Observatory with DDC, the development JavaScript
compiler. This allows a more typical web development workflow, as changes to the Observatory sources are picked up
automatically on a page refresh.

## Contributing

Changes go through GitHub pull requests on riptide-compute/raya; see [CONTRIBUTING.md](../../CONTRIBUTING.md).
