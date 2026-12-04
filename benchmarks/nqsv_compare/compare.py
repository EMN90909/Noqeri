# SPDX-License-Identifier: Apache-2.0
"""End-to-end comparison: parse all rows as strings and consume field lengths.
All subprocesses must return the same row count and sum of field byte lengths.
The input uses ASCII, rectangular rows and no nulls. No claim about all CSVs.
"""
import argparse, csv, json, pathlib, platform, statistics, subprocess, sys, tempfile, time

def worker(engine, filename, threads):
    if engine == "arrow":
        import pyarrow as pa
        import pyarrow.csv as pc
        import pyarrow.compute as co
        pa.set_cpu_count(threads)
        t=pc.read_csv(filename,read_options=pc.ReadOptions(use_threads=threads>1),convert_options=pc.ConvertOptions(column_types={c:pa.string() for c in ("id","name","active","country")},strings_can_be_null=False))
        print(t.num_rows,sum(co.sum(co.binary_length(t[c])).as_py() for c in t.column_names))
    elif engine == "duckdb":
        import duckdb
        con=duckdb.connect(config={"threads":str(threads)})
        row=con.execute("SELECT count(*), sum(length(id)+length(name)+length(active)+length(country)) FROM read_csv(?, all_varchar=true, header=true, delim=',')",[filename]).fetchone()
        print(*row)
    elif engine == "python":
        with open(filename,newline="",encoding="utf-8") as f:
            r=csv.reader(f); next(r)
            rows=total=0
            for row in r: rows+=1;total+=sum(len(x) for x in row)
        print(rows,total)
    else: raise ValueError(engine)

def main():
    p=argparse.ArgumentParser()
    p.add_argument("--worker",choices=["arrow","duckdb","python"])
    p.add_argument("--file")
    p.add_argument("--threads",type=int,default=2)
    p.add_argument("--nqsv");p.add_argument("--rust")
    p.add_argument("--rows",type=int,default=1000000)
    p.add_argument("--repeats",type=int,default=5)
    a=p.parse_args()
    if a.worker: worker(a.worker,a.file,a.threads);return
    if not a.nqsv or not a.rust or a.rows<1 or a.repeats<3:p.error("executables, positive row count and at least 3 repeats required")
    import pyarrow,duckdb
    print(json.dumps({"host":platform.platform(),"arrow":pyarrow.__version__,"duckdb":duckdb.__version__,"rust_csv":"1.3.1","scope":"fresh process, file read, decode, field-length aggregate; includes startup; ASCII strings only"}),flush=True)
    with tempfile.TemporaryDirectory() as td:
        root=pathlib.Path(td)
        c=root/"data.csv";n=root/"data.nqsv";total=0
        with c.open("w",encoding="ascii",newline="") as f,n.open("w",encoding="ascii",newline="") as g:
            f.write("id,name,active,country\n");g.write("id name active country\n")
            for i in range(a.rows):
                name=("James","John","Mary","Jane")[i%4]
                active="true" if i%2 else "false"
                row=[str(i),name,active,"Kenya"]
                total+=sum(map(len,row))
                f.write(",".join(row)+"\n")
                g.write(" ".join(row if i==0 else row[:3])+"\n")
        expected=f"{a.rows} {total}"
        nq=str(pathlib.Path(a.nqsv).resolve());rs=str(pathlib.Path(a.rust).resolve())
        script=str(pathlib.Path(__file__).resolve())
        cases=[("NQSV CSV serial",[nq,"checksum",str(c),"--serial"],c,1),("NQSV CSV parallel",[nq,"checksum",str(c)],c,"Compute auto"),("NQSV compact",[nq,"checksum",str(n)],n,"Compute auto"),("Rust csv",[rs,str(c)],c,1)]
        for engine in ("arrow","duckdb","python"):
            for threads in ([1,a.threads] if engine!="python" and a.threads!=1 else [1]):
                cases.append((engine+" "+str(threads),[sys.executable,script,"--worker",engine,"--file",str(c),"--threads",str(threads)],c,threads))
        for label,cmd,path,threads in cases:
            def trial():
                start=time.perf_counter_ns();out=subprocess.check_output(cmd,text=True,timeout=180).strip();elapsed=(time.perf_counter_ns()-start)/1e9
                if out!=expected:raise RuntimeError(f"{label}: expected {expected}, got {out}")
                return elapsed
            trial();samples=[trial() for _ in range(a.repeats)];m=statistics.median(samples)
            print(json.dumps({"engine":label,"rows":a.rows,"input_bytes":path.stat().st_size,"field_bytes":total,"threads":threads,"median_ms":m*1000,"rows_per_second":a.rows/m,"mib_per_second":path.stat().st_size/m/1048576,"samples_ms":[s*1000 for s in samples]}),flush=True)

if __name__=="__main__":main()
