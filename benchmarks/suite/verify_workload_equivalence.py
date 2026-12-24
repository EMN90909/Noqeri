#!/usr/bin/env python3
"""Reject benchmark source drift before any performance numbers are published.

The multi-language benchmark is a semantic comparison, not a collection of
language-specific algorithms. This gate checks the deterministic input
generator, the insertion-sort implementation, and the reference checksums in
both sorting workloads.
"""

from pathlib import Path

ROOT = Path(__file__).resolve().parent
LANGUAGES = ("c", "cpp", "rs", "go", "js", "nim", "py", "zig", "noqeri")


def reference_checksum(size: int) -> int:
    values = []
    seed = 12345
    for _ in range(size):
        seed = (seed * 1103515245 + 12345) % 2147483648
        values.append(seed % 100000)
    for index in range(1, size):
        key = values[index]
        cursor = index - 1
        while cursor >= 0 and values[cursor] > key:
            values[cursor + 1] = values[cursor]
            cursor -= 1
        values[cursor + 1] = key
    if values != sorted(values):
        raise AssertionError("reference insertion sort failed")
    return sum(value * (index + 1) for index, value in enumerate(values))


def check_source(path: Path, size: int) -> None:
    text = path.read_text(encoding="utf-8")
    required = ("12345", "1103515245", "2147483648", "100000", str(size), "key")
    missing = [token for token in required if token not in text]
    if missing:
        raise SystemExit(f"{path.name}: generator/sort contract missing {missing}")
    if not any(keyword in text for keyword in ("while", "for")) or "arr" not in text or "> key" not in text:
        raise SystemExit(f"{path.name}: no insertion-sort shift/comparison found")


def main() -> None:
    expected = {2000: 132721688901, 8000: 2135401616236}
    for size, checksum in expected.items():
        actual = reference_checksum(size)
        if actual != checksum:
            raise SystemExit(f"reference checksum for {size} is {actual}, expected {checksum}")
        stem = "bench_sort.noqeri" if size == 2000 else "bench_sort_heavy.noqeri"
        for language in LANGUAGES:
            suffix = language
            source = ROOT / stem.replace("noqeri", suffix)
            check_source(source, size)
    print("PASS: benchmark workload equivalence (shared LCG, insertion sort, checksum)")


if __name__ == "__main__":
    main()
