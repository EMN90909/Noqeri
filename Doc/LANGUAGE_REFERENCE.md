# Noqeri language reference

> **Current version: Noqeri v0.1.6 (main).** Current hosted syntax includes scalar expression interpolation, local non-escaping single-argument expression closures, explicit owned scalar-list move/clone/drop, and compiler-native REV effect capabilities. Stage-2 and backend parity remain feature-specific. See [current implementation status](SYNTAX_IMPLEMENTATION_STATUS.md) and [changelog](../CHANGELOG.md).

Noqeri is a compact statically checked language with an application-friendly surface and explicit systems escape hatches. Ordinary code can use inferred variables, decisions, counted/conditional loops, functions, generic records, collections, files/data libraries and concurrency abstractions without first learning pointers or ABI machinery. Systems code can still use fixed-width types, raw pointers, volatile memory, atomics, FFI, intrinsics and constrained inline assembly.

## Variables and everyday types

```noqeri
let count = 3
const name = "Noqeri"
let enabled: bool = true
```

`let` creates a variable and `const` creates a binding that cannot be reassigned. An explicit type annotation is optional when the initializer gives the compiler enough information.

The convenient everyday types are `int`, `float`, `bool`, `string`, `null` and `void`.

Portable-width integer types are:

- unsigned: `u8`, `u16`, `u32`, `u64`, `usize`;
- signed: `i8`, `i16`, `i32`, `i64`, `isize`.

`usize` and `isize` are pointer-sized. `int` is the ordinary general-purpose signed integer type.

## Decisions

Parentheses around an `if` condition are optional:

```noqeri
if score >= 50 {
    print("pass")
} else {
    print("try again")
}
```

The parenthesized form remains accepted for compatibility.

## Loops

Noqeri's beginner surface has a conditional loop and a counted-loop target.

Use `repeat` when the number of iterations is the idea:

```noqeri
let total = 0
repeat 4 {
    total = total + 3
}
```

`repeat count { ... }` is implemented by the bootstrap compiler as counted-loop sugar that evaluates the count once and lowers to ordinary control flow. During the 0.7 self-host migration, Stage-2 `repeat` parity is still a qualification gate, so release claims must not treat it as fully self-hosted until the self-host parser/lowering tests pass. Zero and negative counts are specified to execute zero iterations.

Use `while` when the condition is the idea:

```noqeri
let remaining = 3
while remaining > 0 {
    remaining = remaining - 1
}
```

Parentheses around a `while` condition are also optional.

## Functions

```noqeri
function square(value: int): int {
    return value * value
}
```

Parameters and return values are statically checked. `export function` exposes a symbol and `extern function` declares a symbol provided by the surrounding link/host.

## Records

```noqeri
record User {
    id: u64
    active: bool
}
```

Records use declaration-order layout with natural alignment. Field offsets are resolved during type checking.

A pointer to a record uses the same field syntax:

```noqeri
function deactivate(user: *User): void {
    user.active = false
}
```

No separate `->` operator is needed.

## Generics

Generic function and record syntax stays deliberately small:

```noqeri
record Cell<T> {
    value: T
}

function identity<T>(value: T): T {
    return value
}
```

The stdlib uses generic aggregate types such as `Map<K,V>`, `Deque<T>`, `Heap<T>`, `PriorityQueue<T>`, `Future<T>` and `Iterator<T>`. Generic constraints such as `Copy`, `Eq` and `Ord` express the small capabilities an operation needs rather than exposing a large trait language to beginners.

Call-site type arguments are normally inferred from values. Aggregate specializations are produced predictably by the compiler's generic/monomorphisation pass and are covered by the generic-record/collection maturity tests.

## Arrays and slices

Fixed arrays use `[T; N]`:

```noqeri
let values: [u32; 4] = [1 as u32, 2 as u32, 3 as u32, 4 as u32]
print(values[2])
```

Array literals infer one element type. Noqeri does not silently narrow an ordinary integer into fixed-width storage where that conversion is not assignable; cast when width matters.

Slices use `[]T` and carry data plus length:

```noqeri
let view: []u32 = slice(values)
print(len(view))
print(view[0])
```

A slice can also be created from raw storage:

```noqeri
let view: []u8 = slice(bufferPointer, bufferLength)
```

Dynamic safe indexing lowers through explicit runtime bounds checks when it cannot be rejected/proven statically. Fixed arrays and slice descriptors require no hidden heap allocation in the freestanding model.

## Modules and imports

A source file can declare an organizational module name:

```noqeri
module graphics.raster
```

Files are imported by relative path:

```noqeri
import "math.noqeri"
```

File-backed compiler commands recursively resolve imports relative to the importing file, deduplicate loaded files and compile the resulting declaration graph together.

## Lightweight error propagation

Low-level/freestanding functions can use integer status propagation without exceptions or allocation:

```noqeri
function readValue(): isize {
    if device_failed {
        throw 3
    }
    return 42
}

function caller(): isize {
    let value: isize = try readValue()
    return value
}
```

