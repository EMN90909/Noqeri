# Noqeri agent skills

These skills are executable guidance for AI agents working in this repository. Read the relevant skill before editing code, then use its commands and verification gates. A skill is guidance, not evidence: claims about a feature must be backed by a passing command and recorded output.

## Selection

- `noqeri-language`: syntax, grammar, parser, type checker and NIR changes.
- `noqeri-compiler`: compiler pipeline, bootstrap, lowering and backend work.
- `noqeri-tests`: regression tests, qualification and cross-backend parity.
- `noqeri-release`: doctor, release checks and version claims.

All skills require `AGENTS.md` first. Do not weaken a test, contract, bootstrap gate or diagnostic merely to obtain a pass.

## v0.1.6 core conventions

- REV is a language-core effect system: declare `effect Name { ... }`, grant a function capabilities with `uses Name`, and use typed `Name.operation(...)` calls. `rev_runtime.cpp` supplies execution, recording and replay; it is not the source of the language contract.
- Stashes are the package/archive vocabulary. New package, archive, registry and agent guidance must use `stash`, `stashes`, `.stash`, `stashes-v1` and `stash-1`; preserve older version numbers only when documenting compatibility fixtures.
- The active compiler and SDK version is `0.1.6`. Historical release reports remain historical evidence and must not be copied into current claims.

## REV Evidence

Every skill verification should produce or cite REV evidence where applicable:
- `noqeri-compiler`: `noqeri rev effect-schema` + `build.nqproof` + compiler/artifact hashes
- `noqeri-tests`: `noqeri rev record` / `noqeri rev verify` -> `tests.nqrev` + `tests.nqproof`
- `noqeri-release`: `noqeri rev verify` + `.nqrev.lock` + `noqeri rev gantry-run` reproducibility proof
- `noqeri-language`: parser/type-check trace + `.nqeffect` schema evidence

