#!/usr/bin/env python3
"""Stage and qualify exact release inputs; never publish from a moving branch."""
import argparse, base64, gzip, hashlib, io, json, os, pathlib, platform, re
import shlex, shutil, subprocess, sys, tarfile, tempfile, time
import urllib.request, urllib.error, urllib.parse

ROOT=pathlib.Path(__file__).resolve().parents[2]
LOCK=json.loads((ROOT/"release/ecosystem-lock.json").read_text())
PACKAGES={p["name"]:p for p in LOCK["packages"]}
PIN=LOCK["compiler"]["commit"]
MAX_ARCHIVE=8*1024*1024 # current PostgreSQL production constraint
MAX_EXPANDED=32*1024*1024
def digest(data): return hashlib.sha256(data).hexdigest()
def run(args,cwd=None,env=None,timeout=300):
    print("+",shlex.join([str(x) for x in args]),flush=True)
    return subprocess.run([str(x) for x in args],cwd=cwd,env=env,check=True,
                          capture_output=True,text=True,encoding="utf-8",errors="replace",timeout=timeout).stdout
def checked(args,cwd=None,env=None,timeout=300):
    try: return run(args,cwd,env,timeout)
    except subprocess.CalledProcessError as exc:
        print(exc.stdout,exc.stderr,file=sys.stderr);raise
def check_lock():
    assert LOCK["schema"]==1 and len(PACKAGES)==len(LOCK["packages"])==18
    for p in [LOCK["compiler"],*PACKAGES.values()]:
        assert re.fullmatch("[0-9a-f]{40}",p["commit"]),p
        assert re.fullmatch(r"EMN90909/[A-Za-z0-9-]+",p["repository"]),p
    for name,p in PACKAGES.items():
        assert p["repository"]=="EMN90909/"+name.replace("/","-")
        assert re.fullmatch(r"\d+\.\d+\.\d+",p["version"])
    for path in (ROOT/".github/workflows").glob("ecosystem-*.yml"):
        if path.name=="ecosystem-release-gate.yml": continue
        for found in re.findall(r"(?:ref:\s*|git -C compiler checkout\s+)([0-9a-f]{40})(?:\s*\n\s*path: compiler|\s*\n\s*cmake)",path.read_text()):
            assert found==PIN,f"{path}: stale compiler {found}"
    print("release lock verified",PIN)
def clone(repo,commit,dest):
    checked(["git","init",dest])
    checked(["git","-C",dest,"remote","add","origin","https://github.com/"+repo+".git"])
    checked(["git","-C",dest,"fetch","--depth","1","origin",commit])
    checked(["git","-C",dest,"checkout","--detach","FETCH_HEAD"])
    assert checked(["git","-C",dest,"rev-parse","HEAD"]).strip()==commit
def safe_name(name):
    p=pathlib.PurePosixPath(name)
    return not p.is_absolute() and not "\\" in name and ":" not in name and all(x not in (".","..","") for x in name.split("/"))
def archive_files(data):
    files={};total=0
    with tarfile.open(fileobj=io.BytesIO(data),mode="r:gz") as t:
        for m in t:
            assert safe_name(m.name) and m.isfile() and m.name not in files,m.name
            total+=m.size;assert total<=MAX_EXPANDED and len(files)<512
            files[m.name]=t.extractfile(m).read()
    return files
def deterministic_tar(files):
    raw=io.BytesIO()
    with gzip.GzipFile(fileobj=raw,mode="wb",filename="",mtime=0,compresslevel=9) as gz:
        with tarfile.open(fileobj=gz,mode="w",format=tarfile.USTAR_FORMAT) as t:
            for path,content in sorted(files.items()):
                assert safe_name(path)
                i=tarfile.TarInfo(path);i.size=len(content);i.mode=0o644
                i.uid=i.gid=i.mtime=0
                t.addfile(i,io.BytesIO(content))
    data=raw.getvalue();assert len(data)<=MAX_ARCHIVE
    assert archive_files(data)==files
    return data
