This package provides a client interface around the frontend_server compiler
which ships with the Raya SDK.

## SDK Versioning Policy

This package keeps a relatively tight version constraint on the SDK to allow for
breaking changes in the frontend_server binary itself.

Specifically, releases of this package will have an upper bound of less than the
next _minor_ (middle) version number of the latest stable SDK. There are no
requirements for the lower bound (other than the package must pass tests on that
SDK).

The effect of this policy is that breaking changes will be allowed to the
frontend_server binary, but only in _minor_ SDK version releases.

**Note**: This also means that when a new stable SDK is released, this package
will also need a new version published to the package registry before users can
get a valid version solve.

### Working with dev SDK releases

By default, when you run `raya get` or `raya pub upgrade`, a constraint like
`<2.9.0` will actually allow dev releases of `2.9.0` if the current SDK is a dev
release. It emits a warning when it does this, but will happily allow it.

- This means that versions that explicitly allow dev releases don't have to be
  published. If a dev release does break this package, a patch release can
  follow.

If this package needs to depend on some new feature from a dev release, the min
sdk constraint should be bumped to that version but the max sdk constraint
should _not_ be changed. So for example there will be constraints like
`>=2.9.0-dev.1 <2.9.0`.
