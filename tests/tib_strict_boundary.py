#!/usr/bin/env python3
"""Exact foreign ownership and capability contract qualification."""
import pathlib, subprocess, sys, tempfile
compiler = pathlib.Path(sys.argv[1]).resolve()
main = "\nexport function main(): int { return 0 }\n"
negative = {
 "record-value-arg": ("record Pair { x: i64; y: i64 }\n@abi(\"C\") extern function c_take(p: Pair): int", "-977"),
 "record-value-return": ("record Pair { x: i64; y: i64 }\n@abi(\"C\") extern function c_take(): Pair", "-977"),
 "slice-value-arg": ("// @tib(own=borrowed)\n@abi(\"C\") extern function c_take(p: []u8): int", "-977"),
 "borrowed-no-anchor": ("// @tib(ret=borrowed)\n@abi(\"C\") extern function c_take(): *u8", "-977"),
 "borrowed-consumed-anchor": ("// @tib(own=transferred,ret=borrowed)\n@abi(\"C\") extern function c_take(p: *u8): *u8", "-977"),
 "return-unowned": ("@abi(\"C\") extern function c_create(): *u8", "-977"),
 "return-extra": ("// @tib(ret=owned)\n@abi(\"C\") extern function c_create(): int", "-977"),
 "unknown-cap": ("// @roc(caps=none)\n// @tib(caps=unrecognized)\n@abi(\"C\") extern function c_create(): int", "-977"),
 "forged-cap-key": ("// @roc(caps=network)\n// @tib(notcaps=network)\n@abi(\"C\") extern function c_create(): int", "-977"),
 "missing-cap": ("// @roc(caps=none)\n@abi(\"C\") extern function c_create(): int", "-977"),
 "random-denied": ("// @roc(caps=none)\n// @tib(caps=random)\n@abi(\"C\") extern function c_create(): int", "-975"),
 "caps-none-mixed": ("// @tib(caps=none,random)\n@abi(\"C\") extern function c_create(): int", "-977"),
 "return-duplicate": ("// @tib(ret=owned,ret=borrowed)\n@abi(\"C\") extern function c_create(): *u8", "-977"),
 "ownership-comment": ("@abi(\"C\") extern function c_create(p: *u8 /* *u8 */): int", "-977"),
}
positive = {
 "opaque-pointer": "record Pair { x: i64; y: i64 }\n// @tib(own=borrowed)\n@abi(\"C\") extern function c_take(p: *Pair): int",
 "borrowed-anchor": "// @tib(own=borrowed,ret=borrowed)\n@abi(\"C\") extern function c_take(p: *u8): *u8",
 "return-owned": "// @tib(ret=owned)\n@abi(\"C\") extern function c_create(): *u8",
 "multi-cap": "// @roc(caps=clock,random)\n// @tib(caps=clock,random)\n@abi(\"C\") extern function c_create(): int",
 "double-pointer": "// @tib(own=borrowed)\n@abi(\"C\") extern function c_take(p: **u8): int",
 "comment-inert": "// @tib(own=borrowed)\n@abi(\"C\") extern function c_take(p: *u8 /* *u8 */): int",
 "owned-result-and-parameter": "// @tib(own=transferred,ret=owned,caps=file)\n@abi(\"C\") extern function c_take(p: *u8): *u8",
}
with tempfile.TemporaryDirectory() as tmp:
    d=pathlib.Path(tmp);src=d/"case.noqeri";out=d/"out.o"
    for name,(text,expected) in negative.items():
        src.write_text(text+main)
        for mode in ("check","compile"):
            out.unlink(missing_ok=True)
            r=subprocess.run([str(compiler),mode,str(src)]+([str(out)] if mode=="compile" else []),capture_output=True,text=True,timeout=30)
            code="NQR-ROC1002" if expected=="-975" else "NQR-TIB1004"
            assert r.returncode!=0 and (code in r.stderr or expected in r.stderr) and not out.exists(),(name,mode,r.returncode,r.stderr)
        print("PASS rejected",name)
    for name,text in positive.items():
        src.write_text(text+main)
        r=subprocess.run([str(compiler),"check",str(src)],capture_output=True,text=True,timeout=30)
        assert r.returncode==0,(name,r.stderr)
        print("PASS positive",name)
