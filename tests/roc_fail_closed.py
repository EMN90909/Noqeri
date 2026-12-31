#!/usr/bin/env python3
"""Exact ROC capability declaration and bound effect classification gates."""
import pathlib, subprocess, tempfile, sys
c = pathlib.Path(sys.argv[1]).resolve()
pure = "export function main(): int { return 0 }\n"
net = "effect Http { http_get() -> int }\nexport function main() -> int uses Http { return Http.http_get() }\n"
unknown = "effect Mystery { clockwork() -> int }\nexport function main() -> int uses Mystery { return Mystery.clockwork() }\n"
negative = {
    "forged-key": "// @roc(notcaps=network)\n" + net,
    "missing-close": "// @roc(caps=none\n" + pure,
    "mixed-none": "// @roc(caps=none,network)\n" + net,
    "trailing-text": "// @roc(caps=network) junk\n" + net,
    "duplicate-token": "// @roc(caps=clock,clock)\n" + pure,
    "empty-token": "// @roc(caps=clock,,network)\n" + pure,
    "unsupported-quota": "// @roc(caps=none; memory=1; tasks=0; replay=required)\n" + pure,
    "unknown-family": "// @roc(caps=clock)\n" + unknown,
    "stdout-denied": "// @roc(caps=none)\nprint(42)\n",
}
positive = {
    "pure": "// @roc(caps=none)\n"+pure,
    "network": "// @roc( caps = network )\n"+net,
    "whitespace": "// @roc(caps=clock, network)\n"+net,
    "stdout": "// @roc(caps=stdout)\nprint(42)\n",
}
with tempfile.TemporaryDirectory() as td:
    root=pathlib.Path(td);src=root/"case.noqeri";obj=root/"case.o"
    for name, text in negative.items():
        src.write_text(text)
        for cmd in ("check","compile"):
            obj.unlink(missing_ok=True)
            args=[str(c),cmd,str(src)]+([str(obj)] if cmd=="compile" else [])
            r=subprocess.run(args,capture_output=True,text=True,timeout=30)
            assert r.returncode != 0 and ("-975" in r.stderr or "NQR-ROC1002" in r.stderr) and not obj.exists(),(name,cmd,r.returncode,r.stderr)
        print("PASS rejected",name)
    for name,text in positive.items():
        src.write_text(text)
        r=subprocess.run([str(c),"check",str(src)],capture_output=True,text=True,timeout=30)
        assert r.returncode==0,(name,r.stderr)
        print("PASS positive",name)
