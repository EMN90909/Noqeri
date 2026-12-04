"""Benchmark actual compiler CLI validation; includes startup, I/O and interpretation."""
import argparse, json, pathlib, platform, statistics, subprocess, tempfile, time
p=argparse.ArgumentParser()
p.add_argument("compiler")
p.add_argument("--repeats", type=int, default=5)
a=p.parse_args()
if a.repeats < 3: p.error("at least three repeats required")
binary=str(pathlib.Path(a.compiler).resolve())
version=subprocess.check_output([binary,"--version"],text=True).splitlines()[0]
print(json.dumps({"compiler":version,"host":platform.platform(),"processor":platform.processor(),"scope":"end-to-end CLI, includes compiler startup and I/O"}),flush=True)
with tempfile.TemporaryDirectory() as tmp:
    for profile in ("plain","quoted_utf8","typed"):
        for rows in (100,1000,10000):
            header={"plain":"id name active\n","quoted_utf8":"id name active\n","typed":"@schema id:u32 name:str active:bool\n"}[profile]
            body="".join(f'{i} {"Alice" if profile=="plain" else chr(34)+"Nairobi café"+chr(34)} {i%2}\n' for i in range(rows))
            payload=(header+body).encode()
            path=pathlib.Path(tmp)/"data.nqsv"
            path.write_bytes(payload)
            cmd=[binary,"check",str(path)]
            subprocess.run(cmd,check=True,capture_output=True,timeout=180)
            samples=[]
            for _ in range(a.repeats):
                start=time.perf_counter_ns()
                subprocess.run(cmd,check=True,capture_output=True,timeout=180)
                samples.append((time.perf_counter_ns()-start)/1e9)
            median=statistics.median(samples)
            print(json.dumps({"profile":profile,"rows":rows,"bytes":len(payload),"runs":a.repeats,"median_ms":median*1000,"min_ms":min(samples)*1000,"max_ms":max(samples)*1000,"rows_per_second":rows/median,"mib_per_second":len(payload)/median/1048576}),flush=True)
