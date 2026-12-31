# REV language core

REV is a compiler-level effect architecture. `rev_runtime.cpp` provides one
execution backend for journals and replay, but programs do not depend on that
runtime to express or validate effect boundaries.

## Source contract

```nqr
effect PaymentGateway {
    charge(card: string, amount: i64) -> i64
}

function checkout(amount: i64) -> i64 uses PaymentGateway {
    return PaymentGateway.charge("token", amount)
}
```

The compiler validates the effect operation, argument types, return type, and
the capability declared by `uses`. A function that calls another effectful
function must declare every capability required by that call. Top-level code
cannot silently acquire an effect capability.

## Compiler representation

The pipeline is:

1. `effect` declarations become typed effect schemas in the AST.
2. `uses EffectName` becomes a function capability contract.
3. `EffectName.operation(...)` becomes a checked `CallExpr::isEffectCall`.
4. Lowering emits `NirOp::EffectCall`, with the effect operation preserved in
   the NIR text and the function's capability list preserved in `NirFunction`.
5. Native, portable-C and interpreter backends handle the boundary explicitly;
   no backend is allowed to erase it into a pure computation.

This keeps determinism, record/replay, simulation, authorization, scheduler
decisions and effect-schema tooling available to compiler passes before a
specific host/runtime implementation is selected.

The existing `revObserve` builtin remains available for custom observations and
legacy traces. New language code should prefer typed effect declarations for
actual capabilities and reserve observations for instrumentation that does not
have an operation schema.

## Native journal qualification boundary

The pure-Noqeri native compiler verifies typed effects and preserves effect calls. Its freestanding executable path does not yet emit journal interception hooks. Until that is implemented, `build-exe --rev` and native `rev record/replay` reject explicitly rather than execute an uninstrumented program and incorrectly report success. The separately tested hosted REV journal and REV-Embedded APIs are not evidence of native compiler-integrated replay.
