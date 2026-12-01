# Noqeri package distribution

The 167 library source modules under Lib/ remain part of the core repository.
Published external packages use their upstream repositories (see
external-nodules.lock.json) and immutable, SHA-256-pinned Nodules releases.
The lock records registry-declared source provenance, not an independent
attestation that the archive was built from a particular upstream commit.

    scripts/release/build-nodules-suite.sh
    scripts/release/build-nodules-suite.sh --all
    scripts/release/build-nodules-suite.sh --all --offline

The default stages the historical 13-package distribution suite from the
pinned public registry commit. --all stages all 27 indexed packages.
NOQERI_NODULE_OUT controls the output directory. A valid local archive is
reused; missing or corrupt archives fail in offline mode. No package code is
executed. Do not hand-edit a digest to make a download pass.

The older local package sources are retained for compatibility and explicit
development builds (scripts/release/build-nodules-suite.sh --local).
They are not the default distribution source. Local development archives
must not be published under an existing immutable release identity.

## Canonical ecosystem names

The external package repositories are being migrated to short, stable names:

| Legacy repository | Canonical repository | Package coordinate |
| --- | --- | --- |
| `noqeri-http` | `Dhow` | `noqeri/dhow` |
| `noqeri-net` | `Sock` | `noqeri/sock` |
| `noqeri-url` | `Loc` | `noqeri/loc` |
| `noqeri-json` | `Jot` | `noqeri/jot` |
| `noqeri-regex` | `Rex` | `noqeri/rex` |
| `noqeri-bytes` | `Octet` | `noqeri/octet` |
| `noqeri-rand` | `Entropy` | `noqeri/entropy` |
| `noqeri-crypto` | `Cipher` | `noqeri/cipher` |
| `noqeri-compress` | `Deflate` | `noqeri/deflate` |
| `noqeri-sync` | `Mutex` | `noqeri/mutex` |
| `noqeri-path` | `Path` | `noqeri/path` |
| `noqeri-std-io` | `Stdio` | `noqeri/stdio` |
| `noqeri-fs` | `Inode` | `noqeri/inode` |
| `noqeri-log` | `Trace` | `noqeri/trace` |
| `noqeri-sqlite` | `Lite` | `noqeri/lite` |
| `noqeri-test` | `Assert` | `noqeri/assert` |
| `noqeri-time` | `Epoch` | `noqeri/epoch` |
| `noqeri-std-env` | `Env` | `noqeri/env` |

Each package remains portable and uses caller-owned buffers. The canonical
source APIs are additive aliases, so existing `http*`, `net*`, `json*` and
similar code can migrate without a flag day.

## One executable runtime check

The compiler's single-binary path is exercised by:

```sh
NOQERI_BIN=./build/noqeri NOQERI_BACKEND=llvm scripts/release/verify-ecosystem-single-binary.sh
```

This runs `check`, emits a native executable with Loom static linking, and
executes the result. On hosts without clang/LLVM, set `NOQERI_BACKEND=c` to
exercise the qualified portable-C fallback; the script never silently changes
backend. The package archives themselves are then produced with `noqeri pkg
pack`; publishing is a separate authenticated registry operation.

For a Gcore CDN mirroring the same distribution/ paths, set
NOQERI_NODULE_ARCHIVE_BASE to the HTTPS CDN base (with the pinned content
available under distribution/). Downloads still require the pinned digest.
The native SDK also supports NOQERI_REGISTRY_ARCHIVE_BASE for distribution/
archive paths; API-relative download routes use the API origin.
No live CDN is provisioned by this change. Keep private publish endpoints,
authorization, personalized responses and private objects outside the CDN.

Applications declare dependencies using project.nqon and import package
coordinates, not mutable GitHub branches. The compiler, native SDK and
bootstrap remain independent of network availability. This change routes
release staging, not every native backend's automatic package linkage.
