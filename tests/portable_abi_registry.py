#!/usr/bin/env python3
"""Portable-C ABI regression checks for the typed native provider registry."""

from __future__ import annotations

import pathlib
import subprocess
import sys
import tempfile


ROOT = pathlib.Path(__file__).resolve().parents[1]


def run(*args: str, check: bool = True) -> subprocess.CompletedProcess[str]:
    result = subprocess.run(args, cwd=ROOT, text=True, capture_output=True)
    if check and result.returncode:
        raise AssertionError(
            f"command failed ({result.returncode}): {' '.join(args)}\n"
            f"stdout:\n{result.stdout}\nstderr:\n{result.stderr}"
        )
    return result


def compile_c(source: pathlib.Path, output: pathlib.Path) -> None:
    run(
        "cc",
        "-std=c11",
        "-I",
        str(ROOT / "Include"),
        "-O2",
        "-Werror",
        "-Wno-unused-function",
        "-Wno-unused-variable",
        "-Wno-unused-label",
        "-Wno-misleading-indentation",
        "-c",
        str(source),
        "-o",
        str(output),
    )


def main() -> int:
    compiler = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build" / "noqeri")
    if not compiler.exists():
        raise SystemExit(f"compiler does not exist: {compiler}")

    with tempfile.TemporaryDirectory(prefix="noqeri-abi-registry-") as directory:
        temp = pathlib.Path(directory)
        for fixture in ("portable_http_abi", "portable_websocket_abi"):
            generated = temp / f"{fixture}.c"
            run(str(compiler), "emit-c", str(ROOT / "tests" / f"{fixture}.noqeri"), str(generated), "-O0")
            text = generated.read_text()
            assert "extern int64_t " not in text
            assert "(...);" not in text
            compile_c(generated, temp / f"{fixture}.o")

        mail = temp / "mail.c"
        run(str(compiler), "emit-c", str(ROOT / "tests" / "portable_mail_abi.noqeri"), str(mail), "-O0")
        compile_c(mail, temp / "mail.o")

        ai = temp / "ai.c"
        run(
            str(compiler),
            "emit-c",
            str(ROOT / "examples" / "simplicity" / "ai_native_gemm.noqeri"),
            str(ai),
            "-O0",
        )
        ai_text = ai.read_text()
        assert "noqeri/ai_framework_c.h" in ai_text
        assert "nq_ai_gemm(const nq_ai_gemm_request*)" in ai_text
        compile_c(ai, temp / "ai.o")

        collections = temp / "collections.c"
        run(
            str(compiler),
            "emit-c",
            str(ROOT / "tests" / "owned_collections_native.noqeri"),
            str(collections),
            "-O0",
            "--unsafe",
        )
        collection_text = collections.read_text()
        assert "nq_collection_new(int64_t)" in collection_text
        compile_c(collections, temp / "collections.o")

        mismatched = temp / "mismatched.noqeri"
        mismatched.write_text(
            "extern function nq_ai_gemm(value: int): isize\n"
            "unsafe { nq_ai_gemm(1) }\n",
            encoding="utf-8",
        )
        mismatch = run(
            str(compiler), "emit-c", str(mismatched), str(temp / "mismatched.c"),
            "-O0", check=False,
        )
        assert mismatch.returncode != 0
        assert "NQR-C8212" in mismatch.stderr

        shadow = temp / "shadow.c"
        run(
            str(compiler),
            "emit-c",
            str(ROOT / "tests" / "beginner_growable_shadowing_check.noqeri"),
            str(shadow),
            "-O0",
        )
        compile_c(shadow, temp / "shadow.o")

        partition = temp / "partition.noqeri"
        partition.write_text('@partition(strategy: "block", nodes: 2) let dataset: [i64; 16]\n')
        rejected = run(str(compiler), "build", str(partition), str(temp / "partition.o"), check=False)
        assert rejected.returncode != 0
        assert "NQR-PGAS301" in rejected.stderr

    print("portable typed ABI registry: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
