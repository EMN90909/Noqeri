#!/usr/bin/env python3
"""Old C hooks must not emit or trust unauthenticated NQREV2 journals."""
import os
import pathlib
import subprocess
import tempfile

root=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td)
    source=d/"hook.c"
    source.write_text("""#include <stdint.h>
#include <string.h>
int64_t nq_rev_record_effect(uint64_t, int64_t, int64_t);
int64_t nq_rev_replay_effect(uint64_t, int64_t, int64_t*);
int main(int argc,char **argv) {
    if (argc!=2) return 99;
    int64_t v=123;
    if (!strcmp(argv[1],"record")) return nq_rev_record_effect(1,2,v)==v ? 0:98;
    return nq_rev_replay_effect(1,2,&v)==0 && v==123 ? 0:97;
}
""")
    exe=d/"hook"
    subprocess.run(["cc","-std=c11","-DNQ_APP_NO_MAIN","-O2","-pthread",
                    str(root/"Runtime/native/selfhost_app_rt.c"),str(source),"-o",str(exe)],check=True)
    trace=d/"trace"
    env=dict(os.environ,NOQERI_REV_TRACE=str(trace))
    env.pop("NOQERI_REV_MODE",None)
    for mode in ("record","replay"):
        subprocess.run([str(exe),mode],env=env,check=True)
        r=subprocess.run([str(exe),mode],env=dict(env,NOQERI_REV_MODE=mode),capture_output=True,text=True)
        assert r.returncode==104 and "disabled" in r.stderr and not trace.exists(),r
    print("PASS legacy NQREV2 record/replay fail closed")
