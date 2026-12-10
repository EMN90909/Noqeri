#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
out="$(realpath -m "${1:-build/browser}")"
mkdir -p "$out"
# Same compiler source as the native bootstrap. Replace only the desktop ABI.
em++ -std=c++17 -Oz -fexceptions -ffunction-sections -fdata-sections \
 -DNOQERI_BOOTSTRAP=1 -IInclude -IInclude/noqeri -ICompiler/bootstrap \
 Compiler/core.cpp Compiler/modules.cpp Compiler/workspace.cpp Compiler/type_checker.cpp \
 Compiler/lifetime.cpp Compiler/safety.cpp Compiler/generics.cpp Compiler/nir.cpp \
 Compiler/compute_ir.cpp Compiler/gpu_backend.cpp Compiler/nir_analysis.cpp \
 Compiler/register_alloc.cpp Compiler/optimizer.cpp Compiler/toolchain.cpp \
 Compiler/portable_c_backend.cpp Compiler/linker.cpp Runtime/native/nodule_pack.cpp \
 Compiler/bootstrap/lexer_host.cpp Compiler/bootstrap/parser_host.cpp \
 Compiler/bootstrap/interpreter_host.cpp Compiler/bootstrap/noqeridb_host.cpp \
 Tools/browser/playground.cpp -Wl,--gc-sections \
 -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=worker,node \
 -sEXPORTED_FUNCTIONS='["_noqeri_browser_execute","_malloc","_free"]' \
 -sEXPORTED_RUNTIME_METHODS='["cwrap"]' -sALLOW_MEMORY_GROWTH=1 \
 -sINITIAL_MEMORY=33554432 -sMAXIMUM_MEMORY=134217728 \
 -sSTACK_SIZE=4194304 -sDISABLE_EXCEPTION_CATCHING=0 -sNO_EXIT_RUNTIME=1 \
 -o "$out/noqeri-browser.mjs"
python3 - "$out" <<'PY'
import hashlib,json, pathlib,subprocess,sys
p=pathlib.Path(sys.argv[1])
files={n:hashlib.sha256((p/n).read_bytes()).hexdigest() for n in ("noqeri-browser.mjs","noqeri-browser.wasm")}
(p/"manifest.json").write_text(json.dumps({"profile":"stage0-nir-wasm","revision":subprocess.check_output(["git","rev-parse","HEAD"],text=True).strip(),"files":files})+"\n")
PY
