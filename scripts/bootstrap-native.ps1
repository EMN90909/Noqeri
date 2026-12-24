$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$BuildDir = if ($env:NOQERI_NATIVE_BUILD_DIR) { $env:NOQERI_NATIVE_BUILD_DIR } else { Join-Path $Root 'build-selfhost-native' }
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
$rt = Join-Path $Root 'Runtime/native/selfhost_native_rt.c'
$seed = Join-Path $Root 'Compiler/selfhost/trusted-stage2-native.o'
if (!(Test-Path $seed)) { throw "Missing native Stage-2 seed: $seed" }
$compiler = Join-Path $BuildDir 'noqeri-stage2-native'
gcc -O2 -no-pie -Wl,--build-id=none $rt $seed -o $compiler
& $compiler --selftest
bash (Join-Path $Root 'scripts/bootstrap-native.sh')
