# Tests

Tests of the language, the core `raya:` libraries, the compilers and the tools. Run them with `tools/test.py`
(for example `./tools/test.py -m release language/raya_data_classes`); see [docs/Testing.md](../docs/Testing.md).

Raya's own guarding tests are named `raya_*` and listed per patch in [RAYA_PATCHES.md](../RAYA_PATCHES.md);
`tool/raya_gate.sh` runs all of them.
