#!/usr/bin/env python3
"""Assert safety-specific diagnostics and fail-closed object output in both compilers."""
import argparse
import pathlib
import re
import subprocess
import tempfile

# Matching a specific safety diagnostic prevents syntax failures masquerading as tests.
CASES = [
    ("stack-return", "function escape(): *int { let x: int = 7 return &x }\nexport function main(): int { return 0 }\n", r"-942"),
    ("stack-copy-return", "function escape(): *int { let x: int = 7 let p: *int = &x let q: *int = p return q }\nexport function main(): int { return 0 }\n", r"-942"),
    ("stack-branch-return", "function escape(n: int): *int { let x: int = 8 let y: int = 9 let p: *int = &x if n > 0 { p = &y } return p }\nexport function main(): int { return 0 }\n", r"-942"),
    ("stack-loop-return", "function escape(n: int): *int { let x: int = 7 let p: *int = &x let i: int = 0 while i < n { i = i + 1 } return p }\nexport function main(): int { return 0 }\n", r"-942"),
    ("unscoped-deref", "function read(p: *int): int { return p[0] }\nprint(42)\n", r"-209"),
    ("undeclared-effect", "effect Sensor { read() -> int }\nfunction f(): int { return Sensor.read() }\nprint(f())\n", r"-209"),
    ("roc-indirect", """// @roc(caps=clock)
effect Http { http_get() -> int }
function leaf() -> int uses Http { return Http.http_get() }
function intermediate() -> int uses Http { return leaf() }
export function main() -> int uses Http { return intermediate() }
""", r"NQR-ROC1002|-975"),
    ("roc-unknown", """// @roc(caps=clock,file,network)
effect Mystery { mystery_op() -> int }
export function main() -> int uses Mystery { return Mystery.mystery_op() }
""", r"NQR-ROC1002|-975"),
    ("lse-narrow", """record StateV12 { count: int }
record StateV13 { count: i32 }
export function main(): int { return 0 }
""", r"NQR-LSE1003|-976"),
    ("lse-required-field", """record StateV1 { count: i32 }
record StateV2 { count: i32
    extra: i32 }
export function main(): int { return 0 }
""", r"NQR-LSE1003|-976"),
    ("tib-missing-ownership", """@abi("C") extern function c_buf(p: *u8): int
export function main(): int { return 0 }
""", r"NQR-TIB1004|-977"),
    ("tib-second-pointer", """// @tib(own=borrowed)
@abi("C") extern function c_copy(dst: *u8, src: *u8): int
export function main(): int { return 0 }
""", r"NQR-TIB1004|-977"),
    ("tib-roc-mismatch", """// @roc(caps=clock)
// @tib(own=borrowed, caps=network)
@abi("C") extern function c_net(p: *u8): int
export function main(): int { return 0 }
""", r"NQR-ROC1002|-975"),
    ("roc-string-not-contract", """// @roc(caps=clock)
effect Http { http_get() -> int }
export function main() -> int uses Http {
    let text = "@roc(caps=network)"
    return Http.http_get()
}
""", r"NQR-ROC1002|-975"),
    ("roc-unknown-capability-token", """// @roc(caps=clok)
export function main(): int { return 0 }
""", r"NQR-ROC1002|-975"),
    ("roc-duplicate-contract", """// @roc(caps=clock)
// @roc(caps=network)
effect Http { http_get() -> int }
export function main() -> int uses Http { return Http.http_get() }
""", r"NQR-ROC1002|-975"),
    ("lse-reverse-narrow", """record StateV2 { count: i32 }
record StateV1 { count: int }
export function main(): int { return 0 }
""", r"NQR-LSE1003|-976"),
    ("lse-string-not-migration", """record StateV1 { count: int }
record StateV2 { count: i32 }
export function main(): int {
    let text = "@lse(migrate=true)"
    return 0
}
""", r"NQR-LSE1003|-976"),
    ("tib-reuse-annotation", """// @tib(own=borrowed)
@abi("C") extern function c_first(a: *int): int
@abi("C") extern function c_second(a: *int): int
export function main(): int { return 0 }
""", r"NQR-TIB1004|-977"),
    ("tib-multiline-missing", """@abi("C") extern function c_second(
    a: *int
): int
export function main(): int { return 0 }
""", r"NQR-TIB1004|-977"),
    ("tib-fake-ownership-token", """// @tib(own=unowned)
@abi("C") extern function c_second(a: *int): int
export function main(): int { return 0 }
""", r"NQR-TIB1004|-977"),
    ("roc-block-comment-not-contract", """// @roc(caps=clock)
/*
// @roc(caps=network)
*/
effect Http { http_get() -> int }
export function main() -> int uses Http { return Http.http_get() }
""", r"NQR-ROC1002|-975"),
    ("lse-block-comment-not-migration", """/*
// @lse(migrate=true)
*/
record StateV1 { count: int }
record StateV2 { count: i32 }
export function main(): int { return 0 }
""", r"NQR-LSE1003|-976"),
    ("lse-tab-keyword", """record\tStateV1 { count: int }
record\tStateV2 { count: i32 }
export function main(): int { return 0 }
""", r"NQR-LSE1003|-976"),
    ("lse-inline-fields", """record StateV1 { first: int; count: int }
record StateV2 { first: int; count: i32 }
export function main(): int { return 0 }
""", r"NQR-LSE1003|-976"),
    ("tib-tab-keyword", """@abi("C") extern\tfunction c_bad(a: *int): int
export function main(): int { return 0 }
""", r"NQR-TIB1004|-977"),
    ("tib-newline-keyword", """@abi("C") extern
function c_bad(a: *int): int
export function main(): int { return 0 }
""", r"NQR-TIB1004|-977"),
]

