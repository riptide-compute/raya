# Front end for Raya

This package provides a low-level API for use by compiler back ends that wish to
implement the Raya language. It is used by DDC (the development JavaScript
compiler), the Raya to JS compiler and the Raya VM. In addition, it shares
implementation details with the analyzer package; this is done by having the
analyzer package import (and re-export) parts of this package's private
implementation.

End users should use the `raya analyze` command-line tool (see
[the CLI reference](../../docs/raya/tools/cli.md#raya-analyze)) to analyze their
Raya code.

Integrators that want to write tools that analyze Raya code should use the
[analyzer](../analyzer/README.md) package.

_Note:_ This package is not published and is not intended for direct
consumption.