`throw code` converts a non-negative error code into a negative status and returns. `try expression` propagates a negative status from the current function. Higher-level libraries can layer more descriptive result models over this cheap boundary.

The postfix form `expression?` is the concise spelling for the same integer
status propagation. For borrowed `Result<T>` and `Outcome<T>` values it checks
the carrier and returns the compatible failure carrier, otherwise yielding the
typed scalar payload. It never boxes, allocates or converts errors silently.

## String interpolation and collection transforms

Use `f"..."` for readable messages. A placeholder contains an ordinary scalar
expression, not a second mini-language. Escape literal braces as `{{` and `}}`.

```noqeri
let values: [int; 2] = [4, 9]
print(f"next={values[0] + 1}; square={values[1] * values[1]}")
```

`map_into` and `filter_into` offer allocation-free collection transforms with
non-escaping expression lambdas. They work on typed slices and enforce scalar
element compatibility, output bounds, and a `bool` predicate for filtering.

```noqeri
let input: [int; 4] = [1, 2, 3, 4]
let output: [int; 4]
let kept = filter_into(slice(input), slice(output), |x| x > 2)
```

## Safe code and `unsafe`

Ordinary arrays/slices are checked. Operations that bypass ordinary memory guarantees must be visually explicit:

```noqeri
let value: u32 = 42 as u32
let raw: *u32 = &value

unsafe {
    raw[0] = 7 as u32
}
```

`unsafe` grants access to the operation; it does not globally disable compiler analysis. Unsafe regions should stay small and normal callers should receive checked abstractions.

The current safety suite separately exercises runtime dynamic bounds failure, null raw access, mandatory unsafe boundaries, aggregate/interprocedural borrow escape and checked-overflow diagnostic execution. These are implementation/test facts, not a claim that every backend and aliasing pattern has already reached complete Rust-equivalent proof coverage.

## Pointers

`*T` is a pointer to `T`; `&value` produces an address; unary `*` dereferences. Pointer indexing performs scaled address arithmetic using the size of `T` and belongs inside the explicit unsafe boundary when it bypasses normal checked aggregate access.

Explicit pointer/integer conversion uses `as`:

```noqeri
let address: usize = 0x1000
let mmio: *u32 = address as *u32
let raw: usize = mmio as usize
```

Implicit integer-to-pointer conversion is not performed.

## Volatile memory

Volatile is attached to the pointer:

```noqeri
let status: *volatile u32 = 0xF0000000 as *volatile u32
```

Loads/stores through `*volatile T` lower to volatile NIR memory operations. `volatile` is an access property, not inter-thread synchronization.

## Atomics

Atomic operations are typed calls:

```noqeri
let counter: u64 = 0 as u64
let p: *u64 = &counter

atomic.store(p, 1 as u64)
let current: u64 = atomic.load(p)
let old: u64 = atomic.exchange(p, 2 as u64)
let observed: u64 = atomic.compareExchange(p, 2 as u64, 3 as u64)
atomic.fence()
```

The bootstrap supports integer, boolean and pointer values up to eight bytes for these primitives. The default ordering is sequential consistency in the current implementation.

## CPU intrinsics

Architecture-specific operations use an explicit named escape hatch:

```noqeri
intrinsic("x86.pause")
let cycles: u64 = intrinsic("x86.rdtsc")
intrinsic("compiler.fence")
```

Unsupported intrinsic names are compile-time errors rather than hidden host calls.

## Inline assembly

```noqeri
asm("nop")
```

The current x86-64 backend restricts this escape hatch to one instruction string and rejects labels, newlines and assembler directives. The reference interpreter does not attempt to emulate arbitrary machine instructions.

## Casts

`value as Type` is the explicit cast form. Supported conversions include numeric casts, pointer-to-pointer casts, `usize`/`isize` to pointer, pointer to `usize`/`isize`, and `null` to pointer when allowed by the type checker.

## Linkage and ABI

```noqeri
extern function device_write(data: *u8, count: usize): isize

export function library_entry(data: *u8, count: usize): isize {
    return device_write(data, count)
}
```

`extern` and `export` are language linkage features; neither implies an operating system. Friendly host services such as printing/time/platform can be provided through the separate Noqeri ABI.

## NIR model

The lower-level NIR keeps important semantics explicit, including address-of, width-carrying memory access, volatile access, pointer offsets, stack allocation, slice construction/data/length, casts, dynamic bounds/non-null checks, atomics, intrinsics, inline assembly and try/throw flow. `repeat` does not require a dedicated runtime instruction; qualified implementations lower it to ordinary control flow.

See `Doc/ABI.md`, `Doc/FFI.md`, `Doc/FREESTANDING.md` and `Doc/NATIVE_TARGETS.md` for systems/embedding details.


## Experimental browser motion extension

For generated browser views, Noqeri offers declarative motion blocks and
timeline sequences. These are handled by the separate native web-view
compiler and experimental Node browser-view compiler, not by the general
Stage-2 type checker. See [WEB_MOTION.md](WEB_MOTION.md) for supported
properties, easing presets, scroll reveals, reduced-motion behavior and
C++ build-client commands. Browser output uses the Web Animations API.


