# noqeri 1.5 grammar

Noqeri keeps a compact, readable syntax across everyday scripting, systems programming, and bare-metal targets while making low-level intent explicit. Semicolons are optional at statement boundaries, types follow names, casts use `as`, error propagation uses postfix `?` (and legacy prefix `try`), and unsafe operations remain explicitly scoped.

## Lexical layer

```text
IDENT          := (LETTER | "_") (LETTER | DIGIT | "_")*
DEC_INTEGER    := DIGIT+
HEX_INTEGER    := "0" ("x" | "X") HEX_DIGIT+
INTEGER        := DEC_INTEGER | HEX_INTEGER
FLOAT          := DIGIT+ "." DIGIT+
STRING         := '"' (ESCAPE | any-character-except-quote)* '"'
LINE_COMMENT   := "//" characters-until-newline
BLOCK_COMMENT  := "/*" characters-until-"*/" "*/"
OP_1_5         := ":=" | ".." | "..=" | "^" | "~" | "<<" | ">>"
```

Whitespace and comments may appear between tokens. `fn` is an alias for `function` and `struct` is an alias for `record`. Contextual keywords `for`, `in`, `loop`, `defer`, `then`, and `mut` retain contextual parsing compatibility.

## Program structure

```text
program        := declaration* EOF

attribute      := "@" IDENT ("(" args? ")")?
declaration    := attribute* modifiers? functionDecl
                | moduleDecl
                | importDecl
                | attribute* recordDecl
                | attribute* letDecl
                | statement

modifiers      := ("export" | "extern")+
moduleDecl     := "module" qualifiedName terminator?
importDecl     := "import" importTarget ("as" IDENT)? terminator?
importTarget   := STRING
                | "package" STRING
qualifiedName  := IDENT ("." IDENT)*
terminator     := ";"

functionDecl   := ("function" | "fn") IDENT genericParams?
                  "(" parameters? ")"
                  (":" type)?
                  ("uses" qualifiedName ("," qualifiedName)*)?
                  (block | "=" expression terminator? | terminator?)

genericParams  := "<" IDENT ("," IDENT)* ">"
parameters     := parameter ("," parameter)*
parameter      := IDENT (":" type)?

recordDecl     := ("record" | "struct") IDENT genericParams? "{" recordField* "}" terminator?
recordField    := IDENT ":" type ("," | terminator)?
```

There are deliberately two import forms and no third module-resolution syntax:

```nqr
import "./local_file.noqeri"
import package "noqeri/supabase"
```

A quoted import resolves relative to the importing source file. `import package` resolves an installed registry package by its `namespace/name` coordinate. Package coordinates may contain ASCII letters, digits, `_` and `-` in each segment and contain exactly one `/`. Versions do not appear in source code: `project.nqon` declares the acceptable version and `noqeri.lock` pins the exact artifact and integrity identity. Compilation never silently changes a dependency version. Network access belongs to `noqeri add` / `noqeri install`; the compiler resolves imports from the immutable package cache and can therefore build offline.

This syntax exists to delete ambiguity between a local file and a registry dependency. It does not introduce aliases, URL imports, install-time scripts, or a second module system.

## Types

```text
type           := pointerType
                | sliceType
                | arrayType
                | namedType

pointerType    := "*" "volatile"? type
sliceType      := "[" "]" type
arrayType      := "[" type ";" INTEGER "]"
namedType      := IDENT
```

Stable integer names are:

```text
u8  u16  u32  u64
 i8  i16  i32  i64
usize  isize
```

The existing `int`, `float`, `bool`, `string`, `null`, and `void` types remain available.

Pointers are written `*T`. A volatile pointee access is written `*volatile T`. `&value` takes an address, `*pointer` dereferences, and indexing scales by the pointee or element size.

Fixed arrays use `[T; N]`; slices use `[]T`. A slice is a pointer-and-length view.

## Values and statements

```text
letDecl        := ("let" | "const") IDENT (":" type)? "=" expression terminator?

statement      := ifStmt
                | whileStmt
                | repeatStmt
                | forStmt
                | returnStmt
                | throwStmt
                | block
                | exprStmt

ifStmt         := "if" expression block ("else" (ifStmt | block))?
whileStmt      := "while" expression block
repeatStmt     := "repeat" expression block
forStmt        := "for" IDENT "in" expression block
returnStmt     := "return" expression? terminator?
throwStmt      := "throw" expression terminator?
block          := "{" declaration* "}"
exprStmt       := expression terminator?
```

`const` bindings cannot be assigned after initialization. `if` and `while` conditions must be `bool`; integers are not silently treated as booleans.

The 0.7 self-host transition intentionally does not treat a syntax spelling as qualified until the self-host parser, semantic analysis, lowering and regression suite agree on it. The bootstrap parser's `repeat count { ... }` compatibility syntax remains a beginner-surface target while Stage-2 parity is completed.

## Expressions

