---
name: noqeri-compiler
description: Build, debug and extend the Noqeri compiler, NIR pipeline and staged self-hosting process.
license: repository
---

# Noqeri compiler

Read `AGENTS.md`, the build/bootstrap sections of `README.md`, `Compiler/selfhost/BOOTSTRAP.md`, `Doc/SELF_HOSTING.md`, the relevant `Compiler/selfhost/` files and paired tests.

Build:

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --target noqeri --parallel 2
```

For the v0.1.6 REV core, build `noqeri-rev-language-core-test` and keep the
`noqeri-grammar-1-5-test` link against both `noqeri_compute_runtime` and
`noqeri_rev`; grammar fixtures exercise effect runtime symbols.

Run the staged bootstrap only through `./bootstrap.sh` (or `bootstrap.ps1`). NQRI Stage-1 → Stage-2 → Stage-3 byte equality is not proof of native self-hosting.

Debug in order:

```text
source → lexer → parser/AST → semantic/type checks → NIR → optimization → target backend → runtime/linker
```

Invariants: each source construct has one canonical AST/NIR meaning; lowering preserves types, ownership and errors; unsupported targets fail closed; bootstrap stages use pinned inputs; a backend result is not evidence for another backend.

Forbidden: fake certificates, weakened gates, replacing a native path with the NQRI VM and calling it native, changing expected output without semantic justification, deleting regressions, or claiming self-hosting from source presence.

Copy the nearest working compiler module and paired test. Verified means build, focused regression, relevant full tests and the applicable bootstrap/parity gate pass with inspectable artifacts.

