#!/usr/bin/env python3
"""Reject unverifiable schema changes and execute checked scalar migration."""
import pathlib, subprocess, tempfile, sys
c = pathlib.Path(sys.argv[1]).resolve()
root = pathlib.Path(__file__).resolve().parent
main = "\nexport function main(): int { return 0 }\n"
negative = {
 "nested-shape-change": "record Left { x: i8 }\nrecord Right { x:i8 }\nrecord StateV1 { value:Left }\nrecord StateV2 { value:Right }",
 "nested-leaf-removed": "record ChildV1 { x:i8; keep:u8 }\nrecord ChildV2 { keep:u8 }\nrecord StateV1 { child:ChildV1 }\nrecord StateV2 { child:ChildV2 }",
 "nested-new-no-default": "record Other { x:i8 }\nrecord StateV1 { x:i8 }\nrecord StateV2 { x:i8; extra:Other }",
 "nested-inline-default": "record Child { x:i8 }\nrecord StateV1 { x:i8 }\nrecord StateV2 { x:i8\n child:Child // = 0\n}",
 "nested-array-of-records": "record Child { x:i8 }\nrecord StateV1 { data:[Child;2] }",
 "nested-to-scalar": "record Child { x:i8 }\nrecord StateV1 { data:Child }\nrecord StateV2 { data:i8 }",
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
 "nested": "record ChildV1 { x:i8 }\nrecord ChildV2 { x:i16\n y:bool // = true\n}\nrecord StateV1 { child:ChildV1; n:u8 }\nrecord StateV2 { n:u16; child:ChildV2 }",
 "nested-two-instances": "record Child { x:i8 }\nrecord StateV1 { left:Child; right:Child }\nrecord StateV2 { right:Child; left:Child }",
 "nested-new-with-default": "record Child { x:i8 // = -2\n}\nrecord StateV1 { n:u8 }\nrecord StateV2 { n:u16; added:Child }",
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
