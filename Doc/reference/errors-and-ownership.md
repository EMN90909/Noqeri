# Error Handling & Leash Ownership (Noqeri v0.1.5.7)

Noqeri combines explicit, exception-free error propagation with **Leash**—a compile-time ownership, borrowing, and thread-safety verifier with no tracing garbage collector.

---

## Part 1: Error Handling

Noqeri avoids hidden stack unwinding. Errors are represented explicitly via status codes, `Result<T>`, `Outcome<T>`, `TypedResult<T, E>`, and pointer checks.

### 1. Postfix `?` and `try` / `throw`

Postfix `?` propagates errors from integer-status functions or matching-pointer `TypedResult<T, E>` calls:

```noqeri
fn check_positive(n: int): int {
    if n < 0 {
        return -1
    }
    return 0
}

fn run_step(n: int): int {
    check_positive(n)?
    return 0
}
```

### 2. Pointer Coalesce (`??`)

Use `??` to provide a fallback when a pointer may be `null`:

```noqeri
let effective = maybe_ptr ?? default_ptr
```

### 3. `std/result` (`Result<T>`, `Outcome<T>`) & `std/native_outcome`

`import "std/result"` provides `Error { code, domain, message }`, `Result<T>`, and `Outcome<T>` without heap allocation.

---

## Part 2: Leash Ownership & Borrow Checking

Leash enforces spatial and temporal memory safety at compile time (`LexicalLoanChecker`, `LeashVerifier`, `SendSyncChecker`):

### Core Rules

1. **XOR Aliasing:** A value may have **either** multiple shared immutable borrows (`[]T`) **or** one exclusive mutable borrow (`[]mut T`), never both simultaneously.
2. **Non-Lexical Loan Expiry:** Borrows expire at their **last actual use**, allowing subsequent mutation in the same block once readers are finished.
3. **No Escaping Stack References:** Returning pointers or slices to local stack storage or arena-backed data that outlives an arena reset is rejected (`NQR-L5402`).
4. **Explicit Owned Collection Lifecycle:** Scalar `list<T>` supports `.move()`, `.clone()`, and `.drop()`. Reading or mutating a moved variable is diagnosed at compile time.
5. **Arena Reset Safety:** `arena.reset()` / `rewind()` is rejected while any borrowed view into that arena remains live.

### Example: Valid Non-Lexical Borrow & Explicit Drop

```noqeri
fn sum_and_clear(): int {
    nums := [10, 20, 30]
    defer nums.drop()

    // Last read happens in the loop; loan expires afterward
    total := 0
    for n in nums {
        total = total + n
    }

    nums.clear()
    return total
}
```

### Explaining Diagnostics

Whenever `noqeri check` emits a diagnostic code (such as `NQR-L5402`), inspect the rule, root cause, and suggested fix with:

```sh
noqeri explain NQR-L5402
noqeri explain NQR-L5402 --format=json
```

### The `unsafe` Trust Boundary

Operations outside Leash's static proof—raw pointer arithmetic (`*T`, `*volatile T`), C ABI `extern` calls, and inline assembly `asm(...)`—must live inside minimal `unsafe { ... }` blocks (enforced with `--safe`).

See [Leash Security Model](../LEASH_SECURITY.md) for deep security guarantees and edge cases.
