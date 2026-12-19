# Control Flow, Closures & Comprehensions (Noqeri v0.1.5.7)

Noqeri provides predictable, readable control flow without hidden runtime overhead. Condition parentheses are optional on `if` and `while`.

## Conditionals (`if` / `else`)

```noqeri
fn classify(score: int): string {
    if score >= 90 {
        return "A"
    } else if score >= 70 {
        return "B"
    } else {
        return "C"
    }
}
```

Inline conditional expressions are also supported:

```noqeri
let label = if active then "on" else "off"
```

## Loops

### 1. Counted Repetition (`repeat`)

Use `repeat` when you want to run a block a fixed number of times. The count is evaluated once; zero or negative counts execute zero iterations:

```noqeri
total := 0
repeat 4 {
    total = total + 3
}
// total == 12
```

### 2. Conditional Loops (`while`) & Infinite Loops (`loop`)

```noqeri
remaining := 3
while remaining > 0 {
    remaining = remaining - 1
}

steps := 0
loop {
    steps = steps + 1
    if steps >= 5 {
        break
    }
}
```

`break` exits the innermost loop; `continue` skips to the next iteration.

### 3. Collection & Range Iteration (`for-in`)

`for-in` iterates over fixed arrays, slices, scalar `list<T>`, `List<int>`, ranges (`0..10`, `0..=10`), and pointer-backed cursor iterators (`Iterator<T>`):

```noqeri
numbers := [5, 10, 15]
sum := 0
for n in numbers {
    if n == 10 {
        continue
    }
    sum = sum + n
}
```

```noqeri
for i in 0..5 {
    print(f"i={i}")
}
```

## Deterministic Cleanup (`defer`)

`defer` schedules a statement or block to execute in **LIFO (last-in, first-out)** order when the enclosing scope exits—whether normally, via `return`, `?`, `break`, or `continue`:

```noqeri
fn process(): int {
    items := [1, 2, 3]
    defer items.drop()

    if items.size() == 0 {
        return 0 // items.drop() still runs here
    }
    return items.size()
}
```

## Local Closures & Comprehensions

### Bounded Expression Closures

Noqeri supports locally bound, non-escaping single-argument expression closures (`|x| expr`) with lexical scalar captures, as well as `map_into` / `filter_into` callbacks:

```noqeri
fn apply_bias(x: int): int {
    bias := 3
    add := |v| v + bias
    return add(x)
}
```

> **Boundary:** Escaping first-class closures and general indirect function-pointer calls are not part of the v0.1.5.7 hosted surface.

### Source-First Comprehensions

```noqeri
let source = [1, 2, 3, 4, 5]
let doubled_evens = [x in source if x % 2 == 0: x * 2]
```

See [Language Reference](../LANGUAGE_REFERENCE.md) and [Implementation Status](../SYNTAX_IMPLEMENTATION_STATUS.md) for Stage-2 parity details.