def pack(out):
    check_lock()
    out.mkdir(parents=True,exist_ok=True)
    index=[]
    with tempfile.TemporaryDirectory() as tmp:
        for name,p in PACKAGES.items():
            short=name.split("/")[1];repo=pathlib.Path(tmp)/short
            clone(p["repository"],p["commit"],repo)
            tracked=subprocess.check_output(["git","-C",str(repo),"ls-files","-z"]).decode().split("\0")
            files={}
            for path in filter(None,tracked):
                if path.startswith((".github/","dist/","build/","node_modules/")):continue
                if path.startswith(("src/","native/","tests/","host/","docs/","Doc/","scripts/")) or "/" not in path:
                    src=repo/path
                    assert safe_name(path) and src.is_file() and not src.is_symlink(),path
                    files[path]=src.read_bytes()
            manifest=files["package.noqeri"].decode()
            match=re.search(r'(?m)^\s*name:\s*"([^"]+)"',manifest)
            assert match and match[1]==name,(name,match)
            entry=re.search(r'(?m)^\s*entry:\s*"([^"]+)"',manifest)[1]
            assert entry in files
            manifest,count=re.subn(r'(?m)^(\s*version:\s*)"[^"]+"',lambda m:m[1]+'"'+p["version"]+'"',manifest,count=1)
            assert count==1
            def dep(m):
                identity=m[1]
                assert identity in PACKAGES,"unlocked dependency "+identity
                return identity+"@"+PACKAGES[identity]["version"]
            manifest=re.sub(r'(noqeri/[a-z0-9-]+)@[0-9][0-9A-Za-z.+-]*',dep,manifest)
            files["package.noqeri"]=manifest.encode()
            # Preserve native/project settings from existing NQON manifests, if present.
            project=files.get("project.nqon",b"").decode()
            for field,value in (("name",name),("version",p["version"]),("entry",entry)):
                pattern=r'(?m)^\s*'+field+r'\s*=\s*[^\r\n]+'
                found=re.findall(pattern,project)
                assert len(found)<=1,field
                replacement=field+" = "+json.dumps(value)
                if found:project=re.sub(pattern,lambda _:replacement,project,count=1)
                else:project=replacement+"\n"+project
            files["project.nqon"]=project.encode()
            provenance={"schema":1,"compiler":LOCK["compiler"],"source":p,"release_manifest_overlay":True}
            files["release-provenance.json"]=(json.dumps(provenance,sort_keys=True,indent=2)+"\n").encode()
            assert len(files)<=512 and sum(map(len,files.values()))<=MAX_EXPANDED
            data=deterministic_tar(files)
            assert deterministic_tar(files)==data
            filename="noqeri-"+short+"-"+p["version"]+".stash"
            (out/filename).write_bytes(data)
            index.append({"name":name,"version":p["version"],"entry":entry,"archive":filename,"sha256":digest(data),"bytes":len(data),"source_commit":p["commit"],"compiler_commit":PIN})
    (out/"index.json").write_text(json.dumps(index,sort_keys=True,indent=2)+"\n")
    print("staged",len(index),"deterministic immutable archives")
def unpack(out,dest):
    dest.mkdir(parents=True,exist_ok=True)
    index=json.loads((out/"index.json").read_text())
    assert len(index)==len(PACKAGES)
    assert {i["name"] for i in index}==set(PACKAGES)
    for i in index:
        p=PACKAGES[i["name"]]
        assert i["version"]==p["version"] and i["compiler_commit"]==PIN and i["source_commit"]==p["commit"]
        assert i["archive"]=="noqeri-"+i["name"].split("/")[1]+"-"+i["version"]+".stash"
        data=(out/i["archive"]).read_bytes()
        assert len(data)==i["bytes"]<=MAX_ARCHIVE and digest(data)==i["sha256"]
        files=archive_files(data)
        proof=json.loads(files["release-provenance.json"])
        assert proof["source"]==p and proof["compiler"]==LOCK["compiler"]
        assert i["entry"] in files
        root=dest/i["name"].replace("/","-")
        root.mkdir(exist_ok=True)
        for path,content in files.items():
            target=root/path;target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(content)
    return index
def test_output(out,marker):
    print(out,end="",flush=True)
    assert marker in out.splitlines() and "NOQERI_TEST_FAILURE" not in out,out
def compile_c(nq,source,output,provider=None,sanitize=False,fuzzer=False):
    repo=source.parent.parent
    cc=os.environ.get("CC","gcc");cxx=os.environ.get("CXX","g++")
    generated=output.with_suffix(".generated.c")
    checked([nq,"emit-c",source,generated,"-O3"],cwd=repo)
    flags=["-O1" if sanitize else "-O3","-g","-fno-strict-aliasing","-fwrapv"]
    if sanitize:flags+=["-fsanitize=address,undefined","-fno-sanitize-recover=all","-fno-omit-frame-pointer"]
    if fuzzer:flags+=["-DNOQERI_NO_MAIN","-fsanitize=fuzzer-no-link"]
    obj=output.with_suffix(".generated.o")
    checked([cc,"-std=c11",*flags,"-c",generated,"-o",obj],cwd=repo)
    objs=[obj];libs=[]
    if provider:
        pkg=provider["pkg_config"];pc=shlex.split(checked(["pkg-config","--cflags",*pkg]).strip()) if pkg else []
        libs=shlex.split(checked(["pkg-config","--libs",*pkg]).strip()) if pkg else []
        source=repo/provider["source"];o=output.with_suffix(".provider.o")
        compiler=cxx if source.suffix==".cpp" else cc
        checked([compiler,"-std=c++17" if source.suffix==".cpp" else "-std=c11",*flags,*pc,"-c",source,"-o",o],cwd=repo)
        objs.append(o)
    linkflags=flags.copy()
    if fuzzer:
        harness=output.with_suffix(".fuzz.c");harness.write_text('#include <stddef.h>\n#include <stdint.h>\nextern void nq_fuzz_case(void*,size_t);\nint LLVMFuzzerTestOneInput(const uint8_t *p,size_t n){if(n<=4096)nq_fuzz_case((void*)p,n);return 0;}\n')
        objs.append(harness)
        linkflags+=["-fsanitize=fuzzer"]
    if os.name=="nt":
        if provider and "libcurl" in provider["pkg_config"]:libs+=["-lws2_32"]
    else:libs+=["-pthread","-lm"]
    linker=cc if fuzzer else cxx
    checked([linker,*linkflags,*objs,*libs,"-o",output],cwd=repo)
