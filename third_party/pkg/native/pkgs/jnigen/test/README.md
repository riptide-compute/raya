## How to run tests?
#### One-time setup:
```
raya run jnigen:setup
```

#### Running tests
```sh
raya run tool/generate_runtime_tests.ray ## Regenerates runtime test files
raya test
```

Note: Tests fail if summarizer is not previously built and 2 tests try to build it concurrently. We have to address it using a lock file and exponential backoff (#43). Temporarily, run `raya run jnigen:setup` before running tests for the first time.
