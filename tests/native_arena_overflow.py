#!/usr/bin/env python3
"""Verify linked native allocator rejects both alignment and header overflow."""
import pathlib
import subprocess
import tempfile
root=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td)
    src=d/"test.c";exe=d/"test"
    src.write_text("""#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
void *nq_rt_arena_alloc(size_t);
uint64_t nq_rt_arena_mark(void);
void nq_rt_arena_reset(uint64_t);
int main(int argc,char **argv) {
    if (argc!=2) return 1;
    if (!strcmp(argv[1],"align")) {nq_rt_arena_alloc(SIZE_MAX); return 2;}
    if (!strcmp(argv[1],"header")) {nq_rt_arena_alloc(SIZE_MAX-15); return 3;}
    uint64_t mark=nq_rt_arena_mark();
    unsigned char *p=nq_rt_arena_alloc(17); memset(p,42,17);
    if (p[16]!=42) return 4;
    nq_rt_arena_reset(mark); return 0;
}
""")
    subprocess.run(["cc","-O2","-DNQ_APP_NO_MAIN","-pthread",str(root/"Runtime/native/selfhost_app_rt.c"),str(src),"-o",str(exe)],check=True)
    subprocess.run([str(exe),"normal"],check=True)
    for kind in ("align","header"):
        r=subprocess.run([str(exe),kind],capture_output=True,text=True)
        assert r.returncode==102 and "overflow" in r.stderr,r
    print("PASS linked arena alignment/header overflow traps")
