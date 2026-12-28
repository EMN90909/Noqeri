#!/usr/bin/env python3
"""Guard stable compiler diagnostic identifiers against semantic reuse."""

from __future__ import annotations

import json
import os
import pathlib
import re
import subprocess
import sys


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

    sync_res = subprocess.run(
        [sys.executable, str(ROOT / "scripts" / "sync_diagnostic_catalog.py"), "--check"],
        cwd=ROOT,
        capture_output=True,
        text=True,
        check=False,
    )
    if sync_res.returncode != 0:
        raise AssertionError(
            f"diagnostic catalog sync check failed:\n{sync_res.stdout}\n{sync_res.stderr}"
        )

    core_src = (ROOT / "Compiler" / "core.cpp").read_text(encoding="utf-8")
    cli_src = (ROOT / "Compiler" / "bootstrap" / "cli_host.cpp").read_text(encoding="utf-8")
    if re.search(r"else\s+if\s*\([^)]*NQR-", core_src):
        raise AssertionError("diagnostic if/else ladder reintroduced in Compiler/core.cpp")
    if "kDiagnosticHelp" in core_src:
        raise AssertionError("legacy kDiagnosticHelp table reintroduced in Compiler/core.cpp")
    if re.search(r"kTable\s*\[", cli_src) or re.search(r"else\s+if\s*\([^)]*NQR-", cli_src):
        raise AssertionError("duplicated diagnostic table/ladder reintroduced in cli_host.cpp")

    stage0_bin = pathlib.Path(os.environ.get("NOQERI_STAGE0_BIN", str(ROOT / "build-werror" / "noqeri")))
    selfhost_bin = pathlib.Path(os.environ.get("NOQERI_SELFHOST_BIN", str(ROOT / "build-selfhost-native" / "noqeri-stage4-native")))

    def check_explain(binary: pathlib.Path, label: str) -> dict[str, str]:
        outputs: dict[str, str] = {}
        for args, tag in (
            (["explain", "NQR-L1001"], "known_text"),
            (["explain", "NQR-L1001", "--format=json"], "known_json"),
            (["explain", "NQR-Z9999"], "unknown_text"),
            (["explain", "NQR-Z9999", "--format=json"], "unknown_json"),
            (["explain", "NOE-L1001", "--format=json"], "noe_json"),
            (["explain", "RIC-L1001", "--format=json"], "ric_json"),
        ):
            res = subprocess.run([str(binary), *args], cwd=ROOT, capture_output=True, text=True, check=False)
            if res.returncode != 0:
                raise AssertionError(f"{label} {' '.join(args)} failed ({res.returncode}): {res.stderr}")
            outputs[tag] = res.stdout

        known_obj = json.loads(outputs["known_json"])
        if known_obj["code"] != "NQR-L1001" or known_obj["title"] != "unterminated_string":
            raise AssertionError(f"{label} NQR-L1001 mismatch: {known_obj}")
        unknown_obj = json.loads(outputs["unknown_json"])
        if unknown_obj["code"] != "NQR-Z9999" or unknown_obj["title"] != "diagnostic_code":
            raise AssertionError(f"{label} NQR-Z9999 fallback mismatch: {unknown_obj}")
        if outputs["noe_json"] != outputs["known_json"]:
            raise AssertionError(f"{label} NOE-L1001 did not normalize to NQR-L1001")
        if outputs["ric_json"] != outputs["known_json"]:
            raise AssertionError(f"{label} RIC-L1001 did not normalize to NQR-L1001")
        return outputs

    stage0_out: dict[str, str] | None = None
    if stage0_bin.is_file() and os.access(stage0_bin, os.X_OK):
        stage0_out = check_explain(stage0_bin, "stage0")
        chk = subprocess.run(
            [str(stage0_bin), "check", "--json", "--unknown-flag-for-test"],
            cwd=ROOT,
            capture_output=True,
            text=True,
            check=False,
        )
        if chk.returncode == 0:
            raise AssertionError("stage0 check accepted unknown option")
        chk_obj = json.loads(chk.stdout)
        if not chk_obj.get("diagnostics") or chk_obj["diagnostics"][0].get("code") != "NQR-C0004":
            raise AssertionError(f"stage0 check --json unexpected output: {chk.stdout}")

    if selfhost_bin.is_file() and os.access(selfhost_bin, os.X_OK):
        selfhost_out = check_explain(selfhost_bin, "selfhost")
        if stage0_out is not None:
            for tag, expected in stage0_out.items():
                if selfhost_out[tag] != expected:
                    raise AssertionError(
                        f"stage0 vs selfhost explain parity mismatch ({tag}):\nstage0: {expected!r}\nselfhost: {selfhost_out[tag]!r}"
                    )

    print("diagnostic identifier contracts: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
