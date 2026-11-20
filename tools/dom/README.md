# tools/dom

Inputs of the generator that produced Raya's browser libraries (`raya:html`, `raya:svg`, `raya:web_audio`,
`raya:web_gl`, `raya:indexed_db`) from WebIDL: the IDL (`idl/`, `dom.json`, `docs.json`), the templates
(`templates/`) and the hand-written sources they include (`src/`).

The generator itself was 40 Python files (`dom.py`, `scripts/`, `new_scripts/`, `scripts/go.sh`). Riptide
removed them on 2026-11-19 (no Python anywhere in our toolchain): Raya takes no upstream releases, so the
generated libraries under `sdk/lib/` are maintained directly. They are in git history if the bindings ever need
regenerating, in which case the generator gets written in Raya.
