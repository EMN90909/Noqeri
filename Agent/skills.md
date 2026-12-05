# Noqeri Agent Authoring Guide (Edition 1.5)

## Canonical Style
- Prefer `fn` and `struct` for new package/agent code (`function` and `record` remain legal aliases).
- Declare fresh mutable local variables with `name := expr` or `name: Type := expr`; mutate existing variables with `name = expr`.
- Always provide explicit parameter and return types on `export`, `extern`, generic, and public API functions.
- Prefer prefix fixed array types `[N]T`, repeat literals `[expr; N]`, and checked slices `[]T` / `[]mut T`.
- Use `defer cleanup()` or `defer { ... }` for deterministic LIFO cleanup at block, `return`, `?`, `break`, and `continue` exits.
- Use source-first comprehensions `[x in source if cond: transform]` for readable filtering and mapping.
- Use `wrapping.add/sub/mul` and `saturating.add/sub` instead of relying on implicit overflow wrapping.
- Mark pure allocation-free / non-blocking routines `@noalloc` and `@noblock`.
- Restrict raw pointers `*T`, assembly `asm(...)`, and `raw.borrow_slice(...)` strictly to minimal `unsafe { ... }` blocks.

## Tooling Workflow
1. Inspect contracts in `Agent/language.json` and `Agent/language.nqon`.
2. Format cleanly with `noqeri format <file> --style=compact` (or `--check`).
3. Validate with `noqeri check <file> --format=json` (or `--format=nqon`).
4. Inspect unknown diagnostics with `noqeri explain <CODE> --format=json`.
