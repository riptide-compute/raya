
## `tool/validate_lib.ray`

This tool ensures that we don't commit `.ray` source files into the `lib/`
directory; it's automatically run by the CI. To run manually:

```shell
raya run tool/validate_lib.ray
```

## `tool/gen_docs.ray`

This tool regenerates the lists of core and recommended lints into the package's
`README.md` file. To use it, run:

```shell
raya run tool/gen_docs.ray
```

It can also validate that the readme file is up-to-date. It's automatically
run by the CI; to run it manually:

```shell
raya run tool/gen_docs.ray --verify
```