def executable(root,name):return root/(name+(".exe" if os.name=="nt" else ""))
def qualify(nq,archives,work,mode,sanitize=False):
    unpack(archives,work)
    nq=nq.resolve();work=work.resolve()
    fixture=None
    env=os.environ.copy()
    if sanitize:env.update(ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")
    try:
        if mode=="providers":
            cert=work/"fixture-cert.pem";key=work/"fixture-key.pem";ready=work/"fixture-ready"
            checked(["openssl","req","-x509","-newkey","rsa:2048","-nodes","-days","1","-subj","/CN=localhost","-addext","subjectAltName=DNS:localhost","-keyout",key,"-out",cert])
            fixture=subprocess.Popen([sys.executable,str(ROOT/"tests/ecosystem_network_fixture.py"),str(cert),str(key),str(ready)])
            for _ in range(150):
                if ready.exists():break
                if fixture.poll() is not None:raise RuntimeError("fixture exited")
                time.sleep(.1)
            assert ready.exists()
        for name,p in PACKAGES.items():
            root=work/name.replace("/","-")
            if mode=="providers" and not p.get("provider"):continue
            if mode=="providers":
                src=root/"tests/provider_smoke.noqeri";marker="provider tests: OK"
                out=executable(root,"provider-test")
                checked([nq,"check",src],cwd=root,env=env)
                compile_c(nq,src,out,p["provider"],sanitize)
                if name=="noqeri/log":(root/".noqeri-log-test.ndjson").unlink(missing_ok=True)
                test_output(checked([out],cwd=root,env=env,timeout=120),marker)
                if name=="noqeri/log":
                    assert json.loads((root/".noqeri-log-test.ndjson").read_text())=={"timestamp_ms":123,"level":2,"component":"api","message":chr(34)+chr(10)+chr(92)+chr(233)}
                # Native LLVM AOT and C backend are distinct Linux qualification paths.
                if sys.platform=="linux" and not sanitize:
                    for backend in ("c","llvm"):
                        if name=="noqeri/log":(root/".noqeri-log-test.ndjson").unlink(missing_ok=True)
                        source=root/p["provider"]["source"]
                        packages=p["provider"]["pkg_config"]
                        flags=shlex.split(checked(["pkg-config","--cflags","--libs",*packages]).strip()) if packages else []
                        flags=[x for x in flags if x.startswith(("-I","-L","-l"))]
                        if source.suffix==".cpp":flags+=["-lstdc++"]
                        checked([nq,"build-exe",src,out,"--backend="+backend,"--dynamic","-O3","--link",source,*flags],cwd=root)
                        test_output(checked([out],cwd=root,timeout=120),marker)
            else:
                src=root/"tests/release_smoke.noqeri"
                for opt in ("-O0","-O3"):
                    checked([nq,"check",src,opt],cwd=root,env=env)
                    ref=checked([nq,"run",src,opt],cwd=root,env=env)
                    test_output(ref,name.replace("/","-")+" package tests: OK")
                    if sys.platform=="linux" and not sanitize:
                        for backend in ("c","llvm"):
                            out=executable(root,"core-test")
                            checked([nq,"build-exe",src,out,"--backend="+backend,opt],cwd=root)
                            assert checked([out],cwd=root)==ref
                if sanitize:
                    out=executable(root,"core-sanitized")
                    compile_c(nq,src,out,sanitize=True)
                    test_output(checked([out],cwd=root,env=env),name.replace("/","-")+" package tests: OK")
        print("qualified",mode,platform.system(),platform.machine())
    finally:
        if fixture:fixture.terminate();fixture.wait(timeout=10)
def fuzz(nq,archives,work):
    unpack(archives,work)
    nq=nq.resolve();work=work.resolve()
    cases={
      "json":("json",'let ok: bool = jsonValidateDocument(slice(p,n))'),
      "http":("http",'let request: HttpParsedRequest\n    let ok: bool = httpParseRequest(slice(p,n),&request)\n    let out: [u8; 4096]\n    let decoded: isize = httpDecodeChunked(slice(p,n),slice(&out[0 as usize],4096 as usize))'),
      "std-io":("std_io",'let result: u64 = 0 as u64\n    let read: usize = ioReadVarint(slice(p,n),0 as usize,&result)'),
      "compress":("compress",'let out: [u8; 4096]\n    let decoded: usize = deflateRleDecode(slice(p,n),slice(&out[0 as usize],4096 as usize))')
    }
    os.environ["CC"]="clang";os.environ["CXX"]="clang++"
    for name,(module,body) in cases.items():
        root=work/("noqeri-"+name);src=root/"tests/release_fuzz.noqeri"
        src.write_text('import "../src/'+module+'.noqeri"\n@abi("C") export function nq_fuzz_case(p:*u8,n:usize): void {\n    '+body+'\n}\n')
        output=executable(root,"fuzz")
        compile_c(nq,src,output,sanitize=True,fuzzer=True)
        seed=root/"corpus";seed.mkdir(exist_ok=True)
        for i,b in enumerate((b"{}",b'{"x":1}',b"GET / HTTP/1.1\r\nHost: x\r\n\r\n",b"\xff\xff\x00",b"\x03A\x01B")):(seed/str(i)).write_bytes(b)
        test=checked([output,seed,"-runs=20000","-max_len=4096","-timeout=5","-rss_limit_mb=2048","-seed=20261212"],cwd=root,timeout=600)
        print(test)
        print(name,"mutation fuzz passed")
def fetch_json(url,token=None,payload=None):
    headers={"Accept":"application/json"}
    if token:headers["Authorization"]="Bearer "+token
    body=None
    if payload is not None:body=json.dumps(payload).encode();headers["Content-Type"]="application/json"
    req=urllib.request.Request(url,data=body,headers=headers)
    with urllib.request.urlopen(req,timeout=120) as r:return json.load(r)
def download_bytes(url):
    with urllib.request.urlopen(url,timeout=120) as r:
        data=r.read(MAX_ARCHIVE+1);assert len(data)<=MAX_ARCHIVE;return data
def publish(archives):
    # Invoked only by the all-green release workflow, with explicit operator opt-in.
    base=os.environ["STASHES_URL"].rstrip("/")
    assert urllib.parse.urlparse(base).scheme=="https"
    token=os.environ["STASHES_PUBLISH_TOKEN"]
    assert token
    health=fetch_json(base+"/health")
    assert health.get("immutableReleases") is True,"registry immutable release protocol not deployed"
    with tempfile.TemporaryDirectory() as d: index=unpack(archives,pathlib.Path(d))
    pending=[]
    for i in index:
        url=base+"/v1/packages/"+i["name"]+"/"+i["version"]
        try:
            existing=fetch_json(url)
        except urllib.error.HTTPError as e:
            if e.code!=404:raise
            pending.append(i);continue
        assert existing["archiveIntegrity"]=="sha256:"+i["sha256"],"existing version conflict "+i["name"]
        assert digest(download_bytes(url+"/download"))==i["sha256"],"existing bytes mismatch"
    for i in pending:
        ns,name=i["name"].split("/")
        payload={"namespace":ns,"name":name,"version":i["version"],"license":"Apache-2.0","description":"Qualified Noqeri "+name+" library","repository_url":"https://github.com/"+PACKAGES[i["name"]]["repository"],"archive_base64":base64.b64encode((archives/i["archive"]).read_bytes()).decode()}
        fetch_json(base+"/v1/publish",token,payload)
        url=base+"/v1/packages/"+i["name"]+"/"+i["version"]
        assert digest(download_bytes(url+"/download"))==i["sha256"],"download hash mismatch "+i["name"]
        print("published and verified",i["name"],i["version"],i["sha256"])
    print("all release coordinates and bytes verified")
def main():
    p=argparse.ArgumentParser();p.add_argument("command",choices=["lock","pack","portable","providers","fuzz","publish"])
    p.add_argument("--archives",type=pathlib.Path,default=pathlib.Path("release-archives"))
    p.add_argument("--work",type=pathlib.Path,default=pathlib.Path("qualified"))
    p.add_argument("--compiler",type=pathlib.Path)
    p.add_argument("--sanitize",action="store_true")
    a=p.parse_args()
    if a.command=="lock":check_lock()
    elif a.command=="pack":pack(a.archives)
    elif a.command=="publish":publish(a.archives)
    elif a.command=="fuzz":fuzz(a.compiler,a.archives,a.work)
    else:qualify(a.compiler,a.archives,a.work,a.command,a.sanitize)
if __name__=="__main__":main()
