# Research direction: typed effects and translation validation

This is a design investigation, not a claim that Koka or Alive2 is integrated.
Both inform Noqeri's existing pure-Noqeri compiler architecture; neither is a
new compiler dependency.

## Koka: compositional effect contracts

[Koka's manual](https://koka-lang.github.io/koka/doc/manual.html) describes a
type system with rows of effects, including polymorphic effects and algebraic
handlers. Effects describe what evaluation can do; handlers determine how an
operation is interpreted. Noqeri has explicit `effect` / `uses` contracts,
NIR effect calls, REV recording/replaying and ROC capability checking. These
are related ideas, not the same type system.

| Idea | Noqeri candidate | Acceptance criterion |
| --- | --- | --- |
| Effect composition | Canonical function effect sets, transitive call-graph closure, including recursion | Missing indirect capability rejected; declared multi-effect call executes. |
| Effect abstraction | Eventually infer/check capability parameters for higher-order calls | Unknown/dynamic calls must not be treated as pure; explicit contract remains readable. |
| Handler-like boundary | Record/replay/simulate an explicitly typed effect with a substitute provider | Identical return/output and ordered trace under deterministic test input; real output effects suppressed in replay. |
| Optimizer effect awareness | Separate pure computations from calls, traps, atomics and foreign effects | Cannot remove/duplicate/reorder observable events; adversarial alias and trap corpus must pass. |

Start by strengthening the existing effect taxonomy and negative gates before
adding surface syntax. Koka's row polymorphism and general resumable handlers
are **experimental directions**, not current Noqeri guarantees.

## Alive2: validate individual transformations

[Alive2](https://github.com/AliveToolkit/alive2) checks refinement of LLVM IR
transformations using symbolic execution and SMT. Its supported scope is not
universal: the upstream project explicitly does not support general
interprocedural transformations. It understands LLVM semantics, not Noqeri's
Leash, REV or Continuity contracts.

Proposed Noqeri-native translation validation pipeline:

1. Freeze original and rewritten typed NIR for a single optimization pass.
2. Define bit-width, signedness, arithmetic/overflow, alias, trap, memory and
   effect/event semantics before attempting a proof.
3. For a bounded supported fragment, compare defined observable outcomes:
   result, observable writes, ordered effects and traps. A target must not
   introduce a failure where source is defined, nor erase an observable trap
   which the source requires.
4. Use a small independent evaluator with enumerated inputs first; extend to
   an SMT-based refinement checker only once the NIR semantic model is
   precise. Report counterexample with source, pass, flags, seed and values.
   Unsupported semantics, timeouts and unknown results are **not proven**.
5. For lowered LLVM-only pairs, a separately installed, compatible pinned
   Alive2/LLVM toolchain can run `alive-tv original.ll rewritten.ll`. Keep
   output and version. This is complementary, cannot validate NIR-to-LLVM
   lowering, and must not be mandatory for ordinary compiler builds.

Today's executable test `tests/nir_optimizer_differential.py` checks
independent numeric oracles on two deterministic corpora through NIR, SH Lite,
C11 and optionally LLVM. It checks aliasing and required traps too. Shared
frontends and finite input samples can share bugs or miss counterexamples;
there is no exhaustive or formal proof yet.

See [Guarantee status](../GUARANTEE_STATUS.md), [REV](../REV_LANGUAGE_CORE.md)
and [Continuity](../CONTINUITY.md).
