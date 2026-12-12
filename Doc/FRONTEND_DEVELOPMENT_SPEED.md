# Fast frontend development

Use the checked development pipeline:

```sh
noqeri check app.noqeri --dev --time-passes
noqeri check app.noqeri --dev --watch
noqeri check app.noqeri --dev --session --json
noqeri build-exe app.noqeri build/app --dev --time-passes
noqeri web compile ./app ./build/app --dev --time-passes
noqeri web compile ./app ./build/app --release --time-passes
```

The session emits a JSON line immediately and after each newline on stdin; send
`quit` or close stdin to exit. Watch checks the graph every 500 ms and emits
changed results. Exact dependency contents and resolved paths are checked each
time; successful unchanged graphs skip semantic and NIR passes. Changed graphs
reuse parsed unchanged modules but still run whole-program semantic analysis.
The parse cache is process-local, content-validated, bounded to 512 entries and
16 MiB of source text (AST memory is additional). No persistent success marker
bypasses safety verification.

The ordinary check command defaults to O0 unless an explicit optimization flag is supplied. Development mode uses O0, skips the redundant post-optimization validation only
when the optimizer performs no work, and preserves the first safety/Leash/IR
validation. Explicit optimization flags can override --dev in CLI order.

Native web compilation separates the engine and the generated app translation
unit. Install ccache for cross-process engine reuse. Without it the compiler
still works but recompiles the engine. Use --no-cache or NOQERI_WEB_CACHE=0 to
disable ccache. The native web path is POSIX only, and defaults to O2 for
compatibility; --dev selects O0. Static rendering avoids rewriting byte-identical
outputs. It still renders each route; this is not route-level incremental
rendering or browser hot-module replacement.

The frontend-incremental workflow records cold checks, warm checks, dependency
edits, and native web cold/edit builds. These synthetic results do not establish
the cause or magnitude of a specific 31-minute Tern project build. Profile that
project with --time-passes before making production performance claims.

Cold frontend work also avoids generic instantiation when there are no templates,
indexes inferred private-parameter call sites by callee, and propagates effect
contracts with a reverse-edge worklist. Standard import search results are reused
within each graph load only.

Parallel local sibling parsing uses bounded batches (128 candidates, up to 8 automatic workers, 32 explicit workers). The ordinary loader revalidates each file's bytes and assigns deterministic source IDs. Failed speculative parses are rechecked serially for exact diagnostics. Use --no-parallel or -j 1 to disable it. This is not yet separate parallel module type checking.

The native backend profiler separates FFI setup, Etch specialization, C or LLVM input lowering, and the external compile/link process. LLVM external compile/link includes optimization; use O0/O3 comparisons to isolate that cost. The benchmark compares matched C/LLVM builds and executes the binaries to confirm output.
