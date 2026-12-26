# 28 — Pure-Noqeri REV Crypto/Ring, CFG Loom/Leash, Affine Swarm, Standalone SHLite & Loop Alignment

## Compiler & Runtime Upgrades (Pure Noqeri)
1. **Pure-Noqeri REV Runtime (`Compiler/selfhost/rev.noqeri`)**:
   - Implemented FIPS 180-4 SHA-256 (`nqRevSha256`), RFC 2104 HMAC-SHA256 (`nqRevHmacSha256`), RFC 8439 ChaCha20-Poly1305 AEAD (`nqRevAeadSeal` / `nqRevAeadOpen`), canonical length-prefixed `NQREV3` hash-chain trace verifier (with trailing-byte rejection), authenticated proof signing/verification (`nqRevSignProof` / `nqRevVerifyProof`), default-redacted sensitivity classification (`nqRevDefaultSensitivity`), and zero-heap embedded ring buffer (`NqRevEmbeddedRing`).
   - Added `rev selftest` CLI dispatch (`Compiler/selfhost/native_pipeline.noqeri`, `Runtime/native/selfhost_native_rt.c`) executing NIST/RFC 8439 KATs + tamper rejection, wired into `tests/selfhost_rev_arm64_test.sh`.
2. **Loom CFG + Loop Fixed-Point Verifier (`Compiler/selfhost/loom.noqeri`)**:
   - Replaced linear scanning with basic-block CFG splitting and worklist fixed-point propagation across branches and loop back-edges (`-933` lock leak, `-934` CFG merge/loop imbalance, `-935` unlock underflow, `-936` unjoined task leak), plus alphanumeric word boundaries so non-concurrency identifiers like `parseBlock` are never misclassified.
3. **Leash CFG Ownership & Provenance (`Compiler/selfhost/leash.noqeri`)**:
   - Added CFG-aware ownership states (`Owned`/`Moved`/`BorrowedShared`/`BorrowedMut`) and move/borrow conflict checks (`-941`/`-943`) alongside provenance verification.
4. **Swarm Affine Dependence Proof (`Compiler/selfhost/swarm.noqeri`)**:
   - Upgraded `nqSwarmPlanProgram` to require loop-invariant base + affine induction-variable `PtrAdd` indexing, single `StoreMemory`, and zero calls/atomics/volatile ops.
5. **Standalone Compact SHLite (`Compiler/selfhost/shlite_main.noqeri`, `Compiler/selfhost/shlite-sources.txt`, `Compiler/selfhost/shlite.noqeri`)**:
   - Built standalone `build-selfhost-native/noqeri-shlite` (`1,031,200` bytes vs `1,324,144` bytes for `noqeri-stage4-native`) with an 8x smaller workspace (`16384` AST / `32768` NIR / `1024` functions) and fail-closed `-970`/`-971` subset checks, verified by `tests/shlite_conformance_test.sh`.
6. **x86-64 Loop Alignment & Short Backward Jumps (`Compiler/selfhost/native_x64.noqeri`)**:
   - Added 16-byte loop-header alignment (`isBackTarget`) and 2-byte `0xeb disp8` backward jumps, cutting local `sort_heavy` execution time from `21.29 ms` to `15.10 ms` (matching `Noqeri LLVM AOT` `15.28 ms`).

## Verification, Docs & Repo Hygiene
- Promoted `Compiler/selfhost/trusted-stage2-native.o` (`45916b1770fea31c8696f3d73294cd06351c8ae0c4d94e8412ddc3c7bd5c0ebb`), confirmed 100% bit-for-bit Stage-4/Stage-5 ELF object and executable identity (`f08ae27a2a485c1ad36f08099d1d24f31ae9f867eb8416a748e46b06d122cbb5`).
- Replaced local `file:///home/antigravity/...` links in `Doc/*.md` and `Changes.MD/27-*.md` with relative repository links, tracked `Doc/nir-migration-inventory.json`, and updated `Doc/CPP_RETIREMENT_STATUS.md` with exact remaining CMake/NQRI/portable-C11 blockers.
- Closed verified-fixed GitHub issues `#179`, `#178`, `#176` and removed 21 stale remote branches so only `main` remains.
