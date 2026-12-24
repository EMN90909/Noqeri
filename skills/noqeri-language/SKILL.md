---
name: noqeri-language
description: Change Noqeri syntax and semantics while keeping grammar, parser, type checker, NIR, backends and tests aligned.
license: repository
---

# Noqeri language changes

Read first: `AGENTS.md`, `Grammar/noqeri.grammar.md`, `Doc/LANGUAGE_REFERENCE.md`, `Include/noqeri/noqeri.hpp`, then the relevant implementation and nearest tests.

Workflow:

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --target noqeri --parallel 2
ctest --test-dir build --output-on-failure
```

For a syntax change, update grammar, diagnostics, implementation, documentation and positive/negative tests together. Interpret failures by layer: lexer, parser/AST, type checker, NIR, backend, then runtime/linker.

For REV changes, also update `Include/noqeri/ast.hpp`, `Include/noqeri/nir.hpp`, the type checker, NIR lowering, every backend that consumes the affected operation, `Grammar/noqeri.grammar.md`, and `tests/cpp/rev_language_core_test.cpp`. A valid effect call must carry its declared capability through the compiler; a runtime trace alone is not evidence of language support.

Forbidden: accepting invalid syntax to make a fixture pass; bypassing type or ownership checks; undocumented implementation spellings; claiming support from a parser-only test; empty compatibility files.

Verified means valid and invalid fixtures pass, the relevant test target passes, and the public reference describes the implemented behavior.

