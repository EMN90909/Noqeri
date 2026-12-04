#!/usr/bin/env bash
# Build and verify one complete Noqeri SDK payload.
#
# The script is intentionally boring: it drives the same CMake targets used by
# CI, installs into a clean stage directory, checks the CPU-only invariants and
# emits the deterministic archive plus release evidence.  It never replaces an
# existing build directory or release directory implicitly.
set -euo pipefail

root="$(CDPATH= cd -- "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
build_dir="${NOQERI_BUILD_DIR:-${root}/build/sdk-release}"
stage_dir="${NOQERI_STAGE_DIR:-${root}/dist/sdk-stage}"
artifact_dir="${NOQERI_ARTIFACT_DIR:-${root}/dist/sdk}"
target="${NOQERI_RELEASE_TARGET:-${RELEASE_TARGET:-}}"

if [[ -z "${target}" ]]; then
  system="$(uname -s | tr '[:upper:]' '[:lower:]')"
  cpu="$(uname -m)"
  [[ "${system}" == darwin ]] && system=macos
  [[ "${cpu}" == amd64 ]] && cpu=x86_64
  [[ "${cpu}" == arm64 ]] && cpu=aarch64
  target="${system}-${cpu}"
fi
if [[ ! "${target}" =~ ^[A-Za-z0-9_-]+$ ]]; then
  echo "invalid NOQERI_RELEASE_TARGET: ${target}" >&2
  exit 2
fi

version="$(sed -nE 's/^project\(noqeri VERSION (([0-9]+\.){2,3}[0-9]+).*/\1/p' "${root}/CMakeLists.txt")"
[[ -n "${version}" ]] || { echo "cannot determine Noqeri version" >&2; exit 2; }

cmake_bin="${CMAKE:-cmake}"
if ! command -v "${cmake_bin}" >/dev/null 2>&1 && command -v python3 >/dev/null 2>&1 && python3 -m cmake --version >/dev/null 2>&1; then
  cmake_bin="python3 -m cmake"
fi
read -r -a cmake_cmd <<<"${cmake_bin}"

rm -rf -- "${stage_dir}" "${artifact_dir}"
mkdir -p "${stage_dir}" "${artifact_dir}"

configure=("-S" "${root}" "-B" "${build_dir}" "-DCMAKE_BUILD_TYPE=Release"
  "-DNOQERI_GRAPHICS_PORTABLE_BUILD=ON"
  "-DNOQERI_ENABLE_SDL2=OFF"
  "-DNOQERI_WEB_SQL_DRIVERS=OFF"
  "-DNOQERI_WEB_CLOUD_DRIVERS=OFF"
  "-DNOQERI_THINLTO=ON"
  "-DNOQERI_RELEASE_SECTIONS=ON"
  "-DBUILD_TESTING=ON"
  "-DNOQERI_PACKAGE_TARGET=${target}")
if [[ "${target}" == linux-* ]]; then
  configure+=("-DNOQERI_STATIC_RUNTIME=ON")
fi
"${cmake_cmd[@]}" "${configure[@]}"
"${cmake_cmd[@]}" --build "${build_dir}" --config Release --parallel "${NOQERI_BUILD_JOBS:-2}" \
  --target noqeri noqeri-nqri noqeri-web noqeri-pkg noqeri_abi noqeri_leash_runtime \
          noqeri_owned_collections noqeri_compute_runtime noqeri-compute-foundation-test noqeri_graphics_fastpath noqeri-graphics-portability-test
ctest --test-dir "${build_dir}" -C Release --output-on-failure -R '^noqeri-compute-foundation "${build_dir}" --config Release --prefix "${stage_dir}"

exe="${stage_dir}/bin/noqeri"
vm="${stage_dir}/bin/noqeri-nqri"
web="${stage_dir}/bin/noqeri-web"
pkg="${stage_dir}/bin/noqeri-pkg"
if [[ "${target}" == windows-* ]]; then
  exe+=".exe"; vm+=".exe"; web+=".exe"; pkg+=".exe"
fi
for required in "${exe}" "${vm}" "${web}" "${pkg}" \
  "${stage_dir}/share/noqeri/SDK.md" "${stage_dir}/share/noqeri/Lib/std/string.noqeri" \
  "${stage_dir}/share/noqeri/Lib/std/file.noqeri" "${stage_dir}/share/noqeri/Lib/std/http.noqeri"; do
  [[ -s "${required}" ]] || { echo "missing SDK asset: ${required}" >&2; exit 1; }
done

if [[ "${target}" == linux-* ]]; then
  ldd_output="$(ldd "${exe}" 2>&1 || true)"
  grep -F 'not a dynamic executable' <<<"${ldd_output}" >/dev/null || {
    echo "CPU SDK is dynamically linked; static release invariant failed" >&2
    echo "${ldd_output}" >&2
    exit 1
  }
fi
"${root}/scripts/verify_no_gc_symbols.sh" "${exe}" "${vm}" "${web}" "${pkg}"

NOQERI_RELEASE_TARGET="${target}" NOQERI_STAGE_DIR="${stage_dir}" \
  NOQERI_ARTIFACT_DIR="${artifact_dir}" bash "${root}/scripts/distribution/archive-sdk.sh"
NOQERI_SOURCE_REVISION="$(git -C "${root}" rev-parse HEAD)" \
  SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "${root}" log -1 --format=%ct)}" \
  node "${root}/Tools/release/release-evidence.mjs" "${artifact_dir}" "--version=${version}"

echo "Noqeri SDK verified: ${artifact_dir} (v${version}, ${target})"

"${cmake_cmd[@]}" --install "${build_dir}" --config Release --prefix "${stage_dir}"

exe="${stage_dir}/bin/noqeri"
vm="${stage_dir}/bin/noqeri-nqri"
web="${stage_dir}/bin/noqeri-web"
pkg="${stage_dir}/bin/noqeri-pkg"
if [[ "${target}" == windows-* ]]; then
  exe+=".exe"; vm+=".exe"; web+=".exe"; pkg+=".exe"
fi
for required in "${exe}" "${vm}" "${web}" "${pkg}" \
  "${stage_dir}/share/noqeri/SDK.md" "${stage_dir}/share/noqeri/Lib/std/string.noqeri" \
  "${stage_dir}/share/noqeri/Lib/std/file.noqeri" "${stage_dir}/share/noqeri/Lib/std/http.noqeri"; do
  [[ -s "${required}" ]] || { echo "missing SDK asset: ${required}" >&2; exit 1; }
done

if [[ "${target}" == linux-* ]]; then
  ldd_output="$(ldd "${exe}" 2>&1 || true)"
  grep -F 'not a dynamic executable' <<<"${ldd_output}" >/dev/null || {
    echo "CPU SDK is dynamically linked; static release invariant failed" >&2
    echo "${ldd_output}" >&2
    exit 1
  }
fi
"${root}/scripts/verify_no_gc_symbols.sh" "${exe}" "${vm}" "${web}" "${pkg}"

NOQERI_RELEASE_TARGET="${target}" NOQERI_STAGE_DIR="${stage_dir}" \
  NOQERI_ARTIFACT_DIR="${artifact_dir}" bash "${root}/scripts/distribution/archive-sdk.sh"
NOQERI_SOURCE_REVISION="$(git -C "${root}" rev-parse HEAD)" \
  SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "${root}" log -1 --format=%ct)}" \
  node "${root}/Tools/release/release-evidence.mjs" "${artifact_dir}" "--version=${version}"

echo "Noqeri SDK verified: ${artifact_dir} (v${version}, ${target})"
