# NQNX binary container

NQNX is the binary companion to NQON. F1 is the text parser, F2 is the
least-significant-bit-first packed reader, and G1 is the stable container
layout. NQNX is deliberately independent of the compiler and web runtime.

## Fixed layout

All integers are little-endian.

### 64-byte header

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | ASCII magic `NQNX` |
| 4 | 2 | format version (`1`) |
| 6 | 2 | header size (`64`) |
| 8 | 4 | feature flags |
| 12 | 2 | container kind |
| 14 | 2 | ABI version |
| 16 | 4 | schema identifier |
| 20 | 4 | section count |
| 24 | 8 | section directory offset |
| 32 | 8 | section directory bytes |
| 40 | 8 | payload offset |
| 48 | 8 | payload bytes |
| 56 | 8 | FNV-1a-64 payload hash (corruption detection only) |

The directory begins at byte 64. Each directory entry is exactly 32 bytes:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 2 | section kind |
| 2 | 2 | section flags |
| 4 | 4 | required alignment (power of two) |
| 8 | 8 | absolute section offset |
| 16 | 8 | section byte length |
| 24 | 8 | logical element count |

The payload begins after the directory, aligned to eight bytes. Sections may
have stronger alignment, but may not overlap, escape the declared payload or
point into the header/directory. Readers reject malformed bounds, unsupported
versions, bad alignment, duplicate/overlapping ranges and payload hash
mismatches before exposing a section.

FNV-1a-64 is intentionally a crc-class integrity check, not authentication.
It must not be reused for Nodules signatures, package provenance or any other
tamper-resistance claim. Signed Nodules require a separate cryptographic
signature and verification path.

## Reserved keystone sections

The first stable section kinds are:

| Kind | Meaning | Consumer pillar | Current status |
|---:|---|---|---|
| 1 | Tide stream/state data | Tide | Reserved format space only |
| 2 | Anchor identity/index data | Anchor | Reserved format space only |
| 3 | Weave relationship/edge data | Weave | Reserved format space only |
| 4 | Dynamic Precision descriptors | Dynamic Precision | Reserved format space only |
| 256+ | User/application sections | Application-defined | Caller-defined |

The corresponding header flags advertise the presence of the first four
sections. Their payload schemas evolve through `schemaId` and `abiVersion`,
not by changing the G1 header size. This is the keystone rule: Tide, Anchor,
Weave and Dynamic Precision can add typed sections without inventing four
incompatible container formats.

## APIs

The native implementation is header-only in `Include/noqeri/nqnx.hpp`:

- `NqonParser` parses the portable NQON grammar and rejects duplicate keys;
- `BitPackedReader` reads 0–64-bit fields with explicit payload bounds;
- `NqnxBuilder` creates canonical headers, directories and aligned sections;
- `NqnxReader` validates and exposes zero-copy section views.

The browser/Node reference is `Runtime/nqnx.mjs`. Both implementations use
the same byte offsets, section entry width, bit ordering and FNV-1a-64 check.

## Qualification boundary

The format and reader tests run locally without GitHub Actions. The §11
performance gate is separate: it performs two warmups and five timed runs,
reports medians, blocks regressions above 2%, and records a matrix D1 target of
at least 20% below the historical `0.008265s` median. LLVM AOT and CUDA remain
explicitly marked untested on hosts without `clang`/`nvcc`; a fail-closed
compiler path is not benchmark evidence.
