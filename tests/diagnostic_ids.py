#!/usr/bin/env python3
"""Guard stable compiler diagnostic identifiers against semantic reuse."""

from __future__ import annotations

import pathlib
import re


ROOT = pathlib.Path(__file__).resolve().parents[1]
CALL = re.compile(r'\.error\(\s*"(NQR-[A-Z]+\d+)"[^\n]*?"([^"]+)"')


def main() -> int:
    occurrences: dict[str, list[tuple[pathlib.Path, str]]] = {}
    for directory in (ROOT / "Compiler", ROOT / "Include"):
        for path in directory.rglob("*"):
            if not path.is_file():
                continue
            try:
                source = path.read_text(encoding="utf-8")
            except UnicodeDecodeError:
                continue
            for match in CALL.finditer(source):
                occurrences.setdefault(match.group(1), []).append((path, match.group(2)))

    # These identifiers form a public machine-readable contract. Each is
    # deliberately assigned to one compiler failure class; the assertions
    # prevent the collision that previously reused K5206/K5207 for Clang.
    contracts = {
        "NQR-K5206": "Etch received an unspecialized generic function",
        "NQR-K5207": "conflicting Etch instantiations",
        "NQR-K5210": "LLVM toolchain executable could not be launched",
        "NQR-K5211": "LLVM rejected the generated native source",
    }
    for code, prefix in contracts.items():
        found = occurrences.get(code, [])
        if not found:
            raise AssertionError(f"missing registered diagnostic {code}")
        conflicts = [(str(path.relative_to(ROOT)), message) for path, message in found if not message.startswith(prefix)]
        if conflicts:
            raise AssertionError(f"{code} is reused for another meaning: {conflicts}")

    print("diagnostic identifier contracts: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
