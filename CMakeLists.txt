cmake_minimum_required(VERSION 3.16)
project(noqeri VERSION 0.1.6.1 LANGUAGES C CXX)
include(GNUInstallDirs)
include(CTest)
option(NOQERI_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(NOQERI_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(NOQERI_THINLTO "Enable ThinLTO for the native SDK build" OFF)
option(NOQERI_STATIC_RUNTIME "Prefer static host executables for the native SDK build" OFF)
option(NOQERI_RELEASE_SECTIONS "Use function/data sections and dead-section elimination in Release builds" ON)
option(NOQERI_REPRODUCIBLE_RELEASE "Require deterministic release toolchain flags" OFF)
option(NOQERI_USE_CCACHE "Use ccache or sccache compiler launcher when available" ON)
option(NOQERI_PRECOMPILED_HEADERS "Enable C++ precompiled headers for compiler targets" ON)
option(NOQERI_FAST_LINKER "Use mold or lld linker when available" ON)
if(NOQERI_USE_CCACHE AND NOT CMAKE_C_COMPILER_LAUNCHER AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
 find_program(NOQERI_CCACHE_EXECUTABLE NAMES ccache sccache)
 if(NOQERI_CCACHE_EXECUTABLE)
  set(CMAKE_C_COMPILER_LAUNCHER "${NOQERI_CCACHE_EXECUTABLE}")
  set(CMAKE_CXX_COMPILER_LAUNCHER "${NOQERI_CCACHE_EXECUTABLE}")
 endif()
endif()
if(NOQERI_FAST_LINKER AND NOT NOQERI_STATIC_RUNTIME AND NOT NOQERI_THINLTO AND UNIX AND NOT APPLE AND NOT MSVC)
 find_program(NOQERI_MOLD_EXECUTABLE NAMES ld.mold mold)
 if(NOQERI_MOLD_EXECUTABLE)
  add_link_options(-fuse-ld=mold)
 else()
  find_program(NOQERI_FAST_LLD_EXECUTABLE NAMES ld.lld)
  if(NOQERI_FAST_LLD_EXECUTABLE)
   add_link_options(-fuse-ld=lld)
  endif()
 endif()
endif()
if(NOQERI_REPRODUCIBLE_RELEASE)
 if(MSVC)
  add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/Brepro>")
  add_link_options(/Brepro /INCREMENTAL:NO)
  string(APPEND CMAKE_STATIC_LINKER_FLAGS " /Brepro")
 elseif(APPLE)
  if(NOT "$ENV{ZERO_AR_DATE}" STREQUAL "1")
   message(FATAL_ERROR "Reproducible Apple builds require ZERO_AR_DATE=1")
  endif()
 endif()
endif()
set(NOQERI_COMPILER_PROFILE "balanced" CACHE STRING "Host compiler profile: balanced, size or speed")
set_property(CACHE NOQERI_COMPILER_PROFILE PROPERTY STRINGS balanced size speed)
if(NOQERI_THINLTO)
 if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  find_program(NOQERI_LLD_EXECUTABLE NAMES ld.lld lld)
  if(NOQERI_LLD_EXECUTABLE)
   set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
   add_compile_options($<$<CONFIG:Release>:-flto=thin>)
   add_link_options($<$<CONFIG:Release>:-flto=thin>)
   add_link_options($<$<CONFIG:Release>:-fuse-ld=lld> $<$<CONFIG:Release>:-Wl,--thinlto-jobs=all>)
   message(STATUS "Noqeri ThinLTO: clang + ${NOQERI_LLD_EXECUTABLE}, parallel LLD jobs")
  else()
   message(WARNING "Noqeri ThinLTO requested but ld.lld was not found; continuing without ThinLTO")
  endif()
  else()
   set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
 endif()
endif()
if(DEFINED CMAKE_BUILD_TYPE AND CMAKE_CONFIGURATION_TYPES)
 message(STATUS "Multi-config generator detected; cmake --build --config selects the active configuration (${CMAKE_BUILD_TYPE}).")
endif()
# GCC LTO objects can otherwise contain per-compilation random symbol names.
# Each translation unit gets a stable, distinct seed; never edit produced bytes
# or normalize away a mismatch in the verifier.
if(NOQERI_REPRODUCIBLE_RELEASE AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
 file(GLOB_RECURSE NOQERI_REPRO_SOURCES RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
      "${CMAKE_CURRENT_SOURCE_DIR}/Compiler/*.cpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/native/*.cpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/Tools/ai/*.cpp")
 foreach(source IN LISTS NOQERI_REPRO_SOURCES)
  string(SHA256 seed "${source}")
  set_property(SOURCE "${source}" APPEND PROPERTY COMPILE_OPTIONS "-frandom-seed=${seed}")
 endforeach()
endif()

# C++ is restricted to the compiler/bootstrap and public embedding ABI layer.
# Reusable language-facing modules, parser helpers, runtime helpers, platform
# policy, security and data structures live in .noqeri. Bootstrap C++ remains until
# the Noqeri compiler can compile the corresponding compiler/toolchain pieces.
set(NOQERI_FRONTEND_SOURCES
 Compiler/core.cpp Compiler/modules.cpp Compiler/workspace.cpp Compiler/type_checker.cpp
	 Compiler/lifetime.cpp Compiler/safety.cpp Compiler/generics.cpp Compiler/nir.cpp Compiler/compute_ir.cpp Compiler/gpu_backend.cpp Compiler/nir_analysis.cpp Compiler/register_alloc.cpp Compiler/optimizer.cpp Compiler/toolchain.cpp Compiler/linker.cpp
 Compiler/bootstrap/lexer_host.cpp Compiler/bootstrap/parser_host.cpp Compiler/bootstrap/abi_runtime_host.cpp Compiler/bootstrap/interpreter_host.cpp
 Compiler/bootstrap/noqeridb_host.cpp)
set(NOQERI_BACKEND_SOURCES
 Compiler/native_backend.cpp Compiler/web_backend.cpp Compiler/nqri_backend.cpp Compiler/shader_backend.cpp Compiler/wasm_backend.cpp
 Compiler/bootstrap/cli_host.cpp Compiler/bootstrap/formatter_host.cpp Compiler/bootstrap/package_host.cpp Compiler/bootstrap/lsp_host.cpp
 Compiler/bootstrap/test_runner_host.cpp Compiler/bootstrap/production_doctor_host.cpp
 Compiler/bootstrap/security_audit_host.cpp)
set(NOQERI_SOURCES ${NOQERI_FRONTEND_SOURCES} ${NOQERI_BACKEND_SOURCES})
find_package(Threads REQUIRED)
add_library(noqeri_frontend_objs OBJECT ${NOQERI_FRONTEND_SOURCES})
set_target_properties(noqeri_frontend_objs PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(noqeri_frontend_objs PRIVATE Include Include/noqeri Compiler/bootstrap)
target_compile_features(noqeri_frontend_objs PRIVATE cxx_std_17)
target_compile_definitions(noqeri_frontend_objs PRIVATE NOQERI_BOOTSTRAP=1)
if(NOQERI_PRECOMPILED_HEADERS AND CMAKE_VERSION VERSION_GREATER_EQUAL "3.16")
 target_precompile_headers(noqeri_frontend_objs PRIVATE
  <algorithm> <cstdint> <filesystem> <fstream> <functional> <iostream>
  <map> <memory> <mutex> <optional> <set> <sstream> <string> <string_view>
  <thread> <unordered_map> <unordered_set> <utility> <variant> <vector>)
endif()
add_library(noqeri_rev STATIC Runtime/native/rev_runtime.cpp)
set_target_properties(noqeri_rev PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(noqeri_rev PUBLIC
 $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include>
 $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include/noqeri>)
target_compile_features(noqeri_rev PUBLIC cxx_std_17)
# BCryptGenRandom is REV's CSPRNG backend on Windows. Propagate bcrypt to
# every executable/test that consumes the static REV runtime.
if(WIN32)
 target_link_libraries(noqeri_rev PUBLIC bcrypt)
endif()

# Legacy C++ Stage-0 oracle compiler (canonical `noqeri` is the self-hosted NIR compiler).
add_executable(noqeri-cpp-oracle $<TARGET_OBJECTS:noqeri_frontend_objs> ${NOQERI_BACKEND_SOURCES})
set_target_properties(noqeri-cpp-oracle PROPERTIES OUTPUT_NAME noqeri-cpp-oracle)
target_link_libraries(noqeri-cpp-oracle PRIVATE noqeri_rev Threads::Threads)
add_custom_command(TARGET noqeri-cpp-oracle POST_BUILD
 COMMAND ${CMAKE_COMMAND} -E create_symlink $<TARGET_FILE_NAME:noqeri-cpp-oracle> ${CMAKE_CURRENT_BINARY_DIR}/noqeri)
add_custom_target(noqeri DEPENDS noqeri-cpp-oracle)
# MSVC's default 1 MiB stack is much smaller than hosted POSIX stacks.
# Reserve an equivalent compiler-only stack for recursive frontend analysis.
if(MSVC)
 target_link_options(noqeri-cpp-oracle PRIVATE /STACK:8388608)
endif()
if(NOQERI_PRECOMPILED_HEADERS AND CMAKE_VERSION VERSION_GREATER_EQUAL "3.16")
 target_precompile_headers(noqeri-cpp-oracle PRIVATE
  <algorithm> <cstdint> <filesystem> <fstream> <functional> <iostream>
  <map> <memory> <mutex> <optional> <set> <sstream> <string> <string_view>
  <thread> <unordered_map> <unordered_set> <utility> <variant> <vector>)
endif()
add_executable(noqeri-nqri Runtime/native/nqri_vm.cpp)
if(NOQERI_STATIC_RUNTIME AND UNIX AND NOT APPLE)
 target_link_options(noqeri-cpp-oracle PRIVATE -static)
endif()

# Leash runtime: a small, dependency-free, zero-GC arena/lane backend. It is
# kept as a separate static library so unused applications pay no runtime cost.
add_library(noqeri_leash_runtime STATIC Runtime/native/leash_runtime.cpp)
target_include_directories(noqeri_leash_runtime PUBLIC
 $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include/noqeri>
 $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/noqeri>)
target_compile_features(noqeri_leash_runtime PUBLIC cxx_std_17)
if(UNIX AND NOT APPLE)
 target_link_libraries(noqeri_leash_runtime PUBLIC Threads::Threads)
endif()

# Core Compute is an optional, dependency-free ABI for hardware discovery,
# aligned buffers and bounded parallel work. It contains no model algorithms.
add_library(noqeri_compute_runtime STATIC Runtime/native/compute_runtime.cpp)
target_include_directories(noqeri_compute_runtime PUBLIC
 $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include>
 $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(noqeri_compute_runtime PUBLIC cxx_std_17)
target_link_libraries(noqeri_compute_runtime PUBLIC Threads::Threads)

# M0 is the stable, dependency-free C boundary for generated C11 output and
# embedders. Keep shared and static artifacts separate so applications can
# choose .so/.dll or .a/.lib without pulling in the compiler frontend.
set(NOQERI_M0_TARGETS)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Runtime/native/m0_runtime.cpp")
 add_library(noqeri_m0_shared SHARED Runtime/native/m0_runtime.cpp)
 add_library(noqeri_m0_static STATIC Runtime/native/m0_runtime.cpp)
 set(NOQERI_M0_TARGETS noqeri_m0_shared noqeri_m0_static)
 foreach(m0_target IN ITEMS noqeri_m0_shared noqeri_m0_static)
  target_include_directories(${m0_target} PUBLIC
   $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include>
   $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
  target_compile_features(${m0_target} PUBLIC c_std_11)
  target_compile_features(${m0_target} PRIVATE cxx_std_17)
  set_target_properties(${m0_target} PROPERTIES OUTPUT_NAME noqeri-m0)
 endforeach()
else()
 message(STATUS "Noqeri M0 runtime source is absent; omitting optional M0 targets")
endif()
# Noqeri registry runs as a native SDK tool, without Node.js or JavaScript.
# Bootstrap transport uses libcurl TLS when available; SHA-256 is bundled
# from the compiler implementation and works without extra libraries.
# Offline/help commands still compile on restricted cross-build toolchains.
add_executable(noqeri-pkg Runtime/native/sdk_registry.cpp Runtime/native/stash_pack.cpp)
target_compile_features(noqeri-pkg PRIVATE cxx_std_17)
find_package(CURL QUIET)
if(CURL_FOUND)
 target_link_libraries(noqeri-pkg PRIVATE CURL::libcurl)
 target_compile_definitions(noqeri-pkg PRIVATE NOQERI_REGISTRY_NETWORK=1)
else()
 message(WARNING "Noqeri native registry HTTPS unavailable (requires libcurl); online package commands will fail explicitly")
endif()

# Hosted, heap-backed int list/map/set ABI for ordinary Noqeri native AOT.
# Opaque handles are validated; allocation is bounded and explicit close
# releases ownership. Does not change freestanding bootstrap semantics.
add_library(noqeri_owned_collections STATIC Runtime/native/owned_collections.cpp Runtime/native/owned_value_list.cpp Runtime/native/owned_value_map.cpp)
target_include_directories(noqeri_owned_collections PUBLIC
 $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include/noqeri>
 $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/noqeri>)
target_compile_features(noqeri_owned_collections PUBLIC cxx_std_17)

# Lightweight AI: first-party dual-licensed library and CLI host.
# All training and inference run locally on the CPU without Python/Node or
# heavyweight ML/LLM dependencies. No autonomous shell/network privileges.
add_library(noqeri_ai STATIC Runtime/native/ai_runtime.cpp Runtime/native/lm_runtime.cpp
 Runtime/native/ai_framework_tensor.cpp Runtime/native/ai_framework_transformer.cpp
 Runtime/native/ai_optimizer.cpp
 Runtime/native/ai_gpu_opencl.cpp
 Runtime/native/ai_framework_c.cpp Runtime/native/ai_adamw_c.cpp Runtime/native/matrix.cpp
  Runtime/native/matrix_advanced.cpp Runtime/native/ai_matrix_c.cpp)
target_include_directories(noqeri_ai PUBLIC
 $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include>
 $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(noqeri_ai PUBLIC cxx_std_17)
target_link_libraries(noqeri_ai PUBLIC noqeri_rev)
# Optional accelerator for the AI *library*, not Noqeri's general-purpose
# compiler. GPU selection fails closed when no physical GPU is present.
option(NOQERI_AI_OPENCL "Enable OpenCL GPU-backed framework GEMM" ON)
if(NOQERI_AI_OPENCL)
 find_package(OpenCL QUIET)
 if(OpenCL_FOUND)
  include(CheckIncludeFileCXX)
  set(CMAKE_REQUIRED_INCLUDES ${OpenCL_INCLUDE_DIRS})
  if(APPLE)
   check_include_file_cxx("OpenCL/opencl.h" NOQERI_OPENCL_HEADER_FOUND)
  else()
   check_include_file_cxx("CL/cl.h" NOQERI_OPENCL_HEADER_FOUND)
  endif()
  unset(CMAKE_REQUIRED_INCLUDES)
  if(NOQERI_OPENCL_HEADER_FOUND)
   target_link_libraries(noqeri_ai PRIVATE OpenCL::OpenCL)
   target_compile_definitions(noqeri_ai PRIVATE NQAI_HAVE_OPENCL=1)
  else()
   message(STATUS "Noqeri AI: OpenCL headers unavailable, building CPU-only backend")
  endif()
 endif()
endif()

if(BUILD_TESTING)
 add_executable(noqeri-toolchain-test tests/cpp/toolchain_test.cpp)
	 target_link_libraries(noqeri-toolchain-test PRIVATE noqeri_abi)
	 target_include_directories(noqeri-toolchain-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include)
	 target_compile_features(noqeri-toolchain-test PRIVATE cxx_std_17)
	 add_test(NAME noqeri-toolchain COMMAND noqeri-toolchain-test)
 add_executable(noqeri-matrix-test tests/cpp/matrix_test.cpp)
  add_executable(noqeri-matrix-advanced-test tests/cpp/matrix_advanced_test.cpp)
  target_link_libraries(noqeri-matrix-advanced-test PRIVATE noqeri_ai)
  target_compile_features(noqeri-matrix-advanced-test PRIVATE cxx_std_17)
  add_test(NAME noqeri-matrix-advanced COMMAND noqeri-matrix-advanced-test)
 target_link_libraries(noqeri-matrix-test PRIVATE noqeri_ai)
 add_test(NAME noqeri-matrix COMMAND noqeri-matrix-test)
endif()
add_executable(noqeri-ai Tools/ai/noqeri_ai.cpp)
target_link_libraries(noqeri-ai PRIVATE noqeri_ai)
target_compile_features(noqeri-ai PRIVATE cxx_std_17)

# Portable native web static compiler/preview server: no Node.js or JavaScript tooling.
add_executable(noqeri-web Compiler/bootstrap/web_native.cpp)
target_compile_features(noqeri-web PRIVATE cxx_std_17)
find_package(Threads REQUIRED)
target_link_libraries(noqeri-web PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

# Native MCP stdio server. It is deliberately dependency-free and workspace
# confined; Prowl remains the authenticated remote transport.
add_executable(noqeri-mcp Runtime/native/mcp_server.cpp)
target_compile_features(noqeri-mcp PRIVATE cxx_std_17)
target_include_directories(noqeri-mcp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include)
if(UNIX AND NOT APPLE)
 target_link_libraries(noqeri-mcp PRIVATE Threads::Threads)
endif()
if(BUILD_TESTING)
 find_package(Python3 COMPONENTS Interpreter QUIET)
 if(Python3_Interpreter_FOUND)
  add_test(NAME noqeri-mcp-stdio
   COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/mcp_stdio_smoke.py
           $<TARGET_FILE:noqeri-mcp> ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(noqeri-mcp-stdio PROPERTIES ENVIRONMENT
   "NOQERI_COMPILER=$<TARGET_FILE:noqeri-cpp-oracle>")
 endif()
endif()
# The AOT bundler embeds the dual-licensed bootstrap runtime when producing a standalone
# app. Package these sources for installed compiler users; no Node.js required.
install(FILES
 Compiler/bootstrap/web_native.cpp
 Compiler/bootstrap/web_native_app.hpp
 Compiler/bootstrap/web_native_db.hpp
 Compiler/bootstrap/web_native_cloud.hpp
 Compiler/bootstrap/web_native_bundle.hpp
 Compiler/bootstrap/web_native_authz.hpp
 Compiler/bootstrap/web_native_sessions.hpp
 Compiler/bootstrap/web_native_client.hpp
 Compiler/bootstrap/web_native_noesql_v2.hpp
 DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/Compiler/bootstrap)
install(FILES LICENSES.md LICENSES/Apache-2.0.txt
 DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/licenses)
install(FILES Include/noqeri/compute.hpp Include/noqeri/compute_runtime.h Include/noqeri/compute_features.hpp Include/noqeri/gpu_backend.hpp Include/noqeri/embedded_assets.h
 DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/noqeri)
# Optional native SQL drivers. NoeSQL is separately built from EMN90909/NoeSQL;
# unavailable adapters fail explicitly (no engine or file format fallback).
option(NOQERI_WEB_SQL_DRIVERS "Enable discovered native SQL client libraries" ON)
if(NOQERI_WEB_SQL_DRIVERS)
 find_package(SQLite3 QUIET)
 if(SQLite3_FOUND)
  # FindSQLite3 provides SQLite3::SQLite3 on current CMake releases. Keep a
  # compatibility fallback for older FindSQLite3 modules.
  if(TARGET SQLite3::SQLite3)
   target_compile_definitions(noqeri-web PRIVATE NOQERI_WEB_SQLITE=1)
   target_link_libraries(noqeri-web PRIVATE SQLite3::SQLite3)
  elseif(TARGET SQLite::SQLite3)
   target_compile_definitions(noqeri-web PRIVATE NOQERI_WEB_SQLITE=1)
   target_link_libraries(noqeri-web PRIVATE SQLite::SQLite3)
  else()
   message(WARNING "SQLite3 was found but no imported target was provided; disabling native SQLite web adapter")
  endif()
 endif()
 find_package(PostgreSQL QUIET)
 if(PostgreSQL_FOUND)
  target_compile_definitions(noqeri-web PRIVATE NOQERI_WEB_POSTGRES=1)
  target_link_libraries(noqeri-web PRIVATE PostgreSQL::PostgreSQL)
 endif()
 find_path(NOQERI_WEB_DUCKDB_INCLUDE duckdb.h)
 find_library(NOQERI_WEB_DUCKDB_LIBRARY NAMES duckdb)
 if(NOQERI_WEB_DUCKDB_INCLUDE AND NOQERI_WEB_DUCKDB_LIBRARY)
  target_include_directories(noqeri-web PRIVATE ${NOQERI_WEB_DUCKDB_INCLUDE})
  target_link_libraries(noqeri-web PRIVATE ${NOQERI_WEB_DUCKDB_LIBRARY})
  target_compile_definitions(noqeri-web PRIVATE NOQERI_WEB_DUCKDB=1)
 endif()
 find_path(NOQERI_WEB_MYSQL_INCLUDE mysql.h PATH_SUFFIXES mariadb mysql)
 find_library(NOQERI_WEB_MYSQL_LIBRARY NAMES mariadb mysqlclient)
 if(NOQERI_WEB_MYSQL_INCLUDE AND NOQERI_WEB_MYSQL_LIBRARY)
  target_include_directories(noqeri-web PRIVATE ${NOQERI_WEB_MYSQL_INCLUDE})
  target_link_libraries(noqeri-web PRIVATE ${NOQERI_WEB_MYSQL_LIBRARY})
  target_compile_definitions(noqeri-web PRIVATE NOQERI_WEB_MYSQL=1)
 endif()
endif()

# Cloud HTTPS adapters are server-only and optional; they never embed API keys
# in browser modules or require Node.js.
option(NOQERI_WEB_CLOUD_DRIVERS "Enable native Supabase/Firebase HTTPS REST adapters" ON)
if(NOQERI_WEB_CLOUD_DRIVERS)
 find_package(CURL QUIET)
 if(CURL_FOUND)
  target_compile_definitions(noqeri-web PRIVATE NOQERI_WEB_CURL=1)
  target_link_libraries(noqeri-web PRIVATE CURL::libcurl)
 endif()
endif()
target_compile_features(noqeri-nqri PRIVATE cxx_std_17)
target_include_directories(noqeri-cpp-oracle PRIVATE Include Include/noqeri Compiler/bootstrap)
target_compile_features(noqeri-cpp-oracle PRIVATE cxx_std_17)
target_compile_definitions(noqeri-cpp-oracle PRIVATE NOQERI_BOOTSTRAP=1)
add_library(noqeri_abi SHARED $<TARGET_OBJECTS:noqeri_frontend_objs>)
target_include_directories(noqeri_abi PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include> $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include/noqeri> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}> PRIVATE Compiler/bootstrap)
target_compile_features(noqeri_abi PUBLIC cxx_std_17)
target_compile_definitions(noqeri_abi PRIVATE NOQERI_BOOTSTRAP=1)
target_link_libraries(noqeri_abi PUBLIC Threads::Threads noqeri_rev)
if(BUILD_TESTING)
 add_executable(noqeri-compute-foundation-test tests/cpp/compute_foundation_test.cpp Compiler/compute_ir.cpp Compiler/gpu_backend.cpp)
 target_link_libraries(noqeri-compute-foundation-test PRIVATE noqeri_compute_runtime)
 target_include_directories(noqeri-compute-foundation-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include)
 target_compile_features(noqeri-compute-foundation-test PRIVATE cxx_std_17)
 add_test(NAME noqeri-compute-foundation COMMAND noqeri-compute-foundation-test)
 add_test(NAME noqeri-compute-source COMMAND ${CMAKE_COMMAND} "-DNOQERI=$<TARGET_FILE:noqeri-cpp-oracle>" "-DSOURCE_ROOT=${CMAKE_CURRENT_SOURCE_DIR}" "-DOUTPUT_ROOT=${CMAKE_CURRENT_BINARY_DIR}" -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cmake/compute_source_smoke.cmake)
 if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
  find_program(NOQERI_NM_EXECUTABLE nm)
  find_program(NOQERI_BASH_EXECUTABLE bash)
  if(NOQERI_NM_EXECUTABLE AND NOQERI_BASH_EXECUTABLE)
   add_test(NAME noqeri-loom-asset COMMAND "${NOQERI_BASH_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/loom_asset_test.sh" $<TARGET_FILE:noqeri-cpp-oracle> "${CMAKE_C_COMPILER}")
  endif()
 endif()
endif()
set_source_files_properties(Compiler/bootstrap/noqeridb_host.cpp PROPERTIES COMPILE_DEFINITIONS NOQERI_DATABASE_SOURCE=1 SKIP_PRECOMPILE_HEADERS ON)
set_target_properties(noqeri_abi PROPERTIES OUTPUT_NAME noqeri-abi WINDOWS_EXPORT_ALL_SYMBOLS ON)
# Native owned collections always exercise the actual auto-growing C ABI.
if(BUILD_TESTING)
 add_executable(noqeri-leash-runtime-test tests/cpp/leash_runtime_test.cpp)
 target_link_libraries(noqeri-leash-runtime-test PRIVATE noqeri_leash_runtime)
 target_include_directories(noqeri-leash-runtime-test PRIVATE Include/noqeri)
 target_compile_features(noqeri-leash-runtime-test PRIVATE cxx_std_17)
 add_test(NAME noqeri-leash-runtime COMMAND noqeri-leash-runtime-test)
 if(TARGET noqeri_m0_static AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/cpp/m0_abi_test.c")
  add_executable(noqeri-m0-abi-test tests/cpp/m0_abi_test.c)
  target_link_libraries(noqeri-m0-abi-test PRIVATE noqeri_m0_static)
  target_include_directories(noqeri-m0-abi-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include)
  set_target_properties(noqeri-m0-abi-test PROPERTIES LINKER_LANGUAGE CXX)
  add_test(NAME noqeri-m0-abi COMMAND noqeri-m0-abi-test)
 endif()
 add_executable(noqeri-etch-toolchain-test tests/cpp/etch_toolchain_test.cpp)
 target_include_directories(noqeri-etch-toolchain-test PRIVATE Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-etch-toolchain-test PRIVATE cxx_std_17)
 target_link_libraries(noqeri-etch-toolchain-test PRIVATE noqeri_abi)
 add_test(NAME noqeri-etch-toolchain COMMAND noqeri-etch-toolchain-test)
 add_executable(noqeri-send-sync-checker-test tests/cpp/send_sync_checker_test.cpp)
 target_include_directories(noqeri-send-sync-checker-test PRIVATE Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-send-sync-checker-test PRIVATE cxx_std_17)
 target_link_libraries(noqeri-send-sync-checker-test PRIVATE noqeri_abi)
 add_test(NAME noqeri-send-sync-checker COMMAND noqeri-send-sync-checker-test)
 add_executable(noqeri-nqnx-format-test tests/cpp/nqnx_format_test.cpp)
 target_include_directories(noqeri-nqnx-format-test PRIVATE Include/noqeri)
 target_compile_features(noqeri-nqnx-format-test PRIVATE cxx_std_17)
 add_test(NAME noqeri-nqnx-format COMMAND noqeri-nqnx-format-test)
 add_test(NAME noqeri-loom-standalone COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/loom_static_test.sh $<TARGET_FILE:noqeri-cpp-oracle>)
endif()
 if(BUILD_TESTING)
  add_executable(noqeri-checked-regions-test tests/cpp/checked_regions_test.cpp)
  target_include_directories(noqeri-checked-regions-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include/noqeri)
  target_compile_features(noqeri-checked-regions-test PRIVATE cxx_std_17)
  add_test(NAME noqeri-checked-regions COMMAND noqeri-checked-regions-test)
  add_executable(noqeri-leash-verifier-test tests/cpp/leash_verifier_test.cpp)
  target_include_directories(noqeri-leash-verifier-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include/noqeri)
  target_compile_features(noqeri-leash-verifier-test PRIVATE cxx_std_17)
  target_link_libraries(noqeri-leash-verifier-test PRIVATE noqeri_abi)
  add_test(NAME noqeri-leash-verifier COMMAND noqeri-leash-verifier-test)
  foreach(component loan_flow thread_traits loan_checker)
   add_executable(noqeri-${component}-test tests/cpp/${component}_test.cpp)
   target_include_directories(noqeri-${component}-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include/noqeri)
   target_compile_features(noqeri-${component}-test PRIVATE cxx_std_17)
   add_test(NAME noqeri-${component} COMMAND noqeri-${component}-test)
  endforeach()
  target_link_libraries(noqeri-loan_checker-test PRIVATE noqeri_abi)
  add_executable(noqeri-simd-isa-test tests/cpp/simd_isa_test.cpp Runtime/native/simd_isa.c Runtime/native/kernel_families.c)
  target_include_directories(noqeri-simd-isa-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include)
  target_compile_features(noqeri-simd-isa-test PRIVATE cxx_std_17)
  target_link_libraries(noqeri-simd-isa-test PRIVATE m)
  add_test(NAME noqeri-simd-isa COMMAND noqeri-simd-isa-test)
  add_executable(noqeri-systems-primitives-test tests/cpp/systems_primitives_test.cpp Runtime/native/systems_primitives.c)
  target_include_directories(noqeri-systems-primitives-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include)
  target_compile_features(noqeri-systems-primitives-test PRIVATE cxx_std_17)
  add_test(NAME noqeri-systems-primitives COMMAND noqeri-systems-primitives-test)
  add_executable(noqeri-direct-llvm-test tests/cpp/direct_llvm_test.cpp)
  target_include_directories(noqeri-direct-llvm-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Include/noqeri)
  target_compile_features(noqeri-direct-llvm-test PRIVATE cxx_std_17)
  add_test(NAME noqeri-direct-llvm COMMAND noqeri-direct-llvm-test ${CMAKE_CURRENT_BINARY_DIR}/direct-llvm-fixture.ll)
 endif()
find_program(NOQERI_CLANG_EXECUTABLE clang)
find_program(NOQERI_LLD_EXECUTABLE NAMES ld.lld lld)
if(BUILD_TESTING AND NOQERI_CLANG_EXECUTABLE AND NOT CMAKE_CROSSCOMPILING)
 add_test(NAME noqeri-direct-llvm-aot COMMAND ${CMAKE_COMMAND}
  -DEMITTER=$<TARGET_FILE:noqeri-direct-llvm-test>
  -DCLANG=${NOQERI_CLANG_EXECUTABLE}
  -DLLD=${NOQERI_LLD_EXECUTABLE}
  -DWORK=${CMAKE_CURRENT_BINARY_DIR}/direct-llvm-aot
  -DCMAKE_EXECUTABLE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}
  -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/direct_llvm_aot.cmake)
endif()
if(BUILD_TESTING)
 if(UNIX)
  add_test(NAME noqeri-no-gc-symbols
   COMMAND bash ${CMAKE_SOURCE_DIR}/scripts/verify_no_gc_symbols.sh $<TARGET_FILE:noqeri-cpp-oracle>)
 endif()
 add_test(NAME noqeri-native-registry COMMAND $<TARGET_FILE:noqeri-pkg> --selftest)
 add_executable(noqeri-owned-collections-test tests/cpp/owned_collections_test.cpp)
 target_link_libraries(noqeri-owned-collections-test PRIVATE noqeri_owned_collections Threads::Threads)
 add_test(NAME noqeri-owned-collections COMMAND noqeri-owned-collections-test)
	 add_executable(noqeri-owned-value-list-test tests/cpp/owned_value_list_test.cpp)
	 target_link_libraries(noqeri-owned-value-list-test PRIVATE noqeri_owned_collections Threads::Threads)
	 add_test(NAME noqeri-owned-value-list COMMAND noqeri-owned-value-list-test)
	 if(NOQERI_CLANG_EXECUTABLE)
	  add_test(NAME noqeri-toolchain-aot COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/toolchain_aot.sh $<TARGET_FILE:noqeri-cpp-oracle>)
	 endif()
endif()
function(noqeri_apply_warnings target)
 if(MSVC)
  target_compile_options(${target} PRIVATE /W4 /permissive- /EHsc /wd4456 /wd4701)
  target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
  if(NOQERI_WARNINGS_AS_ERRORS)
   target_compile_options(${target} PRIVATE /WX)
  endif()
 else()
  target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wno-misleading-indentation)
  if(NOQERI_WARNINGS_AS_ERRORS)
   target_compile_options(${target} PRIVATE -Werror)
  endif()
  if(target MATCHES "test")
   target_compile_options(${target} PRIVATE -UNDEBUG)
  endif()
  if(NOQERI_ENABLE_SANITIZERS)
   target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
   target_link_options(${target} PRIVATE -fsanitize=address,undefined)
  endif()
 endif()
endfunction()

# Release binaries are deliberately link-time dieted.  This is safe for the
# existing hosted bootstrap because every compiler/runtime entry point remains
# reachable through normal references; only unreferenced sections are removed.
# Keep this opt-in at the project level so Debug and sanitizer builds remain
# easy to inspect and so downstream embedders can turn it off when debugging.
if(NOQERI_RELEASE_SECTIONS AND NOT MSVC)
  add_compile_options($<$<CONFIG:Release>:-ffunction-sections> $<$<CONFIG:Release>:-fdata-sections>)
  if(APPLE)
    add_link_options($<$<CONFIG:Release>:-Wl,-dead_strip>)
  elseif(NOT WIN32)
    add_link_options($<$<CONFIG:Release>:-Wl,--gc-sections>)
  endif()
endif()
if(NOT NOQERI_COMPILER_PROFILE STREQUAL "balanced" AND
   NOT NOQERI_COMPILER_PROFILE STREQUAL "size" AND
   NOT NOQERI_COMPILER_PROFILE STREQUAL "speed")
  message(FATAL_ERROR "NOQERI_COMPILER_PROFILE must be balanced, size or speed")
endif()
if(NOQERI_COMPILER_PROFILE STREQUAL "size")
  if(MSVC)
    target_compile_options(noqeri-cpp-oracle PRIVATE $<$<CONFIG:Release>:/O1>)
    target_compile_options(noqeri_frontend_objs PRIVATE $<$<CONFIG:Release>:/O1>)
  else()
    target_compile_options(noqeri-cpp-oracle PRIVATE $<$<CONFIG:Release>:-Os>)
    target_compile_options(noqeri_frontend_objs PRIVATE $<$<CONFIG:Release>:-Os>)
  endif()
elseif(NOQERI_COMPILER_PROFILE STREQUAL "speed")
  if(MSVC)
    target_compile_options(noqeri-cpp-oracle PRIVATE $<$<CONFIG:Release>:/O2>)
    target_compile_options(noqeri_frontend_objs PRIVATE $<$<CONFIG:Release>:/O2>)
  else()
    target_compile_options(noqeri-cpp-oracle PRIVATE $<$<CONFIG:Release>:-O3> $<$<CONFIG:Release>:-fno-semantic-interposition>)
    target_compile_options(noqeri_frontend_objs PRIVATE $<$<CONFIG:Release>:-O3> $<$<CONFIG:Release>:-fno-semantic-interposition>)
  endif()
endif()
noqeri_apply_warnings(noqeri_frontend_objs)
noqeri_apply_warnings(noqeri-cpp-oracle)
noqeri_apply_warnings(noqeri-nqri)
noqeri_apply_warnings(noqeri-pkg)
noqeri_apply_warnings(noqeri_ai)
noqeri_apply_warnings(noqeri-ai)
noqeri_apply_warnings(noqeri_owned_collections)
noqeri_apply_warnings(noqeri_compute_runtime)
if(TARGET noqeri-compute-foundation-test)
 noqeri_apply_warnings(noqeri-compute-foundation-test)
endif()
if(TARGET noqeri-owned-collections-test)
	 noqeri_apply_warnings(noqeri-owned-collections-test)
endif()
if(TARGET noqeri-toolchain-test)
 noqeri_apply_warnings(noqeri-toolchain-test)
endif()
noqeri_apply_warnings(noqeri-web)
noqeri_apply_warnings(noqeri_abi)
# Android app embedding: native compiler and interpreter run inside an APK
# via JNI. CLI main() is omitted so a shared library can safely expose the
# same compiler frontend to the mobile activity.
option(NOQERI_BUILD_ANDROID_APP "Build Android JNI compiler embedding" OFF)
if(ANDROID AND NOQERI_BUILD_ANDROID_APP)
 set(NOQERI_ANDROID_BRIDGE_SOURCES ${NOQERI_SOURCES})
 list(REMOVE_ITEM NOQERI_ANDROID_BRIDGE_SOURCES Compiler/bootstrap/cli_host.cpp)
 add_library(noqeri_android SHARED
  ${NOQERI_ANDROID_BRIDGE_SOURCES} AndroidApp/native_bridge.cpp)
 target_include_directories(noqeri_android PRIVATE Include Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri_android PRIVATE cxx_std_17)
 target_compile_definitions(noqeri_android PRIVATE NOQERI_BOOTSTRAP=1)
 noqeri_apply_warnings(noqeri_android)
endif()

# Standalone graphics compiler/renderer qualification avoids platform-specific
# mailbox/PGAS dependencies. Noqeri shader compilation still uses the REAL
# compiler executable and the same C++ shader backend on every host.
option(NOQERI_GRAPHICS_PORTABLE_BUILD
 "Configure shader compiler and graphics library without network/database services" OFF)
option(NOQERI_GRAPHICS_FORCE_SCALAR
 "Force portable scalar framebuffer clears (for architecture qualification)" OFF)
add_library(noqeri_graphics_fastpath STATIC Runtime/native/graphics_fastpath.cpp)
target_include_directories(noqeri_graphics_fastpath PUBLIC
 $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Include>
 $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(noqeri_graphics_fastpath PUBLIC cxx_std_17)
if(NOQERI_GRAPHICS_FORCE_SCALAR)
 target_compile_definitions(noqeri_graphics_fastpath PRIVATE NOQERI_GRAPHICS_FORCE_SCALAR=1)
endif()
noqeri_apply_warnings(noqeri_graphics_fastpath)
install(TARGETS noqeri_graphics_fastpath ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
if(BUILD_TESTING)
 add_executable(noqeri-ai-runtime-test tests/cpp/ai_runtime_test.cpp)
 target_link_libraries(noqeri-ai-runtime-test PRIVATE noqeri_ai)
 target_compile_features(noqeri-ai-runtime-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-ai-runtime-test)
 add_test(NAME noqeri-ai-runtime COMMAND noqeri-ai-runtime-test ${CMAKE_BINARY_DIR}/ai-test-data)
 add_executable(noqeri-lm-runtime-test tests/cpp/lm_runtime_test.cpp)
 target_link_libraries(noqeri-lm-runtime-test PRIVATE noqeri_ai)
 target_compile_features(noqeri-lm-runtime-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-lm-runtime-test)
 add_test(NAME noqeri-lm-runtime COMMAND noqeri-lm-runtime-test ${CMAKE_BINARY_DIR}/lm-test-data)
 add_executable(noqeri-ai-autodiff-deep-test tests/cpp/ai_autodiff_deep_test.cpp)
 target_link_libraries(noqeri-ai-autodiff-deep-test PRIVATE noqeri_ai)
 target_compile_features(noqeri-ai-autodiff-deep-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-ai-autodiff-deep-test)
 add_test(NAME noqeri-ai-autodiff-deep COMMAND noqeri-ai-autodiff-deep-test)
 # Hardware-only target. Deliberately not added to default CTest:
 # no physical CL_DEVICE_TYPE_GPU means a hard failure, not a skip/pass.
 add_executable(noqeri-ai-gpu-hardware-test tests/cpp/ai_gpu_hardware_test.cpp)
 target_link_libraries(noqeri-ai-gpu-hardware-test PRIVATE noqeri_ai)
 target_compile_features(noqeri-ai-gpu-hardware-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-ai-gpu-hardware-test)
 add_executable(noqeri-ai-resume-depth-test tests/cpp/ai_resume_depth_test.cpp)
 target_link_libraries(noqeri-ai-resume-depth-test PRIVATE noqeri_ai)
 target_compile_features(noqeri-ai-resume-depth-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-ai-resume-depth-test)
 add_test(NAME noqeri-ai-resume-depth COMMAND noqeri-ai-resume-depth-test ${CMAKE_BINARY_DIR}/ai-resume-depth)
 add_executable(noqeri-ai-optimizer-test tests/cpp/ai_optimizer_test.cpp)
 target_link_libraries(noqeri-ai-optimizer-test PRIVATE noqeri_ai)
 target_compile_features(noqeri-ai-optimizer-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-ai-optimizer-test)
 add_test(NAME noqeri-ai-optimizer COMMAND noqeri-ai-optimizer-test)
 add_executable(noqeri-ai-framework-test tests/cpp/ai_framework_test.cpp)
 target_link_libraries(noqeri-ai-framework-test PRIVATE noqeri_ai)
 target_compile_features(noqeri-ai-framework-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-ai-framework-test)
 add_test(NAME noqeri-ai-framework COMMAND noqeri-ai-framework-test ${CMAKE_BINARY_DIR}/ai-framework-test-data)
 add_executable(noqeri-ai-swarm-kernels-test tests/cpp/ai_swarm_kernels_test.cpp)
 target_link_libraries(noqeri-ai-swarm-kernels-test PRIVATE noqeri_ai)
 target_compile_features(noqeri-ai-swarm-kernels-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-ai-swarm-kernels-test)
 add_test(NAME noqeri-ai-swarm-kernels COMMAND noqeri-ai-swarm-kernels-test)
 add_executable(noqeri-adamw-c-test tests/cpp/ai_adamw_c_test.cpp)
 target_link_libraries(noqeri-adamw-c-test PRIVATE noqeri_ai)
 target_compile_features(noqeri-adamw-c-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-adamw-c-test)
 add_test(NAME noqeri-adamw-c COMMAND noqeri-adamw-c-test)
 add_executable(noqeri-ai-framework-c-test tests/cpp/ai_framework_c_test.cpp)
 target_link_libraries(noqeri-ai-framework-c-test PRIVATE noqeri_ai)
 target_compile_features(noqeri-ai-framework-c-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-ai-framework-c-test)
 add_test(NAME noqeri-ai-framework-c COMMAND noqeri-ai-framework-c-test)
endif()
if(BUILD_TESTING)
 add_executable(noqeri-websocket-frame-test tests/cpp/websocket_frame_test.cpp)
 target_include_directories(noqeri-websocket-frame-test PRIVATE Include)
 target_compile_features(noqeri-websocket-frame-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-websocket-frame-test)
 add_test(NAME noqeri-websocket-frame COMMAND noqeri-websocket-frame-test)
endif()
if(BUILD_TESTING)
 add_executable(noqeri-graphics-portability-test tests/cpp/graphics_portability_test.cpp)
 target_link_libraries(noqeri-graphics-portability-test PRIVATE noqeri_graphics_fastpath)
 target_compile_features(noqeri-graphics-portability-test PRIVATE cxx_std_17)
 if(NOQERI_GRAPHICS_FORCE_SCALAR)
  target_compile_definitions(noqeri-graphics-portability-test PRIVATE NOQERI_GRAPHICS_FORCE_SCALAR=1)
 endif()
 noqeri_apply_warnings(noqeri-graphics-portability-test)
 add_test(NAME noqeri-graphics-portability COMMAND noqeri-graphics-portability-test)
 add_test(NAME noqeri-graphics-shader-portability
  COMMAND ${CMAKE_COMMAND}
   "-DNOQERI_COMPILER=$<TARGET_FILE:noqeri-cpp-oracle>"
   "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}"
   "-DOUTPUT_ROOT=${CMAKE_CURRENT_BINARY_DIR}"
   -P ${CMAKE_SOURCE_DIR}/tests/cmake/graphics_shader_portability.cmake)
endif()
# Optional cross-platform OS presentation bridge: only the SDL2 surface/window
# adapter is native. All raster algorithms live in Lib/std/render2d.noqeri.
# No SDL2 dependency is imposed on freestanding compiler/runtime targets.
option(NOQERI_ENABLE_SDL2 "Build optional Noqeri OS framebuffer SDL2 adapter" ON)
if(NOQERI_ENABLE_SDL2)
 find_package(SDL2 CONFIG QUIET)
 if(TARGET SDL2::SDL2)
  add_library(noqeri_os_renderer_sdl STATIC Runtime/native/os_renderer_sdl.cpp)
  target_include_directories(noqeri_os_renderer_sdl PUBLIC Include)
  target_link_libraries(noqeri_os_renderer_sdl PUBLIC SDL2::SDL2)
  target_compile_features(noqeri_os_renderer_sdl PUBLIC cxx_std_17)
  noqeri_apply_warnings(noqeri_os_renderer_sdl)
 endif()
endif()

# Optional AI CLI/library are not required for the lightweight core SDK.
# Enable NOQERI_INSTALL_AI=ON for AI/LLM add-on distributions and full previews.
option(NOQERI_INSTALL_AI "Install Noqeri AI runtime CLI and static library" OFF)
if(NOT NOQERI_GRAPHICS_PORTABLE_BUILD OR NOQERI_INSTALL_AI)
 install(TARGETS noqeri-ai RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
 install(TARGETS noqeri_ai ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()

# Publisher metadata is informational; only trusted signatures establish identity.
configure_file(cmake/noethric-publisher.json.in "${CMAKE_CURRENT_BINARY_DIR}/publisher.json" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/publisher.json" DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri)
if(WIN32 AND NOT ANDROID)
 enable_language(RC)
 foreach(tool IN ITEMS noqeri noqeri-nqri noqeri-web noqeri-pkg noqeri_abi noqeri-ai)
  if(TARGET ${tool})
   set(NOQERI_RESOURCE_NAME "${tool}")
   set(NOQERI_RESOURCE_TYPE VFT_APP)
   if(tool STREQUAL "noqeri_abi")
    set(NOQERI_RESOURCE_TYPE VFT_DLL)
   endif()
   configure_file(cmake/noethric-version.rc.in "${CMAKE_CURRENT_BINARY_DIR}/${tool}-version.rc" @ONLY)
   target_sources(${tool} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${tool}-version.rc")
  endif()
 endforeach()
endif()
# Supply both options of the project dual license within archives and installers.
install(FILES LICENSE LICENSE-MIT LICENSES.md LICENSES/Apache-2.0.txt
 DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri)
# Native registry manager is installed alongside the compiler.
# Legacy Node-based JavaScript managers are NOT SDK runtime requirements.
install(FILES Doc/SDK.md Doc/NQNX.md Doc/NQON.md Doc/NQONL.md Doc/NQSV.md DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri)
install(FILES Runtime/nqon.mjs Runtime/nqonl.mjs Runtime/nqnx.mjs Runtime/nqsv.mjs DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/runtime)

# This opt-in mode isolates portable shader generation and native framebuffer
# runtime even on BSD/Android, where networking services differ. A full native
# Noqeri executable/linker for each target is a separate qualification gate.
if(NOQERI_GRAPHICS_PORTABLE_BUILD)
 # The portable profile deliberately omits Linux-specific mailbox/PGAS services,
 # but its installed SDK must still contain the bytecode VM, public headers,
 # and Noqeri-owned standard/runtime source modules.
 install(TARGETS noqeri-cpp-oracle noqeri-nqri noqeri-web noqeri-pkg noqeri-mcp RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
 install(TARGETS noqeri_abi RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
 if(NOQERI_M0_TARGETS)
  install(TARGETS ${NOQERI_M0_TARGETS}
   RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
   LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
   ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
 endif()
 install(TARGETS noqeri_owned_collections noqeri_leash_runtime noqeri_compute_runtime ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
 install(DIRECTORY Include/noqeri/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/noqeri
  FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp")
 foreach(component IN ITEMS Lib Modules Objects Database Runtime Parser)
  install(DIRECTORY ${component}/ DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/${component}
   FILES_MATCHING PATTERN "*.noqeri")
 endforeach()
 install(DIRECTORY Platforms/ PC/ Mac/ Android/
  DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/platforms
  FILES_MATCHING PATTERN "*.noqeri")
 install(FILES Brand/noqeri-emblem.svg Brand/noqeri-banner.txt
  DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/brand)
 include(cmake/NoqeriPackaging.cmake)
 return()
endif()
if(BUILD_TESTING)
 add_executable(noqeri-phi-edge-emitter
   tests/cpp/phi_edge_codegen_test.cpp Compiler/native_backend.cpp)
 target_include_directories(noqeri-phi-edge-emitter PRIVATE
   Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-phi-edge-emitter PRIVATE cxx_std_17)
 target_link_libraries(noqeri-phi-edge-emitter PRIVATE noqeri_abi)
 noqeri_apply_warnings(noqeri-phi-edge-emitter)
 add_executable(noqeri-auto-loop-simd-emitter
   tests/cpp/auto_loop_simd_codegen_test.cpp Compiler/native_backend.cpp)
 target_include_directories(noqeri-auto-loop-simd-emitter PRIVATE
   Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-auto-loop-simd-emitter PRIVATE cxx_std_17)
 target_link_libraries(noqeri-auto-loop-simd-emitter PRIVATE noqeri_abi)
 noqeri_apply_warnings(noqeri-auto-loop-simd-emitter)
 add_executable(noqeri-simd-codegen-test
   tests/cpp/native_simd_emit_test.cpp Compiler/native_backend.cpp)
 target_include_directories(noqeri-simd-codegen-test PRIVATE
   Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-simd-codegen-test PRIVATE cxx_std_17)
 target_link_libraries(noqeri-simd-codegen-test PRIVATE noqeri_abi)
 noqeri_apply_warnings(noqeri-simd-codegen-test)
 add_executable(noqeri-native-immediate-test
   tests/cpp/native_immediate_emit_test.cpp Compiler/native_backend.cpp)
 target_include_directories(noqeri-native-immediate-test PRIVATE
   Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-native-immediate-test PRIVATE cxx_std_17)
 target_link_libraries(noqeri-native-immediate-test PRIVATE noqeri_abi)
 noqeri_apply_warnings(noqeri-native-immediate-test)
 add_test(NAME noqeri-native-immediates
   COMMAND noqeri-native-immediate-test ${CMAKE_CURRENT_BINARY_DIR}/native-immediates.s)
 add_executable(noqeri-fixed-stack-index-test
   tests/cpp/native_fixed_stack_index_test.cpp Compiler/native_backend.cpp)
 target_include_directories(noqeri-fixed-stack-index-test PRIVATE
   Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-fixed-stack-index-test PRIVATE cxx_std_17)
 target_link_libraries(noqeri-fixed-stack-index-test PRIVATE noqeri_abi)
 noqeri_apply_warnings(noqeri-fixed-stack-index-test)
 add_test(NAME noqeri-fixed-stack-index
   COMMAND noqeri-fixed-stack-index-test
           ${CMAKE_CURRENT_BINARY_DIR}/native-fixed-stack-index.s)
 add_executable(noqeri-native-bounds-fastpath-test
   tests/cpp/native_bounds_fastpath_codegen_test.cpp Compiler/native_backend.cpp)
 target_include_directories(noqeri-native-bounds-fastpath-test PRIVATE
   Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-native-bounds-fastpath-test PRIVATE cxx_std_17)
 target_link_libraries(noqeri-native-bounds-fastpath-test PRIVATE noqeri_abi)
 noqeri_apply_warnings(noqeri-native-bounds-fastpath-test)
 add_test(NAME noqeri-native-bounds-fastpath
   COMMAND noqeri-native-bounds-fastpath-test
           ${CMAKE_CURRENT_BINARY_DIR}/native-bounds-fastpath.s)
 add_executable(noqeri-optimizer-gvn-test tests/cpp/optimizer_gvn_regression_test.cpp Compiler/optimizer.cpp)
 target_include_directories(noqeri-optimizer-gvn-test PRIVATE Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-optimizer-gvn-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-optimizer-gvn-test)
 add_test(NAME noqeri-optimizer-gvn COMMAND noqeri-optimizer-gvn-test)
 add_executable(noqeri-optimizer-test tests/cpp/optimizer_liveness_test.cpp Compiler/optimizer.cpp)
 add_executable(noqeri-register-allocator-test tests/cpp/register_allocator_cfg_test.cpp Compiler/register_alloc.cpp)
 target_include_directories(noqeri-register-allocator-test PRIVATE Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-register-allocator-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-register-allocator-test)
 add_test(NAME noqeri-register-allocator-cfg COMMAND noqeri-register-allocator-test)
 target_include_directories(noqeri-optimizer-test PRIVATE Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-optimizer-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-optimizer-test)
 add_test(NAME noqeri-optimizer-liveness COMMAND noqeri-optimizer-test)
 add_executable(noqeri-grammar-1-5-test
  tests/cpp/grammar_1_5_test.cpp
  $<TARGET_OBJECTS:noqeri_frontend_objs>
  Compiler/native_backend.cpp
  Compiler/bootstrap/formatter_host.cpp
  Compiler/bootstrap/package_host.cpp)
 target_include_directories(noqeri-grammar-1-5-test PRIVATE Include Include/noqeri Compiler/bootstrap)
 target_link_libraries(noqeri-grammar-1-5-test PRIVATE noqeri_compute_runtime noqeri_rev Threads::Threads)
 target_compile_features(noqeri-grammar-1-5-test PRIVATE cxx_std_17)
 noqeri_apply_warnings(noqeri-grammar-1-5-test)
 add_test(NAME noqeri-grammar-1-5 COMMAND noqeri-grammar-1-5-test)
 add_test(NAME noqeri-reject-incomplete-hex COMMAND $<TARGET_FILE:noqeri-cpp-oracle> check ${CMAKE_SOURCE_DIR}/tests/invalid_hex_literal.noqeri)
 set_tests_properties(noqeri-reject-incomplete-hex PROPERTIES WILL_FAIL TRUE)
 add_test(NAME noqeri-nqri-selftest COMMAND noqeri-nqri --selftest)
 add_test(NAME noqeri-version COMMAND $<TARGET_FILE:noqeri-cpp-oracle> --version)
 if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64")
  add_test(NAME noqeri-native-selfhost-reproducibility
   COMMAND bash ${CMAKE_SOURCE_DIR}/scripts/bootstrap-native.sh)
 endif()
 find_program(NOQERI_NODE_EXECUTABLE NAMES node node.exe)
 if(NOQERI_NODE_EXECUTABLE)
  add_test(NAME noqeri-agent-loop
   COMMAND ${CMAKE_COMMAND} -E env
   "NOQERI_TEST_COMPILER=$<TARGET_FILE:noqeri-cpp-oracle>"
   "${NOQERI_NODE_EXECUTABLE}" --test
   "${CMAKE_SOURCE_DIR}/tests/agent_loop.test.mjs")
 endif()
 add_test(NAME noqeri-native-web
  COMMAND ${CMAKE_COMMAND}
   "-DNOQERI_WEB=$<TARGET_FILE:noqeri-web>"
   "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}"
   "-DOUTPUT_ROOT=${CMAKE_CURRENT_BINARY_DIR}"
   -P ${CMAKE_SOURCE_DIR}/tests/cmake/native_web_smoke.cmake)
 find_package(Python3 COMPONENTS Interpreter QUIET)
 if(Python3_FOUND)
  add_test(NAME noqeri-bounds-safety COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/bounds_safety.py $<TARGET_FILE:noqeri-cpp-oracle>)
  add_test(NAME noqeri-native-web-rest-api COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/native_web_rest_api.py $<TARGET_FILE:noqeri-web>)
  add_test(NAME noqeri-portable-web-abi COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/portable_web_abi.py $<TARGET_FILE:noqeri-cpp-oracle>)
  set_tests_properties(noqeri-portable-web-abi PROPERTIES RUN_SERIAL TRUE TIMEOUT 45)
 endif()
 add_test(NAME noqeri-check-hello COMMAND $<TARGET_FILE:noqeri-cpp-oracle> check ${CMAKE_SOURCE_DIR}/examples/hello.noqeri)
 add_test(NAME noqeri-tests COMMAND $<TARGET_FILE:noqeri-cpp-oracle> test ${CMAKE_SOURCE_DIR}/tests)
 add_test(NAME noqeri-noqeri-owned-components COMMAND $<TARGET_FILE:noqeri-cpp-oracle> run ${CMAKE_SOURCE_DIR}/tests/noqeri_owned_components.noqeri)
 add_test(NAME noqeri-library-suite COMMAND $<TARGET_FILE:noqeri-cpp-oracle> run ${CMAKE_SOURCE_DIR}/tests/noqeri_library_suite.noqeri)
 add_test(NAME noqeri-ecosystem-smoke COMMAND $<TARGET_FILE:noqeri-cpp-oracle> run ${CMAKE_SOURCE_DIR}/examples/ecosystem_smoke.noqeri)
 add_test(NAME noqeri-short-circuit COMMAND $<TARGET_FILE:noqeri-cpp-oracle> run ${CMAKE_SOURCE_DIR}/tests/short_circuit.noqeri)
 add_test(NAME noqeri-selftest-program COMMAND $<TARGET_FILE:noqeri-cpp-oracle> run ${CMAKE_SOURCE_DIR}/Programs/selftest.noqeri)
 add_test(NAME noqeri-systems-types COMMAND $<TARGET_FILE:noqeri-cpp-oracle> check ${CMAKE_SOURCE_DIR}/tests/systems_types.noqeri)
 add_test(NAME noqeri-systems-native COMMAND $<TARGET_FILE:noqeri-cpp-oracle> build ${CMAKE_SOURCE_DIR}/tests/systems_types.noqeri ${CMAKE_BINARY_DIR}/systems_types.s)
 add_test(NAME noqeri-general-capabilities COMMAND $<TARGET_FILE:noqeri-cpp-oracle> check ${CMAKE_SOURCE_DIR}/tests/general_capabilities.noqeri)
 add_test(NAME noqeri-module-imports COMMAND $<TARGET_FILE:noqeri-cpp-oracle> check ${CMAKE_SOURCE_DIR}/tests/modules_imports.noqeri)
 add_test(NAME noqeri-general-native COMMAND $<TARGET_FILE:noqeri-cpp-oracle> build ${CMAKE_SOURCE_DIR}/examples/general_systems.noqeri ${CMAKE_BINARY_DIR}/general_systems.s)
 add_test(NAME noqeri-freestanding-build COMMAND $<TARGET_FILE:noqeri-cpp-oracle> build ${CMAKE_SOURCE_DIR}/examples/native_hello.noqeri ${CMAKE_BINARY_DIR}/native_hello.s)
 add_test(NAME noqeri-noqeridb COMMAND $<TARGET_FILE:noqeri-cpp-oracle> db ${CMAKE_SOURCE_DIR}/tests/noqeridb.nqd ${CMAKE_BINARY_DIR}/noqeridb-test.nqdb)
 foreach(case IN ITEMS unscoped_delete unscoped_update malformed_where schema_drift)
  if(case STREQUAL "unscoped_delete")
   set(fixture noqeridb_reject_unscoped_delete.nqd)
  elseif(case STREQUAL "unscoped_update")
   set(fixture noqeridb_reject_unscoped_update.nqd)
  elseif(case STREQUAL "malformed_where")
   set(fixture noqeridb_reject_malformed_where.nqd)
  else()
   set(fixture noqeridb_reject_schema_drift.nqd)
  endif()
  add_test(NAME noqeridb-reject-${case} COMMAND $<TARGET_FILE:noqeri-cpp-oracle> db ${CMAKE_SOURCE_DIR}/tests/${fixture} ${CMAKE_BINARY_DIR}/noqeridb-reject-${case}.nqdb)
  set_tests_properties(noqeridb-reject-${case} PROPERTIES WILL_FAIL TRUE)
 endforeach()
 foreach(kind IN ITEMS bool number)
  add_test(NAME noqeridb-reject-corrupt-${kind}
   COMMAND $<TARGET_FILE:noqeri-cpp-oracle> db ${CMAKE_SOURCE_DIR}/tests/noqeridb_read.nqd
    ${CMAKE_SOURCE_DIR}/tests/noqeridb_corrupt_${kind}.nqdb)
  set_tests_properties(noqeridb-reject-corrupt-${kind} PROPERTIES WILL_FAIL TRUE)
 endforeach()
 add_test(NAME noqeri-stress COMMAND $<TARGET_FILE:noqeri-cpp-oracle> stress ${CMAKE_SOURCE_DIR})
 add_test(NAME noqeri-doctor COMMAND $<TARGET_FILE:noqeri-cpp-oracle> doctor ${CMAKE_SOURCE_DIR})
 add_test(NAME noqeri-audit COMMAND $<TARGET_FILE:noqeri-cpp-oracle> audit ${CMAKE_SOURCE_DIR})
endif()

# Experimental POSIX mailbox host runtime. This is a native C ABI adapter,
# not yet an integrated Noqeri standard library or a production SMTP server.
if(UNIX AND NOT APPLE)
 find_package(Threads REQUIRED)
 add_library(noqeri_mailbox_runtime STATIC Runtime/native/mailbox_runtime.cpp)
 target_include_directories(noqeri_mailbox_runtime PUBLIC Include)
 target_compile_features(noqeri_mailbox_runtime PUBLIC cxx_std_17)
 target_link_libraries(noqeri_mailbox_runtime PUBLIC Threads::Threads)
 noqeri_apply_warnings(noqeri_mailbox_runtime)
 if(BUILD_TESTING)
  add_executable(noqeri-mailbox-runtime-test tests/cpp/mailbox_runtime_test.cpp)
  target_link_libraries(noqeri-mailbox-runtime-test PRIVATE noqeri_mailbox_runtime)
  noqeri_apply_warnings(noqeri-mailbox-runtime-test)
  add_test(NAME noqeri-mailbox-runtime COMMAND noqeri-mailbox-runtime-test)
 endif()
endif()

# Cross-platform async socket ABI. Linux uses epoll; other POSIX targets use
# poll and Windows uses WSAPoll. TLS and cloud clients remain optional.
if(UNIX OR WIN32)
 set(NOQERI_ASYNC_SOCKET_SOURCE Runtime/native/async_socket_portable.cpp)
 if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(NOQERI_ASYNC_SOCKET_SOURCE Runtime/native/async_socket.cpp)
 endif()
 add_library(noqeri_async_socket STATIC ${NOQERI_ASYNC_SOCKET_SOURCE})
 target_include_directories(noqeri_async_socket PUBLIC Include)
 target_compile_features(noqeri_async_socket PUBLIC cxx_std_17)
 if(WIN32)
  target_link_libraries(noqeri_async_socket PUBLIC ws2_32)
 endif()
 noqeri_apply_warnings(noqeri_async_socket)
 if(BUILD_TESTING)
  add_executable(noqeri-async-socket-test tests/cpp/async_socket_test.cpp)
  target_link_libraries(noqeri-async-socket-test PRIVATE noqeri_async_socket)
  noqeri_apply_warnings(noqeri-async-socket-test)
  add_test(NAME noqeri-async-socket COMMAND noqeri-async-socket-test)
 endif()
endif()

# Cancellation-aware bounded async task runtime.  Socket readiness remains in
# noqeri_async_socket; this layer owns task admission, cancellation tokens and
# graceful draining so HTTP/database adapters share one lifecycle contract.
add_library(noqeri_async_runtime STATIC Runtime/native/async_runtime.cpp)
target_include_directories(noqeri_async_runtime PUBLIC Include)
target_compile_features(noqeri_async_runtime PUBLIC cxx_std_17)
target_link_libraries(noqeri_async_runtime PUBLIC Threads::Threads)
if(BUILD_TESTING)
 add_executable(noqeri-async-runtime-test tests/cpp/async_runtime_test.cpp)
 target_link_libraries(noqeri-async-runtime-test PRIVATE noqeri_async_runtime)
 add_test(NAME noqeri-async-runtime COMMAND noqeri-async-runtime-test)
endif()

add_library(noqeri_http_runtime STATIC Runtime/native/http_runtime.cpp)
target_include_directories(noqeri_http_runtime PUBLIC Include)
target_compile_features(noqeri_http_runtime PUBLIC cxx_std_17)
target_link_libraries(noqeri_http_runtime PUBLIC Threads::Threads)
if(BUILD_TESTING)
 add_executable(noqeri-http-runtime-test tests/cpp/http_runtime_test.cpp)
 target_link_libraries(noqeri-http-runtime-test PRIVATE noqeri_http_runtime)
 add_test(NAME noqeri-http-runtime COMMAND noqeri-http-runtime-test)
endif()

add_library(noqeri_database_pool STATIC Runtime/native/database_pool.cpp)
target_include_directories(noqeri_database_pool PUBLIC Include)
target_compile_features(noqeri_database_pool PUBLIC cxx_std_17)
target_link_libraries(noqeri_database_pool PUBLIC Threads::Threads noqeri_http_runtime)
find_package(SQLite3 QUIET)
if(SQLite3_FOUND)
 target_compile_definitions(noqeri_database_pool PRIVATE NOQERI_HAS_SQLITE3=1)
 if(TARGET SQLite3::SQLite3)
  target_link_libraries(noqeri_database_pool PUBLIC SQLite3::SQLite3)
 elseif(TARGET SQLite::SQLite3)
  target_link_libraries(noqeri_database_pool PUBLIC SQLite::SQLite3)
 endif()
endif()
find_package(PostgreSQL QUIET)
if(PostgreSQL_FOUND)
 target_compile_definitions(noqeri_database_pool PRIVATE NOQERI_HAS_POSTGRES=1)
 target_link_libraries(noqeri_database_pool PUBLIC PostgreSQL::PostgreSQL)
endif()
if(BUILD_TESTING)
 add_executable(noqeri-database-pool-test tests/cpp/database_pool_test.cpp)
 target_link_libraries(noqeri-database-pool-test PRIVATE noqeri_database_pool)
 add_test(NAME noqeri-database-pool COMMAND noqeri-database-pool-test)
endif()

if(BUILD_TESTING AND Python3_FOUND)
 add_test(NAME noqeri-wasm-nir-smoke COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/wasm_nir_smoke.py $<TARGET_FILE:noqeri-cpp-oracle>)
endif()

add_library(noqeri_jwt STATIC Runtime/native/jwt.cpp)
target_include_directories(noqeri_jwt PUBLIC Include)
target_compile_features(noqeri_jwt PUBLIC cxx_std_17)
find_package(OpenSSL QUIET)
if(OpenSSL_FOUND)
 target_compile_definitions(noqeri_jwt PRIVATE NOQERI_HAS_OPENSSL=1)
 target_link_libraries(noqeri_jwt PUBLIC OpenSSL::Crypto)
endif()
if(CURL_FOUND)
 target_compile_definitions(noqeri_jwt PRIVATE NOQERI_HAS_CURL=1)
 target_link_libraries(noqeri_jwt PUBLIC CURL::libcurl)
endif()

add_library(noqeri_ops STATIC Runtime/native/observability.cpp)
target_include_directories(noqeri_ops PUBLIC Include)
target_compile_features(noqeri_ops PUBLIC cxx_std_17)
target_link_libraries(noqeri_ops PUBLIC Threads::Threads noqeri_http_runtime)
if(CURL_FOUND)
 target_compile_definitions(noqeri_ops PRIVATE NOQERI_HAS_CURL=1)
 target_link_libraries(noqeri_ops PUBLIC CURL::libcurl)
endif()
if(BUILD_TESTING)
 add_executable(noqeri-ops-test tests/cpp/observability_test.cpp)
 target_link_libraries(noqeri-ops-test PRIVATE noqeri_ops)
 add_test(NAME noqeri-ops COMMAND noqeri-ops-test)

 add_executable(noqeri-rev-runtime-test tests/cpp/rev_runtime_test.cpp $<TARGET_OBJECTS:noqeri_frontend_objs>)
 target_include_directories(noqeri-rev-runtime-test PRIVATE Include Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-rev-runtime-test PRIVATE cxx_std_17)
 target_link_libraries(noqeri-rev-runtime-test PRIVATE noqeri_rev Threads::Threads)
 add_test(NAME noqeri-rev-runtime COMMAND noqeri-rev-runtime-test)

 add_executable(noqeri-rev-language-core-test tests/cpp/rev_language_core_test.cpp $<TARGET_OBJECTS:noqeri_frontend_objs>)
 target_include_directories(noqeri-rev-language-core-test PRIVATE Include Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-rev-language-core-test PRIVATE cxx_std_17)
 target_link_libraries(noqeri-rev-language-core-test PRIVATE noqeri_rev Threads::Threads)
 add_test(NAME noqeri-rev-language-core COMMAND noqeri-rev-language-core-test)

 add_executable(noqeri-rev-security-test tests/cpp/rev_security_migration_test.cpp $<TARGET_OBJECTS:noqeri_frontend_objs>)
 target_include_directories(noqeri-rev-security-test PRIVATE Include Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-rev-security-test PRIVATE cxx_std_17)
 target_link_libraries(noqeri-rev-security-test PRIVATE noqeri_rev Threads::Threads)
 add_test(NAME noqeri-rev-security COMMAND noqeri-rev-security-test)

 add_executable(noqeri-rev-stress-test tests/cpp/rev_stress_test.cpp $<TARGET_OBJECTS:noqeri_frontend_objs>)
 target_include_directories(noqeri-rev-stress-test PRIVATE Include Include/noqeri Compiler/bootstrap)
 target_compile_features(noqeri-rev-stress-test PRIVATE cxx_std_17)
 target_link_libraries(noqeri-rev-stress-test PRIVATE noqeri_rev Threads::Threads)
 add_test(NAME noqeri-rev-stress COMMAND noqeri-rev-stress-test)

 add_executable(noqeri-ai-rev-test tests/cpp/ai_rev_test.cpp)
 target_include_directories(noqeri-ai-rev-test PRIVATE Include Include/noqeri)
 target_compile_features(noqeri-ai-rev-test PRIVATE cxx_std_17)
 target_link_libraries(noqeri-ai-rev-test PRIVATE noqeri_ai noqeri_rev Threads::Threads)
 add_test(NAME noqeri-ai-rev COMMAND noqeri-ai-rev-test)

 add_executable(noqeri-rev-embedded-irrigation-test tests/cpp/rev_embedded_irrigation_test.cpp)
 target_include_directories(noqeri-rev-embedded-irrigation-test PRIVATE Include Include/noqeri)
 target_compile_features(noqeri-rev-embedded-irrigation-test PRIVATE cxx_std_17)
 add_test(NAME noqeri-rev-embedded-irrigation COMMAND noqeri-rev-embedded-irrigation-test)
endif()

add_library(noqeri_websocket_server STATIC Runtime/native/websocket_server.cpp)
target_include_directories(noqeri_websocket_server PUBLIC Include)
target_compile_features(noqeri_websocket_server PUBLIC cxx_std_17)
if(BUILD_TESTING)
 add_executable(noqeri-websocket-server-test tests/cpp/websocket_server_test.cpp)
 target_link_libraries(noqeri-websocket-server-test PRIVATE noqeri_websocket_server)
 add_test(NAME noqeri-websocket-server COMMAND noqeri-websocket-server-test)
endif()
if(BUILD_TESTING AND OpenSSL_FOUND)
 add_executable(noqeri-jwt-test tests/cpp/jwt_test.cpp)
 target_link_libraries(noqeri-jwt-test PRIVATE noqeri_jwt)
 add_test(NAME noqeri-jwt COMMAND noqeri-jwt-test)
endif()

# Linux-only experimental mailbox TLS/reactor/durable message helpers.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
 find_package(OpenSSL REQUIRED)
 add_library(noqeri_mailbox_extended STATIC Runtime/native/mailbox_extended.cpp)
 target_include_directories(noqeri_mailbox_extended PUBLIC Include)
 target_compile_features(noqeri_mailbox_extended PUBLIC cxx_std_17)
 target_link_libraries(noqeri_mailbox_extended PUBLIC OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
 noqeri_apply_warnings(noqeri_mailbox_extended)
 if(BUILD_TESTING)
  add_executable(noqeri-mailbox-extended-test tests/cpp/mailbox_extended_test.cpp)
  target_link_libraries(noqeri-mailbox-extended-test PRIVATE noqeri_mailbox_extended)
  noqeri_apply_warnings(noqeri-mailbox-extended-test)
  add_test(NAME noqeri-mailbox-extended COMMAND noqeri-mailbox-extended-test)
  add_executable(noqeri-mailbox-load-test tests/cpp/mailbox_load_test.cpp)
  target_link_libraries(noqeri-mailbox-load-test PRIVATE noqeri_mailbox_extended)
  noqeri_apply_warnings(noqeri-mailbox-load-test)
  add_test(NAME noqeri-mailbox-load COMMAND noqeri-mailbox-load-test 2000)
  set_tests_properties(noqeri-mailbox-load PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
  add_executable(noqeri-mailbox-tls-test tests/cpp/mailbox_tls_test.cpp)
  target_link_libraries(noqeri-mailbox-tls-test PRIVATE noqeri_mailbox_extended)
  noqeri_apply_warnings(noqeri-mailbox-tls-test)
  add_test(NAME noqeri-mailbox-tls COMMAND bash ${CMAKE_SOURCE_DIR}/tests/run-mailbox-tls.sh $<TARGET_FILE:noqeri-mailbox-tls-test>)
 endif()
endif()
if(UNIX OR WIN32)
 install(TARGETS noqeri_async_socket ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()

# Explicit SDK transport bindings used by Prowl. Each target remains buildable
# without its optional provider and then fails closed with ENOSYS at runtime.
add_library(noqeri_tls_client STATIC Runtime/native/tls_client.cpp)
target_include_directories(noqeri_tls_client PUBLIC Include)
target_compile_features(noqeri_tls_client PUBLIC cxx_std_17)
find_package(OpenSSL QUIET)
if(OpenSSL_FOUND)
 target_compile_definitions(noqeri_tls_client PRIVATE NOQERI_HAS_OPENSSL=1)
 target_link_libraries(noqeri_tls_client PUBLIC OpenSSL::SSL OpenSSL::Crypto)
endif()
noqeri_apply_warnings(noqeri_tls_client)

add_library(noqeri_postgrest STATIC Runtime/native/postgrest.cpp)
target_include_directories(noqeri_postgrest PUBLIC Include)
target_compile_features(noqeri_postgrest PUBLIC cxx_std_17)
find_package(CURL QUIET)
if(CURL_FOUND)
 target_compile_definitions(noqeri_postgrest PRIVATE NOQERI_HAS_CURL=1)
 target_link_libraries(noqeri_postgrest PUBLIC CURL::libcurl)
endif()
noqeri_apply_warnings(noqeri_postgrest)

if(UNIX)
 add_library(noqeri_redis_streams STATIC Runtime/native/redis_streams.cpp)
 target_include_directories(noqeri_redis_streams PUBLIC Include)
 target_compile_features(noqeri_redis_streams PUBLIC cxx_std_17)
 if(OpenSSL_FOUND)
  target_compile_definitions(noqeri_redis_streams PRIVATE NOQERI_HAS_OPENSSL=1)
  target_link_libraries(noqeri_redis_streams PUBLIC OpenSSL::SSL OpenSSL::Crypto)
 endif()
 noqeri_apply_warnings(noqeri_redis_streams)
 if(BUILD_TESTING)
  add_executable(noqeri-redis-streams-test tests/cpp/redis_streams_test.cpp)
  target_link_libraries(noqeri-redis-streams-test PRIVATE noqeri_redis_streams)
  noqeri_apply_warnings(noqeri-redis-streams-test)
  add_test(NAME noqeri-redis-streams COMMAND noqeri-redis-streams-test)
 endif()
endif()
install(TARGETS noqeri_tls_client noqeri_postgrest
 ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
if(UNIX)
 install(TARGETS noqeri_redis_streams ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
install(TARGETS noqeri-cpp-oracle noqeri-nqri noqeri-web noqeri-pkg noqeri-mcp noqeri_abi noqeri_leash_runtime noqeri_compute_runtime
 RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
 LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
 ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
if(NOQERI_M0_TARGETS)
 install(TARGETS ${NOQERI_M0_TARGETS}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
# Header installed through existing public include/noqeri rule.
install(DIRECTORY Include/noqeri/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/noqeri FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp")
install(DIRECTORY Lib/ DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/Lib FILES_MATCHING PATTERN "*.noqeri")
install(FILES Runtime/noqeri-web-runtime.mjs DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/runtime)
install(DIRECTORY Modules/ DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/Modules FILES_MATCHING PATTERN "*.noqeri")
install(DIRECTORY Objects/ DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/Objects FILES_MATCHING PATTERN "*.noqeri")
install(DIRECTORY Database/ DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/Database FILES_MATCHING PATTERN "*.noqeri")
install(DIRECTORY Runtime/ DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/Runtime FILES_MATCHING PATTERN "*.noqeri")
install(DIRECTORY Parser/ DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/Parser FILES_MATCHING PATTERN "*.noqeri")
install(DIRECTORY Platforms/ PC/ Mac/ Android/ DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/platforms FILES_MATCHING PATTERN "*.noqeri")
install(FILES Brand/noqeri-emblem.svg Brand/noqeri-banner.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/noqeri/brand)

# Experimental PGAS transport. Kept separate from the compiler and mailbox
# runtime until native Noqeri FFI linking and security qualification pass.
if(UNIX AND NOT APPLE)
 find_package(Threads REQUIRED)
 find_package(OpenSSL REQUIRED)
 # RDMA is an OPTIONAL real libibverbs backend. Without rdma-core headers
 # and shared library, the API exists but explicitly returns -ENOTSUP.
 option(NOQERI_ENABLE_RDMA "Build optional libibverbs RDMA provider" ON)
 add_library(noqeri_pgas_rdma STATIC Runtime/native/pgas_rdma.cpp)
 target_include_directories(noqeri_pgas_rdma PUBLIC Include)
 target_compile_features(noqeri_pgas_rdma PUBLIC cxx_std_17)
 if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOQERI_ENABLE_RDMA)
  find_path(NOQERI_IBVERBS_INCLUDE_DIR infiniband/verbs.h)
  find_library(NOQERI_IBVERBS_LIBRARY ibverbs)
  if(NOQERI_IBVERBS_INCLUDE_DIR AND NOQERI_IBVERBS_LIBRARY)
   target_compile_definitions(noqeri_pgas_rdma PRIVATE NOQERI_HAS_IBVERBS=1)
   target_include_directories(noqeri_pgas_rdma PRIVATE ${NOQERI_IBVERBS_INCLUDE_DIR})
   target_link_libraries(noqeri_pgas_rdma PUBLIC ${NOQERI_IBVERBS_LIBRARY})
   message(STATUS "Noqeri experimental RDMA: libibverbs provider enabled")
  else()
   message(STATUS "Noqeri RDMA: libibverbs unavailable, explicit ENOTSUP stub only")
  endif()
 endif()
 noqeri_apply_warnings(noqeri_pgas_rdma)
 add_library(noqeri_pgas_runtime STATIC Runtime/native/pgas_runtime.cpp)
 add_library(noqeri_pgas_replication STATIC Runtime/native/pgas_replication.cpp)
 target_include_directories(noqeri_pgas_replication PUBLIC Include)
 target_compile_features(noqeri_pgas_replication PUBLIC cxx_std_17)
 target_link_libraries(noqeri_pgas_replication PUBLIC noqeri_pgas_tls_gateway)
 noqeri_apply_warnings(noqeri_pgas_replication)
 add_library(noqeri_pgas_tls_gateway STATIC Runtime/native/pgas_tls_gateway.cpp)
 target_include_directories(noqeri_pgas_tls_gateway PUBLIC Include)
 target_compile_features(noqeri_pgas_tls_gateway PUBLIC cxx_std_17)
 target_link_libraries(noqeri_pgas_tls_gateway PUBLIC OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
 noqeri_apply_warnings(noqeri_pgas_tls_gateway)
 target_include_directories(noqeri_pgas_runtime PUBLIC Include)
 target_compile_features(noqeri_pgas_runtime PUBLIC cxx_std_17)
 target_link_libraries(noqeri_pgas_runtime PUBLIC Threads::Threads)
 noqeri_apply_warnings(noqeri_pgas_runtime)
 if(BUILD_TESTING)
  add_executable(noqeri-pgas-runtime-test tests/cpp/pgas_runtime_test.cpp)
  target_link_libraries(noqeri-pgas-runtime-test PRIVATE noqeri_pgas_runtime)
  noqeri_apply_warnings(noqeri-pgas-runtime-test)
  add_test(NAME noqeri-pgas-runtime COMMAND noqeri-pgas-runtime-test)
  add_executable(noqeri-pgas-process-test tests/cpp/pgas_process_test.cpp)
  target_link_libraries(noqeri-pgas-process-test PRIVATE noqeri_pgas_runtime)
  noqeri_apply_warnings(noqeri-pgas-process-test)
  add_test(NAME noqeri-pgas-process COMMAND noqeri-pgas-process-test)
  add_executable(noqeri-pgas-durable-test tests/cpp/pgas_durable_test.cpp)
  target_link_libraries(noqeri-pgas-durable-test PRIVATE noqeri_pgas_runtime)
  noqeri_apply_warnings(noqeri-pgas-durable-test)
  add_test(NAME noqeri-pgas-durable COMMAND noqeri-pgas-durable-test)
  add_executable(noqeri-pgas-tls-test tests/cpp/pgas_tls_test.cpp)
  target_link_libraries(noqeri-pgas-tls-test PRIVATE noqeri_pgas_runtime noqeri_pgas_tls_gateway)
  noqeri_apply_warnings(noqeri-pgas-tls-test)
  add_test(NAME noqeri-pgas-tls COMMAND bash ${CMAKE_SOURCE_DIR}/tests/scripts/pgas-tls-cert-test.sh $<TARGET_FILE:noqeri-pgas-tls-test>)
  add_executable(noqeri-pgas-rdma-probe-test tests/cpp/pgas_rdma_probe_test.cpp)
  target_link_libraries(noqeri-pgas-rdma-probe-test PRIVATE noqeri_pgas_rdma)
  noqeri_apply_warnings(noqeri-pgas-rdma-probe-test)
  add_test(NAME noqeri-pgas-rdma-probe COMMAND noqeri-pgas-rdma-probe-test)
  add_executable(noqeri-pgas-replication-test tests/cpp/pgas_replication_test.cpp)
  target_link_libraries(noqeri-pgas-replication-test PRIVATE noqeri_pgas_runtime noqeri_pgas_replication)
  noqeri_apply_warnings(noqeri-pgas-replication-test)
  add_test(NAME noqeri-pgas-replication
    COMMAND bash ${CMAKE_SOURCE_DIR}/tests/scripts/pgas-tls-cert-test.sh $<TARGET_FILE:noqeri-pgas-replication-test>)
  # Operator-run two-physical-host mTLS acceptance tool: compiled in CI but
  # not misreported as physically tested by a single GitHub runner.
  add_executable(noqeri-pgas-cross-host-smoke tests/cpp/pgas_cross_host_smoke.cpp)
  target_link_libraries(noqeri-pgas-cross-host-smoke PRIVATE noqeri_pgas_runtime noqeri_pgas_tls_gateway)
  noqeri_apply_warnings(noqeri-pgas-cross-host-smoke)
 endif()
endif()


# Full builds use the same native packaging metadata as the portable SDK.
include(cmake/NoqeriPackaging.cmake)

# Optional Vulkan host ABI; never silently replace unavailable GPU support.
option(NOQERI_ENABLE_VULKAN_RENDER "Build the optional Vulkan offscreen host adapter" OFF)
if(NOQERI_ENABLE_VULKAN_RENDER)
  find_package(Vulkan REQUIRED)
  add_library(noqeri_vulkan_render STATIC Runtime/native/vulkan_render.cpp)
  target_include_directories(noqeri_vulkan_render PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Include")
  target_compile_features(noqeri_vulkan_render PUBLIC cxx_std_17)
  target_link_libraries(noqeri_vulkan_render PUBLIC Vulkan::Vulkan Threads::Threads)
  install(TARGETS noqeri_vulkan_render ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()

