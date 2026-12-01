# Package `js_runtime`:

This package contains code that is shared between the Raya to JS compiler
(`raya compile js`, in `pkg/compiler`) and its runtime libraries.

*Important*: all code under the `lib/synced/` must be kept in sync with the
runtime at all times (in `sdk/lib/_internal/js_runtime/lib/synced`). The
`test/in_sync_test.ray` test verifies this.

