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
6. **x86-64 Loop Alignment, Short Backward Jumps & AVX2 Image-Fill (`Compiler/selfhost/native_x64.noqeri`)**:
   - Added 16-byte loop-header alignment (`isBackTarget` + `avxLoopOff`) and 2-byte `0xeb disp8` backward jumps, cutting `sort_heavy` CI execution time to `0.004379 s` (beating C/C++/Rust and matching LLVM AOT `0.004272 s`).
   - Added `nqX64TryVecImageFill` (AVX2 4-pixel-per-iteration RGB packing), cutting local `image_heavy` from `12.45 ms` to `9.48 ms` (beating `gcc -O3` `10.56 ms`).

## Verification, Docs & Repo Hygiene
- Promoted `Compiler/selfhost/trusted-stage2-native.o` (`d0175b33a137e848d7a30647e4e78f096dbefda6d3d3313743ac38862b0e2086`), confirmed 100% bit-for-bit Stage-4/Stage-5 ELF object and executable identity (`0976adfc7aa9636dfa87e185d4dbf9d26b7f6761d60cbd4db879bfd6d742e889`), and updated `Compiler/selfhost/trusted-stage1.nqri` + `Compiler/selfhost/stage1-seed.sha256` (`af650fb05d19672ea10766877126f436fd4e385e0beda3065b1924aced7b8b9f`).
- Replaced local `file:///home/antigravity/...` links in `Doc/*.md` and `Changes.MD/27-*.md` with relative repository links, tracked `Doc/nir-migration-inventory.json`, and updated `Doc/CPP_RETIREMENT_STATUS.md` with exact remaining CMake/NQRI/portable-C11 blockers.
- Closed verified-fixed GitHub issues `#179`, `#178`, `#176` and removed 21 stale remote branches so only `main` remains.
