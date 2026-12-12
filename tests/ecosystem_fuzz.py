#!/usr/bin/env python3
"""Reproducible differential corpus for portable library correctness."""
import json
import pathlib
import random
import subprocess
import sys

nq=pathlib.Path(sys.argv[1]).resolve()
root=pathlib.Path(sys.argv[2]).resolve()
root.mkdir(parents=True,exist_ok=True)
rng=random.Random(0x4E4F5145)
HEADER='function require(ok: bool): void { if !ok { print("NOQERI_TEST_FAILURE") } }\n'
def array(name, data):
    values=list(data) or [0]
    return f"let {name}: [u8; {len(values)}] = [" + ", ".join(f"{v} as u8" for v in values) + "]\n"
def sl(name,n):
    return f"slice(&{name}[0 as usize], {n} as usize)"
def run(args,cwd):
    p=subprocess.run([str(x) for x in args],cwd=cwd,capture_output=True,text=True,timeout=180)
    print(p.stdout,p.stderr,end="")
    if p.returncode: raise RuntimeError(f"command failed: {args}")
    return p.stdout
def check_output(out):
    if "NOQERI_TEST_FAILURE" in out or "fuzz corpus: OK" not in out: raise RuntimeError("corpus failed")
def qualify(name,src,body):
    repo=root/name
    subprocess.run(["git","clone","--depth","1",f"https://github.com/EMN90909/{name}.git",str(repo)],check=True,timeout=120)
    p=repo/"tests"/"generated_ecosystem_fuzz.noqeri"
    p.write_text(f'import "../src/{src}.noqeri"\n'+HEADER+body+'\nprint("fuzz corpus: OK")\n')
    run([nq,"check",p],repo)
    for opt in ("-O0","-O3"): check_output(run([nq,"run",p,opt],repo))
    for backend in ("c","llvm"):
        exe=repo/f"fuzz-{backend}"
        run([nq,"build-exe",p,exe,f"--backend={backend}","-O3"],repo)
        check_output(run([exe],repo))
def accepted(data):
    try:
        json.loads(data.decode("utf-8"),parse_constant=lambda v: (_ for _ in ()).throw(ValueError(v)))
        return True
    except (UnicodeDecodeError,ValueError): return False

json_cases=[]
for i in range(48):
    doc=json.dumps({"id":rng.randint(-1000000000,1000000000),"text":rng.choice(["é","漢字","hello\nworld",'"', ""]), "values":[rng.choice([None,True,False,rng.random(),rng.randrange(100)]) for _ in range(rng.randrange(5))]},ensure_ascii=bool(i%2),separators=(",",":")).encode()
    json_cases += [doc,doc+b"x",doc[:-1]]
json_cases += [bytes(rng.randrange(256) for _ in range(rng.randrange(1,24))) for _ in range(64)]
body=[]
for i,data in enumerate(json_cases):
    n=f"j{i}";body.append(array(n,data))
    expected="true" if accepted(data) else "false"
    body.append(f"require(jsonValidateDocument({sl(n,len(data))}) == {expected})\n")
qualify("noqeri-json","json","".join(body))
print("JSON differential cases:",len(json_cases))

values=[0,1,127,128,255,16383,16384,(1<<63)-1,1<<63,(1<<64)-1]+[rng.getrandbits(64) for _ in range(96)]
body=["let buf: [u8; 10]\nlet result: u64 = 0 as u64\n"]
for i,value in enumerate(values):
    n=value;encoded=[]
    while n>=128:encoded.append((n&127)|128);n>>=7
    encoded.append(n)
    body.append(f"require(ioWriteVarint({sl('buf',10)}, 0 as usize, {value} as u64) == {len(encoded)} as usize)\n")
    for j,b in enumerate(encoded):body.append(f"require(buf[{j} as usize] == {b} as u8)\n")
    body.append(f"require(ioReadVarint({sl('buf',len(encoded))}, 0 as usize, &result) == {len(encoded)} as usize && result == {value} as u64)\n")
qualify("noqeri-std-io","std_io","".join(body))
print("Varint differential cases:",len(values))

body=["let encoded: [u8; 128]\nlet decoded: [u8; 64]\nlet count: usize = 0 as usize\n"]
for i in range(96):
    data=bytes(rng.randrange(1+i%8) for _ in range(rng.randrange(1,65)))
    expected=[];pos=0
    while pos<len(data):
        end=pos+1
        while end<len(data) and data[end]==data[pos] and end-pos<255:end+=1
        expected.extend([end-pos,data[pos]]);pos=end
    name=f"r{i}";body.append(array(name,data))
    body.append(f"count = compressRle({sl(name,len(data))}, {sl('encoded',128)})\nrequire(count == {len(expected)} as usize)\n")
    for j,b in enumerate(expected):body.append(f"require(encoded[{j} as usize] == {b} as u8)\n")
    body.append(f"require(deflateRleDecode(slice(&encoded[0 as usize], count), {sl('decoded',64)}) == {len(data)} as usize)\n")
    for j,b in enumerate(data):body.append(f"require(decoded[{j} as usize] == {b} as u8)\n")
qualify("noqeri-compress","compress","".join(body))
print("RLE differential cases: 96")
