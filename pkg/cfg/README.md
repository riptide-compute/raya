This package defines a control flow graph (CFG) intermediate representation of
Raya programs and optimization passes performed on the CFG.

This package is intended to be used only by the Raya compiler(s) in the Raya SDK.

Structure of the package:
```text
  front_end/  # Translation from kernel AST to CFG.
  ir/         # CFG/SSA IR and computation of its properties.
  passes/     # Optimization passes.
  utils/      # General-purpose utilities.
```

## Status: experimental

**NOTE**: This package is currently experimental and not published or
included in the SDK.

Do not take a dependency on this package unless you are prepared for
breaking changes and possibly removal of this code at any point in time.
