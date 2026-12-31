# Noqeri toolchain safety and AOT pipeline

Noqeri now runs the following checks as part of the normal compile pipeline:

1. Generic functions are monomorphized before type checking and lowering. The toolchain exposes ISA profiles (`generic`, `sse4.2`, `avx2`, `avx512`, `neon`, and `cuda`) for AOT selection.
2. Leash provides deterministic arena accounting and scope release for compiler/runtime bridges. It is explicit ownership accounting, not a garbage collector.
3. Alias/mutability checking rejects mutation of storage while a shared view is live. Mutable and shared borrow annotations are treated as exclusive within a lexical scope.
4. Send/Sync checking rejects raw pointer parameters passed to thread/spawn functions, while the standard library's opaque `*Thread` handle remains an approved ABI boundary.
5. Checked IR validation runs after optimization and before native lowering. It validates jump targets, register references, bounds-check shape, and non-zero memory widths.
6. The unified AOT adapter reuses checked portable C lowering and invokes clang for LLVM IR generation. `-flto=thin` is selected when ThinLTO is requested; CUDA fails closed unless a CUDA toolchain is installed.
7. Loom links object files into a single executable, with an explicit static-link mode that passes `-static` to the host linker.

The hosted compiler now uses the same safe default as the self-hosted pipeline:
raw pointers, atomics, inline assembly, host calls and foreign calls must be in
an explicit `unsafe { ... }` block. `--unsafe` is retained only as an explicit
legacy compatibility switch. `--secure` additionally requires every `extern`
declaration to carry `@abi("C")` and rejects non-C ABI annotations. Foreign
calls still remain isolated by the lexical unsafe boundary.

Networking, parsing and cryptography are capability effects (`Network`,
`Parser`, and `Crypto`). A function must declare the capability after its
return type, for example `function fetch(): string uses Network { ... }`.
Effect calls lower to `EffectCall`, which the optimizer treats as a side-effect
barrier and the checked IR verifier validates before every backend consumes it.

Use `noqeri toolchain` to print the active capability contract. The focused regression is `noqeri-toolchain-test`; the full checks are:

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build -j2
ctest --test-dir build --output-on-failure
./build/noqeri test tests
./build/noqeri doctor .
```

LLVM AOT remains fail-closed when `clang` is unavailable rather than silently falling back to a different backend.
