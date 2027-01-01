#!/usr/bin/env python3
"""Reject unverifiable schema changes and execute checked scalar migration."""
import pathlib, subprocess, tempfile, sys
c = pathlib.Path(sys.argv[1]).resolve()
root = pathlib.Path(__file__).resolve().parent
main = "\nexport function main(): int { return 0 }\n"
negative = {
 "removed": "record StateV1 { count: i32; retained: i32 }\nrecord StateV2 { count: i32 }",
 "array-type-change": "record StateV1 { data: [u8; 4] }\nrecord StateV2 { data: [i32; 4] }",
 "array-length-change": "record StateV1 { data: [u8; 4] }\nrecord StateV2 { data: [u16; 5] }",
 "array-scalar-change": "record StateV1 { data: [u8; 1] }\nrecord StateV2 { data: u8 }",
 "array-narrowing": "record StateV1 { data: [i16; 2] }\nrecord StateV2 { data: [i8; 2] }",
 "array-new-no-default": "record StateV1 { count: i32 }\nrecord StateV2 { count: i32; data: [u8; 2] }",
 "array-default-overflow": "record StateV1 { count: i32 }\nrecord StateV2 { count: i32\n data: [u8; 2] // = 256\n}",
 "fake-default": "record StateV1 { count: i32 }\nrecord StateV2 { count: i32\n extra: i32 // not a default = missing\n}",
 "bare-migration": "// @lse(migrate=true)\nrecord StateV1 { count: int }\nrecord StateV2 { count: i32 }",
 "default-overflow": "record StateV1 { count: i32 }\nrecord StateV2 { count: i32\n extra: u8 // = 256\n}",
 "unsigned-negative": "record StateV1 { count: i32 }\nrecord StateV2 { count: i32\n extra: u8 // = -1\n}",
 "signed-underflow": "record StateV1 { count: i32 }\nrecord StateV2 { count: i32\n extra: i8 // = -129\n}",
 "zero-version": "record StateV0 { count: i32 }",
}
positive = {
 "widen-reorder": "record StateV1 { count: i32; other: u8 }\nrecord StateV2 { other: u16; count: int }",
 "default": "record StateV1 { count: i32 }\nrecord StateV2 { count: int\n extra: i8 // = -128\n}",
 "arrays": "record StateV1 { data: [u8; 4]; nums: [i8; 2] }\nrecord StateV2 { nums: [i16; 2]; data: [u16; 4] }",
 "array-default": "record StateV1 { count: i32 }\nrecord StateV2 { count: int\n data: [i8; 3] // = -2\n}",
 "boolean": "record StateV1 { count: i32 }\nrecord StateV2 { count: int\n extra: bool // = true\n}",
}
with tempfile.TemporaryDirectory() as td:
 d=pathlib.Path(td);src=d/"case.noqeri";out=d/"case.o"
 for name,text in negative.items():
    src.write_text(text+main)
    for mode in ("check","compile"):
        out.unlink(missing_ok=True)
        r=subprocess.run([str(c),mode,str(src)]+([str(out)] if mode=="compile" else []),capture_output=True,text=True,timeout=30)
        assert r.returncode!=0 and ("-976" in r.stderr or "NQR-LSE1003" in r.stderr) and not out.exists(),(name,mode,r.returncode,r.stderr)
    print("PASS rejected",name)
 for name,text in positive.items():
    src.write_text(text+main)
    r=subprocess.run([str(c),"check",str(src)],capture_output=True,text=True,timeout=30)
    assert r.returncode==0,(name,r.stderr)
    print("PASS positive",name)
 if c.name.find("shlite")==-1:
    subprocess.run([str(c),"build-exe","--unsafe",str(root/"lse_scalar_migration.noqeri"),str(d/"app")],check=True,timeout=60)
    assert subprocess.check_output([str(d/"app")],text=True,timeout=15).strip()=="0"
    print("PASS actual signed/unsigned widened state, reordering, default value, and untouched destination on failure")
