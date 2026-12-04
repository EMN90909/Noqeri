# SPDX-License-Identifier: Apache-2.0
"""Compare identical repeated validation workloads, with build excluded."""
import json, pathlib, statistics, subprocess, sys, tempfile, time
compiler=str(pathlib.Path(sys.argv[1]).resolve())
source=pathlib.Path(sys.argv[2]).resolve()
text=source.read_text()
with tempfile.TemporaryDirectory() as td:
    for mode,fn in (("reference","nqsv_bench_reference"),("fast","nqsv_bench_fast")):
        # Keep imports resolvable from the source directory.
        p=source.with_name("."+mode+"_nqsv_perf.noqeri")
        p.write_text(text.replace("nqsv_bench_fast(slice(data))",fn+"(slice(data))"))
        try:
            exe=str(pathlib.Path(td)/mode)
            subprocess.run([compiler,"build-exe",str(p),exe,"-O3","--safe","--backend=llvm","--thinlto","--static","--target","native"],check=True,timeout=180)
            expected=327660
            assert subprocess.check_output([exe],text=True).strip()==str(expected)
            times=[]
            for _ in range(5):
                start=time.perf_counter_ns()
                assert subprocess.check_output([exe],text=True).strip()==str(expected)
                times.append((time.perf_counter_ns()-start)/1e9)
            m=statistics.median(times)
            print(json.dumps({"mode":mode,"rows":expected,"bytes":65536*20,"median_ms":m*1000,"rows_per_second":expected/m,"mib_per_second":65536*20/m/1048576,"binary_bytes":pathlib.Path(exe).stat().st_size,"samples_ms":[t*1000 for t in times]}),flush=True)
        finally:
            p.unlink()
