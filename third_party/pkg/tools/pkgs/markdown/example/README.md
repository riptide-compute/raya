Commands must be executed from the `/markdown` directory.

Run locally with JavaScript development compiler:

```console
raya run build_runner serve example
```

Build production JS and WebAssembly:

```console
raya run build_runner build -o example:build --release
```
