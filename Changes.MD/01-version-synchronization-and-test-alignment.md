# Change 01: Version Synchronization and Release Qualification Test Alignment

**Date:** December 19, 2026
**Author:** Noqeri Autonomous Compiler Maintenance Engineer (`EMN90909`)
**Component:** Test Suite & Release Qualification (`tests/version-track.test.mjs`, `tests/release-qualification.test.mjs`, `README.md`)

## Motivation
With the promotion of version `0.1.5.7`, historical test assertions in `tests/version-track.test.mjs`, `tests/release-qualification.test.mjs`, and documentation (`README.md`) were referencing `0.1.5.6`. This caused version tracking tests to fail when verifying active public language and toolchain release fields.

## Implementation Details
1. Updated `tests/version-track.test.mjs` to expect version `0.1.5.7` across CMake, headers, manifest (`project.nqon`), scripts, Android gradle, and documentation.
2. Updated `tests/release-qualification.test.mjs` report version validation from `0.1.5.6` to `0.1.5.7`.
3. Updated all occurrences in `README.md` to reflect `0.1.5.7`.

## Verification & Test Results
- `node tests/version-track.test.mjs`: PASSED (`1/1` test suites passed)
- `node tests/release-qualification.test.mjs`: PASSED (`2/2` test cases passed)
- CMake build and verification passes cleanly.