## Generic typed result propagation (verified Stage-0 and native subset)

`std/result.noqeri` exposes `TypedResult<T,E>` when both the success
payload and the error payload must retain their precise types:

```noqeri
import "std/result.noqeri"

function check(source: *TypedResult<int, u32>): *TypedResult<int, u32> {
    let value: int = source?
    return source
}
```

A failed borrowed-result `?` returns the **same pointer** to the caller.
The enclosing function must return precisely the same
`*TypedResult<T,E>` specialization. Successful `?` unwraps a supported
scalar value. Cross-payload failure conversion is explicit with
`typed_result_propagate_error`, preserving `E` and rejecting error-type
mismatches. This is not general by-value `Result<T,E>` unwinding. Verified in
[Linux native/reference qualification](https://github.com/EMN90909/Noqeri/actions/runs/41280571634);
self-hosted Stage-2 NQRI support remains an independent gate.

## Native floating-point output and conversion

The Linux x86-64 hosted native backend supports arithmetic, comparisons,
checked `as` conversions between IEEE-754 binary64 and integers, and
`print(float)`. Invalid float-to-integer conversions, including NaN and
out-of-range values, trap. The current float output uses six fractional digits
in parity with the reference interpreter, not arbitrary user-controlled
format strings. [Native qualification](https://github.com/EMN90909/Noqeri/actions/runs/41280755031).
Other native architectures and freestanding float printing remain unqualified.


## Experimental anonymous local records (Stage-0 candidate)

A local record can infer scalar field types and field offsets without a named
declaration:

```noqeri
let item = { id: 42, active: true, score: 1.5 }
print(item.id)
print(item.active)
```

Fields are evaluated once from left to right and stored with natural alignment.
An inferred record has an identity unique to its source literal rather than
structural cross-assignability. Field order is preserved. Duplicate fields,
empty records, nested aggregate fields, and returning the temporary record by
value are rejected. This feature remains Stage-0-only until Stage-2/NQRI
parity and cross-platform ABI tests pass.


## Typed interpolation (hosted compiler)

Only explicitly prefixed strings are interpolated; ordinary strings remain
literal, including JSON, CSS and any text containing `{braces}`.

```noqeri
let name = "Noqeri"
let count: int = 3
print(f"Hello {name}, items: {count}")
print(f"{{literal braces}}")
```

Placeholders accept supported scalar expressions, including simple names, with string, float, bool or integer results.
Literal braces are doubled. Pointer and implicit composite formatting are not established. The hosted implementation retains native
formatted strings until process exit, limiting individual results to 1 MiB
and total retained results to 16 MiB. Stage-2 and freestanding support remain
unfinished.


## Experimental generic borrowed cursor `for-in` (Stage-0 candidate)

In addition to arrays, slices and selected owned lists, the Stage-0
frontend can iterate through any caller-owned cursor record with this
shape:

```noqeri
record Cursor {
    data: *int
    length: usize
    front: usize
    back: usize
}

let values: [int; 3] = [4, 5, 6]
let cursor: Cursor
cursor.data = &values[0]
cursor.length = 3 as usize
cursor.front = 0 as usize
cursor.back = cursor.length

for value in &cursor {
    print(value)
}
```

The `data` field may point to a supported 1-, 2-, 4- or 8-byte scalar
element, including typed generic specializations of `Iterator<T>`.
The compiler derives field offsets from the actual layout, checks the cursor
and data pointers for null, and bounds-checks against both `back` and
`length` on every read. The iteration is a **non-consuming traversal** from
the cursor's current front position: it does not mutate `front`. An invalid
cursor can trap rather than yield undefined memory access.

This is a contiguous, borrowed iterator protocol, **not** support for
arbitrary state machines, generator closures, UTF-8 codepoint iteration by
`for-in`, or universal `next()` dispatch. The Stage-2 compiler and all
native targets still need independent qualification.


## Captured expression lambdas and local closures (hosted compiler)

Lambda syntax is `|name| expression`. The hosted checker supports local non-escaping single-argument expression closures with inline calls, as well as `map_into` and `filter_into` for typed slices with scalar numeric or boolean elements. The input and output buffers belong to
the caller, and the returned `usize` is the number of elements written.

```noqeri
let values: [int; 4] = [1, 2, 3, 4]
let mapped: [int; 4]
let filtered: [int; 4]
let bias = 3
let threshold = 7
let count = map_into(slice(values), slice(mapped), |x| x * x + bias)
let accepted = filter_into(slice(mapped), slice(filtered), |x| x > threshold)
```

The callback captures `bias` or `threshold` by their local name when
executed within the same function. Collection callbacks cannot escape or use arbitrary callable-object dispatch. Local closure bindings are supported in the hosted checker; escaping closures and general first-class callable dispatch are not established. Both
operations evaluate each source element once, check each write against the
output capacity, and fail when a bounded destination is too small.
Compilation through the Stage-2 selfhosted pipeline is not yet supported.
