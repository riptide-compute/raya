# Raya Tooling Daemon

The server implementation of the Raya Tooling Daemon (DTD). It is run by the
Raya SDK's own tooling and lets those tools communicate with each other.

For details on the protocol used to communicate with the Raya Tooling Daemon see
[The DTD Protocol](./dtd_protocol.md).

## Running the Raya Tooling Daemon

### Compiled version

To run the tooling daemon compiled into the Raya SDK:

1. Build the Raya SDK with `tool/raya_build.sh` (see [Building](../../docs/Building.md)).
2. Run `raya tooling-daemon`, using the `raya` binary from the SDK you just
   built in step 1.

### Testing changes locally

To quickly test changes to the tooling daemon, start it by running:

```bash
raya run bin/dtd.ray
```

## Running tests

To run the tests under the `test/` directory, run `raya test test/`.

However, if you are testing changes that span `pkg/dtd` and `pkg/dtd_impl`,
you'll need to build the Raya SDK, and then use the built `raya` executable to
run the tests:

1. Build the Raya SDK: `tool/raya_build.sh`
2. Run the tests with the built SDK, for example on an Apple silicon Mac:
   `xcodebuild/ReleaseARM64/dart-sdk/bin/raya test test/` (the build script
   prints the exact SDK path).
