#!/usr/bin/env python3
import pathlib
import subprocess
import sys
import tempfile

compiler = pathlib.Path(sys.argv[1])
with tempfile.TemporaryDirectory(prefix="noqeri-wasm-") as folder:
    root = pathlib.Path(folder)
    source = root / "main.noqeri"
    output = root / "main.wasm"
    source.write_text("export function main(): i64 { return 42 as i64 }\n")
    result = subprocess.run([str(compiler), "wasm", str(source), str(output)], text=True, capture_output=True)
    assert result.returncode == 0, (result.stdout, result.stderr)
    data = output.read_bytes()
    assert data[:8] == b"\0asm\x01\0\0\0"
    if subprocess.call(["sh", "-c", "command -v node >/dev/null 2>&1"]) == 0:
        check = subprocess.run(["node", "-e", "const fs=require('fs'); WebAssembly.instantiate(fs.readFileSync(process.argv[1])).then(x=>{if(x.instance.exports.main()!==42n)process.exit(1)}).catch(()=>process.exit(1))", str(output)])
        assert check.returncode == 0
print("PASS: Noqeri source -> typed NIR -> native WASM output")
