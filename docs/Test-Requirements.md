# Test requirements

Raya has several tools, compilers and runtimes, and they must all be tested thoroughly. We also want to reuse
tests across as many of them as we can. The difficulty is that these tools sometimes behave differently on
purpose. For example:

```raya
main() {
  Expect.notEquals(1.0, 1);
}
```

On the web, all numbers are JavaScript numbers, which don't distinguish an integer from a floating-point
number with the same value. So with Raya to JS and the development JS compiler this test "fails", but that is
the intended behavior, not a bug in the tool.

Behavior can also differ between configurations of one tool. A test of `assert()` has a different outcome in
debug and release mode. So we need a way to say which tests are meaningful for which configurations.

Some of this is expressed in [status files](Status-files.md), with entries that mark tests `SkipByDesign` on
some configurations ("this test specifies behavior that doesn't apply to this configuration, so don't run
it"). The better way is **requirements**, which live in the test itself.

## Requirements

A test can have a comment line starting with `Requirements=` followed by a comma-separated list of features.
Each feature is something a configuration may or may not support. For example, a test of the JIT's tiering
says:

```raya
// Requirements=jit
```

For any configuration, the test runner knows which features it supports. If a test requires a feature the
configuration doesn't support, the test is skipped.

The features are defined in [`pkg/test_runner/lib/src/feature.ray`](../pkg/test_runner/lib/src/feature.ray).
Among them:

- `jit`: runs on the JIT VM (`raya:mirrors`, loading code at run time, the JIT's tiering). A test whose subject
  only exists in the JIT says so with `Requirements=jit` instead of a status-file skip for AOT.
- `asan` and `tsan`: an AddressSanitizer or ThreadSanitizer build (`--sanitizer=asan` / `--sanitizer=tsan`).
  See [Debugging the VM with AddressSanitizer](Debugging-the-VM-with-AddressSanitizer.md).
- `js-numbers` and `native-numbers`: JavaScript or native number semantics.
- `checked-explicit-casts`, `checked-implicit-downcasts`, `checked-parameters` and `readable-type-strings`.
