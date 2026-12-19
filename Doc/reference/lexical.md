# Lexical Reference (Noqeri v0.1.5.7)

`.noqeri` source files are UTF-8 encoded text. Semicolons (`;`) are optional at statement boundaries. Whitespace and comments may appear between any two tokens.

## Comments

```noqeri
// Single-line comment

/* Multi-line
   block comment */
```

## Identifiers

```text
IDENT := (LETTER | "_") (LETTER | DIGIT | "_")*
```

Identifiers are case-sensitive. New keywords require coordinated updates to the lexer, parser, formatter, editor grammars, and tests.

## Literals

| Kind | Examples | Notes |
| --- | --- | --- |
| **Decimal integer** | `0`, `42`, `1000000` | Defaults to `int` (or inferred contextual integer type). |
| **Hexadecimal integer** | `0xFF`, `0X1a2b` | Case-insensitive `0x`/`0X` prefix. |
| **Floating-point** | `3.14`, `0.001` | Requires digits on both sides of `.`. |
| **String** | `"hello\n"`, `"a\"b"` | Standard UTF-8 string literal with backslash escapes. |
| **Interpolated string** | `f"sum={a + b}"` | Evaluates scalar expressions inside `{...}`; use `{{` and `}}` for literal braces. |
| **Multiline string** | `""" ... """` | Used in native web `style """ ... """` and text blocks. |
| **Boolean & Null** | `true`, `false`, `null` | Built-in literal values. |

## Keywords

### Primary Keywords
- **Declarations:** `module`, `import`, `package`, `as`, `export`, `extern`, `fn`, `function`, `struct`, `record`, `let`, `const`
- **Control Flow:** `if`, `else`, `while`, `repeat`, `for`, `in`, `loop`, `break`, `continue`, `return`, `defer`, `try`, `throw`
- **Safety & Effects:** `unsafe`, `volatile`
- **Literals:** `true`, `false`, `null`

### Contextual Keywords
`mut`, `then`, `frontend`, `web`, `application`, `route`, `navigation`, `style`, `form`, `on` (used in slice mutability, conditional expressions, and native web blocks).

## Operators & Punctuation

| Category | Tokens |
| --- | --- |
| **Arithmetic** | `+`, `-`, `*`, `/`, `%` |
| **Bitwise** | `&`, `\|`, `^`, `~`, `<<`, `>>` |
| **Comparison** | `==`, `!=`, `<`, `<=`, `>`, `>=` |
| **Logical** | `&&`, `\|\|`, `!` |
| **Assignment & Binding** | `:=` (fresh mutable local), `=` (assignment) |
| **Ranges** | `..` (half-open), `..=` (inclusive) |
| **Error & Pointer** | `?` (postfix propagation), `??` (pointer coalesce), `*` (deref), `&` (address-of) |
| **Delimiters** | `( )`, `{ }`, `[ ]`, `,`, `:`, `;`, `.` |

## Attributes

Attributes annotate functions, records, or bindings using `@`:

```noqeri
@noalloc
@noblock
export fn fast_step(x: u32): u32 {
    return x + 1 as u32
}
```

Common attributes include `@noalloc`, `@noblock`, `@packed`, `@align(N)`, and `@extern`. See [Formal Grammar (1.5)](../../Grammar/noqeri.grammar.md) for the complete grammar.
