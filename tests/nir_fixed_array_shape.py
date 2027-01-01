#!/usr/bin/env python3
"""Declared array length/stride may never differ from backing allocation."""
import argparse,pathlib,subprocess,tempfile
p=argparse.ArgumentParser();p.add_argument("compiler");p.add_argument("--lite",action="store_true");a=p.parse_args()
c=pathlib.Path(a.compiler).resolve()
bad={
 "short":"function main():int { let a:[u8;72]=[1 as u8,2 as u8] a[71]=42 as u8 return 0 }",
 "long":"function main():int { let a:[u8;1]=[1 as u8,2 as u8] return 0 }",
 "stride":"function main():int { let a:[i64;2]=[1 as i8,2 as i8] return a[1] as int }",
 "sign":"function main():int { let a:[u8;2]=[1 as i8,2 as i8] return a[1] as int }",
 "assign":"function main():int { let a:[int;4]=[1,2,3,4] a=[1,2] return a[3] }",
 "call":"function f(a:[int;4]):int { return a[3] } print(f([1,2]))",
 "cast":"function main():int { let a:[int;2]=[1,2] let b:[int;4]=a as [int;4] return b[3] }",
 "return":"function f():[int;2] { let a:[int;2]=[1,2] return a } print(f()[0])",
}
good="function f(a:[int;2]):int { return a[0]+a[1] } function main():int { let a:[int;2]=[1,2] let b:[u8;72] b[71]=39 as u8 return f(a)+b[71] as int }"
with tempfile.TemporaryDirectory() as td:
 d=pathlib.Path(td);src=d/"fixture.noqeri";out=d/"out"
 modes=["check","build-exe","compile"]+([] if a.lite else ["emit-c","compile-llvm","compile-arm64"])
 for name,txt in bad.items():
  src.write_text(txt+"\n")
  for mode in modes:
   out.unlink(missing_ok=True)
   cmd=[str(c),mode,str(src)] + ([] if mode=="check" else [str(out)])
   r=subprocess.run(cmd,capture_output=True,timeout=60)
   assert r.returncode!=0 and not out.exists(),(name,mode,r)
  print("PASS rejected",name,"in all",len(modes),"entry paths")
 src.write_text(good+"\n")
 subprocess.run([str(c),"build-exe",str(src),str(out)],check=True,timeout=60)
 assert subprocess.run([str(out)],timeout=10).returncode==42
 print("PASS exact length, uninitialized full backing allocation, same-shape call")
