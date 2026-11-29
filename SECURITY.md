# Security policy

## Reporting a vulnerability

Please report security problems privately, never in a public issue or pull request. Either:

- use GitHub's [private vulnerability reporting](https://github.com/riptide-compute/raya/security/advisories/new), or
- email **samario@riptidecompute.com** with the subject "Raya security".

Include what is affected, how to reproduce it (the smallest `.ray` program or command that shows it), the impact
you expect, and the Raya version (`raya --version`).

## What happens next

- We acknowledge your report within three working days.
- We confirm the problem, agree a fix and a disclosure date with you, and keep you updated until it ships.
- We publish a GitHub security advisory with the fixed release, and credit you unless you'd rather we didn't.

If the problem also affects other projects, we coordinate the fix with them.

## Supported versions

Raya is young: security fixes go into the latest release. Please check the problem still happens on the latest
release, or on `main`, before reporting.

## Scope

In scope: the `raya` tool, the compiler, the runtime and VM, the core `raya:` libraries, and the SDK builds
published on this repository's [Releases](https://github.com/riptide-compute/raya/releases) page. Third-party
packages are maintained by their authors: please report problems to them directly.