```text
expression     := assignment
assignment     := assignTarget "=" assignment
                | logicalOr

assignTarget   := IDENT
                | postfixTarget
                | "*" unary

postfixTarget  := primary (indexSuffix | memberSuffix)+

logicalOr      := logicalAnd ("||" logicalAnd)*
logicalAnd     := equality ("&&" equality)*
equality       := comparison (("==" | "!=") comparison)*
comparison     := term (("<" | "<=" | ">" | ">=") term)*
term           := factor (("+" | "-") factor)*
factor         := unary (("*" | "/" | "%") unary)*
unary          := ("!" | "-" | "+" | "*" | "&" | "try") unary
                | cast
cast           := postfix ("as" type)*
postfix        := primary (callSuffix | indexSuffix | memberSuffix)*
callSuffix     := "(" arguments? ")"
arguments      := expression ("," expression)*
indexSuffix    := "[" expression "]"
memberSuffix   := "." IDENT

primary        := INTEGER
                | FLOAT
                | STRING
                | "true"
                | "false"
                | "null"
                | IDENT
                | arrayLiteral
                | "(" expression ")"

interpolatedString := "f\"" (text | "{{" | "}}" | "{" expression "}")* "\""

arrayLiteral   := "[" (expression ("," expression)*)? "]"
```

Assignments are valid only to names, fields, indexed elements, or dereferenced pointers. Arbitrary expressions are not assignable.

## Integer conversion rule

Noqeri distinguishes **provably safe implicit conversion** from **explicit conversion**:

- same-type assignment is allowed;
- same-signedness widening is implicit, such as `u8 -> u32`;
- unsigned-to-signed widening is implicit only when the signed destination is strictly wider, such as `u32 -> i64`;
- narrowing is not implicit;
- signed-to-unsigned conversion is not implicit;
- an integer literal may initialize a fixed-width integer when its value is provably in range;
- otherwise use `as` to make the conversion explicit.

Examples:

```nqr
let port: u16 = 8080       // valid: literal fits
let small: u8 = 42
let wide: u32 = small      // valid: safe widening

let count: u64 = 300
let byte: u8 = count       // error: narrowing
let forced: u8 = count as u8
```

The explicit cast communicates that truncation or signedness reinterpretation is intentional.

## Arrays and slices

Array literals infer their element type from their elements. `slice(array)` or `slice(pointer, length)` creates a slice, and `len(value)` accepts arrays and slices.

```nqr
let values: [int; 4] = [1, 2, 3, 4]
let view: []int = slice(values)
print(len(view))
print(view[2])
```

Read-only slice parameters infer the shared-borrow conversion at a call site:

```nqr
function sum(values: []int): int { return values[0] + values[1] }
let values: [int; 2] = [20, 22]
print(sum(values))
```

The compiler lowers this to a checked pointer-and-length view. Non-lexical
last-use analysis ends the borrow after its final read. `.borrow()` and
`.mut_borrow()` are explicit disambiguators for a slice receiver; they do not
add lifetime syntax or release-build bookkeeping.

## Modules and generics

`module name` gives a source file an organizational identity. Local `import "path.noqeri"` resolves recursively relative to the importing file. `import package "namespace/name"` resolves the package entry point from the exact artifact pinned in `noqeri.lock`. The package manager may download and verify an artifact, but the compiler itself never executes arbitrary package install scripts. Imported declarations currently enter one compilation graph; the package form changes resolution, not the language's symbol model.

Generic functions use inferred register-value type parameters:

```nqr
function identity<T>(value: T): T {
    return value
}
```

The bootstrap currently limits generics to values supported by the register-oriented ABI; aggregate monomorphization is not yet implied by this grammar.

## Error propagation

`throw code` and `try expression` provide allocation-free status propagation for integer-returning functions.

```nqr
function openDevice(): isize {
    throw 3
}

function start(): isize {
    let status: isize = try openDevice()
    return status
}
```

A thrown non-negative code is encoded as a negative status. `try` returns from the current function immediately when it receives a negative status.

`?` is the compact equivalent for an integer status expression and also
propagates a compatible borrowed `Result<T>` or `Outcome<T>` payload. The
compiler checks that the enclosing function can return the same error carrier;
there is no implicit exception allocation or conversion.

## String interpolation and collection lambdas

Interpolated strings use `f"..."`. Every `{...}` contains one ordinary scalar
expression, so the same calls, indexing, arithmetic and parentheses used
outside a string work inside it. Literal braces are written `{{` and `}}`.

```noqeri
let values: [int; 2] = [4, 9]
print(f"next={values[0] + 1}, square={values[1] * values[1]}")
```

`map_into(input, output, |item| expression)` and
`filter_into(input, output, |item| predicate)` are non-escaping, allocation-free
slice operations. Their lambda is checked in the caller's scope; captures are
read directly and cannot be stored or passed as a first-class closure.

## Systems built-ins

Atomics, CPU intrinsics, slicing helpers and inline assembly are ordinary call forms rather than separate grammar families:

