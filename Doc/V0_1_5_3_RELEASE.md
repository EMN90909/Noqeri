# Noqeri v0.1.5.3 SDK release

v0.1.5.3 consolidates the compiler audit fixes and is the active SDK version.

Highlights:

- mature static capability checks: aggregate/list values are not implicitly
  `Copy`, and equality/copy constraints fail closed for unsupported ownership;
- readable owned collection syntax: `list<int>`, `push`, `size`,
  `remove_last`, `length` and `clear`, with lowercase `list<T>` kept separate
  from caller-owned `std/List<T>` descriptors;
- benchmark AOT entry-point isolation and checksum validation on every timed
  run;
- stale native-web/version gates removed and Nodule/Android version metadata
  advanced to 0.1.5.3;
- GitHub Actions distribution coverage for Linux, Windows, macOS, Android,
  FreeBSD and OpenBSD SDK targets.

The exact `v0.1.5.3` tag publishes a stable GitHub Release after every target
job, packaging test and integrity check passes. Main-branch builds retain the
`-platform-preview.<run>` naming so they cannot replace a stable release.

This remains a developer-preview language release: clang/lld-backed native
execution and production signing still depend on the target runner and its
toolchain.
