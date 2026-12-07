#!/usr/bin/env python3
"""Inventory native linker inputs and dynamic imports without executing binaries.

The native inventory complements, but does not replace, source SBOM/advisory
scanning. Unknown owners and unresolved references are explicit review items.
"""
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shlex
import shutil
import subprocess
import sys

def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()

def run(args):
    result = subprocess.run(args, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=60)
    if result.returncode:
        raise RuntimeError(f"Inspector failed: {args[0]}: {result.stdout[:2000]}")
    return result.stdout.strip()

def maybe(args):
    try:
        return run(args)
    except (OSError, RuntimeError, subprocess.SubprocessError):
        return None

def get_cache(build):
    items = {}
    for line in (build/"CMakeCache.txt").read_text(encoding="utf-8").splitlines():
        if not line.startswith(("#", "//")) and "=" in line:
            key, value = line.split("=", 1)
            items[key.split(":", 1)[0]] = value
    return items

def read_models(build):
    reply = build/".cmake/api/v1/reply"
    indexes = sorted(reply.glob("index-*.json"))
    if not indexes:
        raise RuntimeError("CMake file API index missing")
    index = json.loads(indexes[-1].read_text(encoding="utf-8"))
    model_file = index["reply"]["codemodel-v2"]["jsonFile"]
    model = json.loads((reply/model_file).read_text(encoding="utf-8"))
    config = next((c for c in model["configurations"] if c["name"]=="Release"),None)
    if config is None:
        raise RuntimeError("Release codemodel missing")
    return [json.loads((reply/t["jsonFile"]).read_text(encoding="utf-8")) for t in config["targets"]]

def format_of(path):
    with path.open("rb") as src:
        magic = src.read(8)
    if magic.startswith(b"\x7fELF"): return "ELF"
    if magic.startswith(b"MZ"): return "PE"
    if magic[:4] in (b"\xfe\xed\xfa\xce",b"\xce\xfa\xed\xfe",b"\xfe\xed\xfa\xcf",b"\xcf\xfa\xed\xfe",b"\xca\xfe\xba\xbe",b"\xbe\xba\xfe\xca"):
        return "Mach-O"
    if magic == b"!<arch>\n": return "archive"
    return None

def imports(path, fmt, cache):
    if fmt == "ELF":
        raw = run(["readelf","-d",str(path)])
        return sorted(set(re.findall(r"\(NEEDED\).*?\[([^]]+)\]",raw)))
    if fmt == "Mach-O":
        raw = run(["otool","-L",str(path)])
        return sorted(set(x.strip().split(" (",1)[0] for x in raw.splitlines()[1:] if x.startswith(("\t"," "))))
    if fmt == "PE":
        linker = Path(cache.get("CMAKE_LINKER","link.exe"))
        tool = linker.with_name("dumpbin.exe")
        if tool.is_file(): raw=run([str(tool),"/dependents",str(path)])
        elif shutil.which("llvm-readobj"): raw=run(["llvm-readobj","--coff-imports",str(path)])
        else: raise RuntimeError("PE import inspector unavailable")
        return sorted(set(re.findall(r"(?im)^\s*(?:Name:\s*)?([A-Za-z0-9_.-]+\.dll)\s*$",raw)))
    return []

def owner(path):
    if platform.system() != "Linux":
        return None
    answer=maybe(["dpkg-query","-S",str(path)])
    if not answer: return None
    package=answer.splitlines()[0].split(": ",1)[0]
    version=maybe(["dpkg-query","-W","-f=${Version}",package])
    if version: return {"name":package,"version":version}
    return None

