# Contributing to noqeri

Keep the language contract, compiler, tests and documentation synchronized.

## Development flow

1. Build with CMake (`scripts/build.sh` or `scripts/build.ps1`).
2. Add or update `.noqeri` tests for language behavior.
3. Run `noqeri check`, `noqeri test`, and `noqeri doctor`.
4. Run the platform-appropriate release script before opening a pull request.
5. Update `Doc/` and `Grammar/` when user-visible syntax or semantics change.

New compiler analysis and optimization belongs in `Compiler/selfhost/` (Noqeri). The C++ bootstrap/reference implementation is not the preferred path for new analysis. Public API changes belong in `Include/noqeri/`. Grammar changes must update `Grammar/noqeri.grammar.md`, tests and the language reference together.

Do not create empty placeholder modules. A new file must implement, test, configure or document a real responsibility.

Public naming is `noqeri`, `.noqeri`, `project.nqon`, `noqeri.lock`, and the `noqeri` executable.

## Verification and evidence

See [development guide](Doc/development/README.md), [guarantee status](Doc/GUARANTEE_STATUS.md), and [benchmark protocol](benchmarks/README.md). Every safety change needs a positive control and a specific negative regression through supported compilation paths. Keep failures visible; do not weaken a gate just to make CI pass.
