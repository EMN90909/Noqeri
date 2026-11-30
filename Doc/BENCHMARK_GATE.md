# §11 benchmark gate

Run the local gate from the repository root after each workstream:

```sh
python3 benchmarks/suite/median_gate.py --report /tmp/noqeri-median-gate.json
```

The gate performs two warmups and five timed runs, reports the median, checks
the workload checksum, and blocks results more than 2% slower than the recorded
baseline. Historical LLVM-AOT baselines are:

| Workload | Baseline | Additional target |
|---|---:|---|
| modulo | `0.007266s` | regression limit only |
| matrix | `0.008265s` | D1 target is at least 20% faster (`≤0.006612s`) |
| sorting | not recorded | checksum and median recorded when qualified |
| image | not recorded | checksum and median recorded when qualified |

If `clang` or the Noqeri LLVM binary is unavailable, the default gate records
`untested` and exits without claiming a pass. Use `--require-llvm` on a
qualification machine; missing LLVM then fails the command. A fail-closed
compiler invocation is not execution evidence.

The repository workflow `.github/workflows/llvm-benchmark-gate.yml` installs
clang/LLD, verifies ThinLTO flags, links the generated assembly with the same
clang driver, and prints the JSON report as a workload table. It fails unless
checksums, the 2% regression gate and the matrix D1 target all pass.

CUDA is tracked separately as `untested` until `nvcc` compiles and executes a
qualifying workload. CUDA does not block this CPU-only qualification workflow.
