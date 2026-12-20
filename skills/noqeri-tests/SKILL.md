---
name: noqeri-tests
description: Add and run trustworthy Noqeri compiler, runtime, backend and qualification tests.
license: repository
---

# Noqeri testing

Read `AGENTS.md`, the nearest test, its CMake target and the implementation it exercises.

Baseline:

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

Run focused tests first, then the broader suite. Add acceptance and rejection/regression cases for language or safety changes. Keep reference and native results separate.

Evidence requires the current build, a successful exit and assertions checking the behavior under discussion. Source inspection, generated files or skipped tests are not passing qualification. Never hide failures with broad skips, relaxed assertions or unexplained golden-file changes.

