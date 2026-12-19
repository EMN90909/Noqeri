# Type System Reference (Noqeri v0.1.5.7)

Noqeri is statically typed with local type inference and conservative, explicit conversion rules. Unknown type names are always diagnosed as compile-time errors rather than becoming dynamic values.

## Primitive & Everyday Types

| Type | Description |
| --- | --- |
| `int` | General-purpose signed integer. |
| `float` | Floating-point scalar (`f64` in reference/native SSE2 paths). |
| `bool` | Boolean (`true` or `false`). |
| `string` | UTF-8 string slice/value. |
| `void` | Absence of a return value. |
| `null` | Null pointer / null literal type. |

## Fixed-Width & Pointer-Sized Integers

- **Unsigned:** `u8`, `u16`, `u32`, `u64`, `usize`
- **Signed:** `i8`, `i16`, `i32`, `i64`, `isize`

`usize` and `isize` match the target's pointer width. Use explicit `as` casts when converting between widths or signedness:

```noqeri
let byte: u8 = 255 as u8
let wide: u64 = byte as u64
```

`int` values may be assigned to `float`; other implicit widening or narrowing conversions are rejected to prevent silent precision loss.

## Compound, Pointer & Collection Types

| Syntax | Meaning | Example |
| --- | --- | --- |
| `*T` | Raw pointer to `T` | `user: *User` |
| `*volatile T` | Volatile MMIO/hardware pointer | `reg: *volatile u32` |
| `[T; N]` / `[N]T` | Fixed-size stack/inline array | `[u32; 4]`, `[4]u32` |
| `[]T` | Borrowed immutable slice (`ptr + len`) | `items: []int` |
| `[]mut T` | Borrowed mutable slice (`ptr + len`) | `buf: []mut u8` |
| `list<T>` | Hosted growable scalar list (`int`, `float`, `bool`) | `nums: list<int> := [1, 2]` |

### Growable Scalar Lists (`list<T>`)

Local `list<int>`, `list<float>`, and `list<bool>` values support `.append(v)` / `.push(v)`, `.size()` / `.length()`, `.remove_last()`, `.clear()`, bounds-checked indexing, `for item in list`, and explicit ownership methods `.move()`, `.clone()`, and `.drop()` with moved-value diagnostics.

## Records, Structs & Generics

`struct` and `record` are equivalent declarations using declaration-order layout with natural alignment:

```noqeri
struct Pair<K, V> {
    key: K
    value: V
}

fn identity<T>(value: T): T {
    return value
}
```

Field access through a record pointer `*Point` uses `.` directly (`p.x`); there is no `->` operator.

## Result & Outcome Types

- `std/result` provides `Error`, `Result<T>`, and `Outcome<T>`.
- `TypedResult<T, E>` supports matching-pointer postfix `?` and explicit cross-value-type error propagation preserving `E`.
- Pointer coalescing uses `ptr ?? fallback`.

## Type Inference Rules

- **Local variables:** `let x = 10` and `x := 10` infer types from the initializer.
- **Public / Export / Extern / Generic functions:** Always specify explicit parameter and return types.
- **Private functions:** Qualified scalar literal-callsite inference is supported for unannotated private parameters with consistent literal evidence.

See [Language Reference](../LANGUAGE_REFERENCE.md) and [Implementation Status](../SYNTAX_IMPLEMENTATION_STATUS.md) for backend-specific parity details.
