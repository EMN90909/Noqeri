# Exported Noqeri package repositories

This directory is a source export of the standalone Noqeri package repositories into the Noqeri monorepo. The original repositories remain independent and are not forks or transfers.

Each package is kept under `Packages/Exported/<repository>/` so its manifest, source, tests, fixtures, and documentation remain traceable.

| Repository | Export path | Function |
|---|---|---|
| noqeri-http | `Packages/Exported/noqeri-http/` | HTTP client and server |
| noqeri-net | `Packages/Exported/noqeri-net/` | Networking and sockets |
| noqeri-url | `Packages/Exported/noqeri-url/` | URL processing |
| noqeri-json | `Packages/Exported/noqeri-json/` | JSON serialization |
| noqeri-regex | `Packages/Exported/noqeri-regex/` | Regular expressions |
| noqeri-bytes | `Packages/Exported/noqeri-bytes/` | Byte manipulation |
| noqeri-rand | `Packages/Exported/noqeri-rand/` | Random number generation |
| noqeri-crypto | `Packages/Exported/noqeri-crypto/` | Cryptography |
| noqeri-compress | `Packages/Exported/noqeri-compress/` | Compression |
| noqeri-sync | `Packages/Exported/noqeri-sync/` | Synchronization |
| noqeri-path | `Packages/Exported/noqeri-path/` | Path manipulation |
| noqeri-std-io | `Packages/Exported/noqeri-std-io/` | Standard input/output |
| noqeri-fs | `Packages/Exported/noqeri-fs/` | Filesystem operations |
| noqeri-log | `Packages/Exported/noqeri-log/` | Logging and tracing |
| noqeri-sqlite | `Packages/Exported/noqeri-sqlite/` | SQLite bindings |
| noqeri-test | `Packages/Exported/noqeri-test/` | Testing |
| noqeri-time | `Packages/Exported/noqeri-time/` | Time and timestamps |
| noqeri-std-env | `Packages/Exported/noqeri-std-env/` | Environment variables |

The export is a snapshot of the package source at the time of this commit. Future package work should be made in the standalone repository first, then synchronized here intentionally.