def inventory(stage,build,target):
    cache=get_cache(build)
    models=read_models(build)
    dependencies={}
    unknown=set()
    root=build.resolve()
    workspace=Path.cwd().resolve()
    def register(candidate):
        path=Path(candidate)
        if not path.is_absolute():
            return
        if not path.is_file():
            unknown.add(candidate)
            return
        resolved=path.resolve()
        if resolved.is_relative_to(root) or resolved.is_relative_to(workspace):
            return
        key=str(resolved)
        if key not in dependencies:
            dependencies[key]={"sha256":digest(resolved),"package":owner(path) or owner(resolved)}
    def tokenize(fragment):
        # CMake already resolved imported targets; shlex preserves quoted paths.
        try: return [x.strip('"') for x in shlex.split(fragment,posix=os.name!="nt")]
        except ValueError: return [fragment.strip('"')]
    installed={}
    expected="PE" if target.startswith("windows-") else "Mach-O" if target.startswith("macos-") else "ELF"
    for path in sorted(stage.rglob("*")):
        if not path.is_file(): continue
        rel=path.relative_to(stage).as_posix()
        if not rel.startswith(("bin/","lib/","lib64/")): continue
        fmt=format_of(path)
        if fmt not in (expected,"archive"):
            raise RuntimeError(f"Unexpected native file format: {rel}")
        installed[rel]={"format":fmt,"sha256":digest(path),"imports":imports(path,fmt,cache)}
    if not installed: raise RuntimeError("Empty native inventory")
    selected=[]
    installed_names={Path(x).name for x in installed}
    for model in models:
        if not any(Path(x["path"]).name in installed_names for x in model.get("artifacts",[])):
            continue
        fragments=model.get("link",{}).get("commandFragments",[])
        selected.append({"target":model["name"],"link_fragments":fragments})
        for fragment in fragments:
            if fragment.get("role") not in ("libraries","flags"): continue
            for token in tokenize(fragment["fragment"]):
                if token.startswith("-l") and len(token)>2:
                    compiler=cache.get("CMAKE_CXX_COMPILER")
                    if compiler and platform.system()=="Linux":
                        name=token[2:]
                        result=maybe([compiler,"-print-file-name=lib"+name+".so"])
                        if result and Path(result).is_file(): register(result)
                        else: unknown.add(token)
                    else: unknown.add(token)
                elif Path(token).is_absolute() and not token.startswith(("/LIBPATH:", "/DEFAULTLIB:")):
                    if Path(token).is_file(): register(token)
                    elif token.lower().endswith((".a",".so",".lib",".dylib")): unknown.add(token)
    if not selected: raise RuntimeError("No installed targets found in CMake codemodel")
    compiler=cache.get("CMAKE_CXX_COMPILER")
    toolchain={"compiler":compiler,"compiler_sha256":digest(Path(compiler)) if compiler and Path(compiler).is_file() else None,
               "compiler_version":maybe([compiler,"--version"]) if compiler and os.name!="nt" else None}
    for key in ("CMAKE_CXX_COMPILER","CMAKE_C_COMPILER","CMAKE_LINKER","CMAKE_AR","CMAKE_RANLIB"):
        if cache.get(key): register(cache[key])
    if compiler and platform.system()=="Linux":
        flags=["-m32"] if target=="linux-x86" else []
        for library in ("libc.a","libstdc++.a","libgcc.a","libgcc_s.so.1","libm.a","libpthread.a","libdl.a"):
            value=maybe([compiler,*flags,"-print-file-name="+library])
            if value and Path(value).is_file(): register(value)
            else: unknown.add(library)
        # Resolve observed dynamic dependencies via loader's cache, without ldd
        # or loading any candidate binary. Record architecture ambiguity.
        lookup=maybe(["ldconfig","-p"]) or ""
        for item in installed.values():
            for library in item["imports"]:
                matches=[x.rsplit(" => ",1)[1] for x in lookup.splitlines()
                         if x.strip().startswith(library+" ") and " => " in x]
                if not matches: unknown.add(library)
                for match in matches: register(match)
    return {"schema":1,"target":target,"source_commit":os.environ.get("GITHUB_SHA"),
            "run_id":os.environ.get("GITHUB_RUN_ID"),"run_attempt":os.environ.get("GITHUB_RUN_ATTEMPT"),
            "role":os.environ.get("NOQERI_REBUILD_ROLE"),"toolchain":toolchain,
            "installed":installed,"cmake_link_targets":selected,"external_files":dependencies,
            "unresolved":sorted(unknown),"unowned_external_files":sorted(k for k,v in dependencies.items() if not v["package"]),
            "scope":"Native binary imports, CMake direct linker inputs and selected implicit GNU libraries; static transitive coverage and non-Linux advisory review remain incomplete."}

def package_root(report, root):
    """A minimal package database for Trivy's Ubuntu advisory scanner.
    No unrelated runner packages or unowned files are relabelled as audited.
    """
    packages=sorted({v["package"]["name"] for v in report["external_files"].values() if v["package"]})
    if not packages:
        raise RuntimeError("No owned native dependency packages to audit")
    (root/"etc").mkdir(parents=True,exist_ok=True)
    (root/"var/lib/dpkg").mkdir(parents=True,exist_ok=True)
    shutil.copyfile("/etc/os-release",root/"etc/os-release")
    raw=run(["dpkg-query","-s",*packages])
    (root/"var/lib/dpkg/status").write_text(raw+"\n",encoding="utf-8")
    return packages

def verify_audit(inventory_path, audit_path):
    evidence=json.loads(inventory_path.read_text(encoding="utf-8"))
    audit=json.loads(audit_path.read_text(encoding="utf-8"))
    operating_system=audit.get("Metadata",{}).get("OS",{})
    if operating_system.get("Family")!="ubuntu" or not evidence.get("ubuntu_advisory_packages"):
        raise RuntimeError("Ubuntu package advisory scan did not recognize the package database")
    results=[r for r in audit.get("Results",[]) if r.get("Class")=="os-pkgs" and r.get("Type")=="ubuntu"]
    if not results:
        raise RuntimeError("No Ubuntu operating-system package results")
    if any(v.get("Severity") in ("HIGH","CRITICAL") for r in results for v in r.get("Vulnerabilities",[])):
        raise RuntimeError("Unresolved high/critical native package advisory")

if __name__=="__main__":
    if sys.argv[1]=="verify-audit":
        verify_audit(Path(sys.argv[2]),Path(sys.argv[3]))
        raise SystemExit(0)
    stage,build,target,report=sys.argv[1:]
    evidence=inventory(Path(stage),Path(build),target)
    if target.startswith("linux-"):
        evidence["ubuntu_advisory_packages"]=package_root(evidence,Path("native-audit-root"))
    Path(report).write_text(json.dumps(evidence,indent=2)+"\n",encoding="utf-8")
    print(json.dumps({"target":target,"native_files":len(evidence["installed"]),
        "external_inputs":len(evidence["external_files"]),"unresolved":evidence["unresolved"]}))
