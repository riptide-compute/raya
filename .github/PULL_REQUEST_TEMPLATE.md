## What this changes and why

<!-- One or two sentences. Link the issue it fixes, for example "Fixes #123". -->

## How it was tested

<!-- The guarding test you added or extended, and the commands you ran. -->

## Checklist

- [ ] The change ships with the test that guards it.
- [ ] New Raya patches have a row in `RAYA_PATCHES.md` (id, files, guarding test).
- [ ] `tool/raya_gate.sh` passes (see docs/Testing.md, "The gate").
- [ ] `python3 tool/raya_repo_check.py` passes.
- [ ] `tool/raya_docs_check.sh` passes if docs or samples changed.
- [ ] `raya format` was run on changed Raya code.
