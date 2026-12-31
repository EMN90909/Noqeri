#!/usr/bin/env python3
"""Create a deterministic, dependency-free Noqeri CI dependency inventory."""
from __future__ import annotations

import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FIND_PACKAGE = re.compile(r"\bfind_package\s*\(\s*([A-Za-z0-9_+.-]+)", re.I)


def inventory() -> dict:
    actions = []
    errors = []
    for path in sorted((ROOT / ".github").rglob("*.y*ml")):
        for line_no, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            if "uses:" not in line:
                continue
            value = line.split("uses:", 1)[1].split("#", 1)[0].strip()
            if value.startswith("./"):
                # Local composite actions and reusable workflows are part of
                # this repository, not third-party dependency coordinates.
                continue
            if not value or "@" not in value:
                errors.append(f"{path.relative_to(ROOT)}:{line_no}: action reference lacks @ref")
                continue
            owner_repo, ref = value.rsplit("@", 1)
            if "/" not in owner_repo or not ref:
                errors.append(f"{path.relative_to(ROOT)}:{line_no}: malformed action reference {value}")
                continue
            actions.append({"workflow": str(path.relative_to(ROOT)), "line": line_no,
                            "action": owner_repo, "ref": ref})

    cmake = set()
    for path in sorted(ROOT.glob("**/CMakeLists.txt")):
        for match in FIND_PACKAGE.finditer(path.read_text(encoding="utf-8")):
            cmake.add(match.group(1))
    lock_files = [str(path.relative_to(ROOT)) for path in sorted(ROOT.glob("**/*lock*"))
                  if path.is_file() and ".git" not in path.parts and "build" not in path.parts]
    return {"schema": 1, "actions": actions, "cmake_packages": sorted(cmake),
            "lock_files": lock_files, "errors": errors}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--output", type=Path,
                        default=ROOT / "build" / "dependency-inventory.json")
    args = parser.parse_args()
    report = inventory()
    if args.check:
        if not (ROOT / "project.nqon").is_file() or not (ROOT / "noqeri.lock").is_file():
            report["errors"].append("project.nqon and noqeri.lock are required")
        if not report["actions"]:
            report["errors"].append("no GitHub Actions dependencies discovered")
        if report["errors"]:
            print("dependency inventory failed:")
            print("\n".join(f"- {error}" for error in report["errors"]))
            return 1
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(f"dependency inventory: {len(report['actions'])} actions, {len(report['cmake_packages'])} CMake packages")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