```text
len(value)
slice(array)
slice(pointer, length)

atomic.load(pointer)
atomic.store(pointer, value)
atomic.exchange(pointer, value)
atomic.compareExchange(pointer, expected, desired)
atomic.fence()

intrinsic("x86.pause")
asm("nop")
```

Atomic operands must be bool, integer, or pointer values no wider than 8 bytes in the current backend.

`record` uses declaration-order, naturally aligned field layout. `extern function` declares a symbol supplied by the embedding/linking environment. `export function` emits the declared name as an externally visible native symbol.

## REV effect capabilities

REV is part of the language's effect system, not a library convention. An effect
declares a typed capability boundary and a function explicitly opts into the
capabilities it may use:

```nqr
effect Clock {
    now() -> i64
}

function readClock() -> i64 uses Clock {
    return Clock.now()
}
```

`Effect.operation(...)` is checked against the declared operation signature and
the enclosing function's `uses` list. Calling an effectful function also
requires the same capability. The compiler lowers the call to an explicit
effect-boundary instruction in NIR; backends cannot silently treat it as an
ordinary pure call. This makes record/replay, simulation, verification,
authorization and deterministic scheduling properties visible to the compiler
and tooling before a runtime is selected.

These are general language facilities for applications, libraries, embedded software, runtimes, concurrency, FFI, kernels, and other performance-sensitive programs. They are not an operating-system-specific dialect.

## Experimental browser-view motion grammar (separate frontend)

The native C++ web build-client and experimental Node view compilers accept
the same additive UI-only declarations:

~~~ebnf
motionDecl    := "motion" IDENT "{" motionField* "}"
motionField   := IDENT ":" (INTEGER | "-" INTEGER | STRING | "true" | "false")
                ("," | ";")?
timelineDecl  := "timeline" IDENT "{" (IDENT ("," | ";")?)+ "}"
~~~

Motion fields are a closed, validated set; target is a simple .class or #id
selector, while trigger is mount, scroll or timeline. Motion timelines list
names of motion declarations with trigger timeline, in playback order.
See [the browser motion contract](../Doc/WEB_MOTION.md) for exact keys,
bounds, accessibility and runtime limits.

These declarations are **not** part of the general-purpose Stage-2 language
grammar. The browser target emits standards-compliant JavaScript animation
modules, and server-side/static web builds reject effects they cannot run.


## Experimental Stage-0-only anonymous records

```text
anonymousRecordLiteral := "{" IDENT ":" expression ("," IDENT ":" expression)* ","? "}"
```

Only inferred scalar local fields are currently lowered; no cross-stage or
portable machine-code support is claimed.


## Experimental Stage-0-only interpolated literals

```text
interpolatedString := 'f"' (text | "{{" | "}}" | "{" IDENT "}")* '"'
```

Interpolation is opt-in and permits scalar named substitutions only. Embedded
NUL and unmatched braces are rejected. Cross-stage parity remains unfinished.


## Experimental Stage-0 cursor `for-in` contract

`for item in cursorPointer { ... }` recognizes a typed pointer to any
record with fields `data: *T`, `length: usize`, `front: usize`, and
`back: usize`, where `T` is a supported scalar. The frontend lowers
to bounded contiguous memory operations and does not consume the cursor.


## Experimental Stage-0 inline expression lambdas

```text
lambdaExpr := "|" IDENT "|" expression
inlineMap  := "map_into" "(" sliceExpr "," sliceExpr "," lambdaExpr ")"
inlineFilter := "filter_into" "(" sliceExpr "," sliceExpr "," lambdaExpr ")"
```

Lambda values cannot escape these two synchronous collection operations.

## Edition 1.5 additions (Stage-0 & Portable C11/LLVM/Native)

```ebnf
walrusDecl     := IDENT (":" type)? ":=" expression terminator?
loopStmt       := "loop" block
rangeForStmt   := "for" IDENT "in" expression (".." | "..=") expression block
deferStmt      := "defer" (block | expression terminator?)
conditionalExp := "if" expression "then" expression "else" expression
comprehension  := "[" IDENT "in" expression ("if" expression)? (":" expression)? "]"
repeatArray    := "[" expression ";" INTEGER "]"
prefixArray    := "[" INTEGER "]" type
checkedRef     := "&" "mut"? type
mutSlice       := "[]" "mut"? type
bitWidthInt    := ("u" | "i") ("1".."64")
bitOr          := bitXor ("|" bitXor)*
bitXor         := bitAnd ("^" bitAnd)*
bitAnd         := shift ("&" shift)*
shift          := term (("<<" | ">>") term)*
```

* Attributes `@noalloc`, `@noblock`, `@abi("...")`, `@section("...")`, `@align(N)`, `@packed`, `@bits(TYPE, order: lsb0|msb0)` annotate declarations and are verified statically.
* Built-in overflow-explicit intrinsics: `wrapping.add(a, b)`, `wrapping.sub(a, b)`, `wrapping.mul(a, b)`, `saturating.add(a, b)`, `saturating.sub(a, b)`, plus `sizeof(T)` / `alignof(T)`.