# Valid source variants must not be rejected by a formatting-only change.
POSITIVE_CHECKS = [
    ("lse-reverse-widen", """record StateV2 { count: int }
record StateV1 { count: i32 }
export function main(): int { return 0 }
"""),
    ("tib-multiline-owned", """// @tib(own=borrowed)
@abi("C") extern
function c_buf(
    a: *int
): int
export function main(): int { return 0 }
"""),
    ("tib-split-abi-attribute", """// @tib(own=transferred)
@abi("C")
extern fn c_free(a: *u8): void
export function main(): int { return 0 }
"""),
    ("tib-comments-inert", """// extern function ignored(p: *int): int
export function main(): int { let text = "extern function ignored(p: *int): int" return 0 }
"""),
    ("roc-block-comment-inert", """/*
// @roc(caps=clock)
*/
 // @roc(caps=network)
effect Http { http_get() -> int }
export function main() -> int uses Http { return Http.http_get() }
"""),
]

def command(cmd):
    return subprocess.run(cmd, capture_output=True, text=True, timeout=45)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True)
    parser.add_argument("--lite", required=True)
    args = parser.parse_args()
    failures = []
    passed = 0
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        for backend, compiler in (("NIR", args.compiler), ("SHLite", args.lite)):
            # Positive control exercises real build and executable, not compiler help.
            src = root / "positive.noqeri"
            src.write_text("// @roc(caps=stdout)\nfunction f(): int { return 42 }\nprint(f())\n")
            exe = root / f"{backend}-positive"
            r = command([compiler, "build-exe", str(src), "-o", str(exe)])
            assert r.returncode == 0 and exe.is_file(), (backend, r.stdout, r.stderr)
            r = command([str(exe)])
            assert r.returncode == 0 and r.stdout.strip() == "42", (backend, r.stdout, r.stderr)
            for name, text in POSITIVE_CHECKS:
                src = root / f"{name}.noqeri"
                src.write_text(text)
                r = command([compiler, "check", str(src)])
                if r.returncode != 0:
                    failures.append(f"{backend}/{name}/positive: {r.stdout.strip()} {r.stderr.strip()}")
            for name, text, diagnostic in CASES:
                src = root / f"{name}.noqeri"
                src.write_text(text)
                for verb in ("check", "compile", "build-exe"):
                    out = root / f"{backend}-{name}-{verb}.out"
                    argv = [compiler, verb, str(src)]
                    if verb != "check":
                        argv += ["-o", str(out)]
                    r = command(argv)
                    log = r.stdout + r.stderr
                    if r.returncode <= 0 or not re.search(diagnostic, log) or out.exists():
                        failures.append(f"{backend}/{name}/{verb}: status={r.returncode}, output={out.exists()}, diagnostic={log.strip()}")
                    else:
                        passed += 1
    for failure in failures:
        print("FAIL:", failure)
    print(f"Adversarial compile decisions: {passed} passed, {len(failures)} failed; 2 executable positive controls and {len(POSITIVE_CHECKS)*2} positive source controls")
    if failures:
        raise SystemExit(1)

if __name__ == "__main__":
    main()
