#!/usr/bin/env python3
"""Deterministic executable differential test of native NIR and SH Lite vs C11."""
import argparse
import pathlib
import random
import subprocess
import tempfile

p = argparse.ArgumentParser()
p.add_argument("--compiler", required=True)
p.add_argument("--lite", required=True)
p.add_argument("--seed", type=int, default=9137, help="Record this seed to reproduce a failing corpus")
p.add_argument("--clang", help="Also compile and execute the NIR LLVM output")
args = p.parse_args()
rng = random.Random(args.seed)
source = []
prints = []
expected = []
# All expected values are computed independently, not copied from a backend.
for i in range(128):
    a, b, c = (rng.randint(-1000, 1000) for _ in range(3))
    idx = rng.randrange(4)
    vals = [a, b, c, a - b]
    source.append(f"function case{i}(): int {{")
    source.append(f"    let arr: [int; 4] = [{', '.join(map(str, vals))}]")
    source.append(f"    let i: int = {idx}")
    source.append("    let first: int = arr[i]")
    source.append("    arr[i] = first + 17")
    if i % 4 == 0:
        source.append("    if first < 0 { return arr[i] - first }")
        source.append("    return arr[i] + first")
        oracle=17 if vals[idx]<0 else vals[idx]*2+17
    elif i % 4 == 1:
        source.append("    let q: int = first / 7")
        source.append("    let r: int = first % 7")
        source.append("    return q * 101 + r * 11 + arr[i]")
        q = abs(vals[idx]) // 7 * (-1 if vals[idx] < 0 else 1)
        r = vals[idx] - q * 7
        oracle=q*101+r*11+vals[idx]+17
    elif i % 4 == 2:
        source.append("    let total: int = 0")
        source.append("    let j: int = 0")
        source.append("    while j < 4 { if j != i { total = total + arr[j] } j = j + 1 }")
        source.append("    return total + arr[i]")
        oracle=sum(vals)+17
    else:
        source.append("    let x: int = arr[i]")
        source.append("    arr[i] = x * 3")
        source.append("    if first > 0 { if x > 10 { return arr[i] + first } }")
        source.append("    return arr[i] - first")
        oracle=(vals[idx]+17)*3 + (vals[idx] if vals[idx]>0 and vals[idx]+17>10 else -vals[idx])
    source.append("}")
    prints.append(f"print(case{i}())")
    expected.append(str(oracle))
# Real alias/no-alias calls exercise memory invalidation across functions.
source.append("function alias_probe(a: *int, b: *int): int { unsafe { let x: int = a[0] b[0] = x + 19 return x + a[0] } }")
for j in range(32):
    v=rng.randint(-2000,2000)
    other=rng.randint(-2000,2000)
    source.append(f"function pointer_case{j}(): int {{ let a: int = {v} let b: int = {other}")
    source.append("    return alias_probe(&a, &a)" if j%2==0 else "    return alias_probe(&a, &b)")
    source.append("}")
    prints.append(f"print(pointer_case{j}())")
    expected.append(str(v*2+(19 if j%2==0 else 0)))
with tempfile.TemporaryDirectory() as tmp:
    d = pathlib.Path(tmp)
    src = d / "corpus.noqeri"
    src.write_text("\n".join(source + prints) + "\n")
    c_path = d / "corpus.c"
    native = d / "native"
    lite = d / "lite"
    c_bin = d / "c11"
    subprocess.run([args.compiler, "build-exe", str(src), "-o", str(native)], check=True, timeout=60)
    subprocess.run([args.lite, "build-exe", str(src), "-o", str(lite)], check=True, timeout=60)
    subprocess.run([args.compiler, "emit-c", str(src), "-o", str(c_path)], check=True, timeout=60)
    subprocess.run(["cc", "-std=c11", "-O2", str(c_path), "-o", str(c_bin)], check=True, timeout=60)
    backends = [("NIR", native), ("SHLite", lite), ("C11", c_bin)]
    if args.clang:
        ll = d / "corpus.ll"
        llvm_bin = d / "llvm"
        subprocess.run([args.compiler,"compile-llvm",str(src),"-o",str(ll)],check=True,timeout=60)
        runtime = pathlib.Path(__file__).resolve().parent / "nir_platform_runtime.c"
        subprocess.run([args.clang,"-O2",str(ll),str(runtime),"-o",str(llvm_bin)],check=True,timeout=60)
        backends.append(("LLVM",llvm_bin))
    for label, exe in backends:
        actual = subprocess.run([str(exe)], capture_output=True, text=True, check=True, timeout=10).stdout.splitlines()
        assert actual == expected, (label, actual, expected)
        print(f"PASS: {label}, {len(expected)} independent arithmetic/branch/array/alias cases, seed={args.seed}")

    # A dead result must not remove a trapping divide, and alias-independent
    # bounds proof must not erase a mutated index check.
    for label, text in (
        ("unused-divide", "function divide(n: int): int { let unused: int = 9 / n return 42 }\nprint(divide(0))\n"),
        ("bounds-after-mutation", "function bad(): int { let a: [int; 2] = [1,2] let i: int = 0 let x: int = a[i] i = 7 return x + a[i] }\nprint(bad())\n"),
    ):
        src.write_text(text)
        for backend, compiler in (("NIR", args.compiler), ("SHLite", args.lite)):
            exe = d / (label + backend)
            subprocess.run([compiler,"build-exe",str(src),"-o",str(exe)],check=True,timeout=60)
            result = subprocess.run([str(exe)],capture_output=True,timeout=10)
            assert result.returncode != 0 and not result.stdout, (backend,label,result.returncode,result.stdout)
            print(f"PASS: {backend} {label} trapped")
