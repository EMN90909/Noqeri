#include "noe.hpp"
#include "targets.hpp"
#include "noqeri/compute_runtime.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int fail(const char* name, const std::string& msg) {
    std::cerr << "grammar_1_5_test FAILED [" << name << "]: " << msg << "\n";
    return 1;
}

bool hasDiag(const noe::CompileResult& res, const std::string& codePrefix) {
    for (const auto& d : res.diagnostics.items()) {
        if (d.code.rfind(codePrefix, 0) == 0) return true;
    }
    return false;
}

std::int32_t captureWrite(void* ctx, const char* data, std::size_t size) {
    auto* buf = static_cast<std::string*>(ctx);
    if (buf && data && size > 0) buf->append(data, size);
    return 0;
}

std::int64_t evalChecked(const char* name, const std::string& source, bool* ok) {
    noe::CompileOptions opts;
    opts.optimization = noe::OptimizationLevel::O1;
    opts.allowUnsafe = false;
    auto compiled = noe::compileSource(source + "\nprint(main())\n", opts);
    if (compiled.diagnostics.hasErrors()) {
        compiled.diagnostics.print("<test>");
        fail(name, "unexpected compile errors");
        *ok = false;
        return -1;
    }
    std::string out;
    noqeri_abi abi{};
    abi.abi_version = NOQERI_ABI_VERSION;
    abi.struct_size = sizeof(noqeri_abi);
    abi.context = &out;
    abi.write = &captureWrite;
    noe::Interpreter interp(&abi, true);
    if (interp.run(compiled.nir) != 0) {
        fail(name, "checked interpreter returned non-zero");
        *ok = false;
        return -1;
    }
    try {
        *ok = true;
        return std::stoll(out);
    } catch (...) {
        fail(name, "failed to parse interpreter output: '" + out + "'");
        *ok = false;
        return -1;
    }
}

bool checkNativeAndCEmit(const char* name, const std::string& source, bool allowUnsafe = false) {
    namespace fs = std::filesystem;
    noe::CompileOptions opts;
    opts.optimization = noe::OptimizationLevel::O1;
    opts.allowUnsafe = allowUnsafe;
    auto compiled = noe::compileSource(source, opts);
    if (compiled.diagnostics.hasErrors()) {
        fail(name, "compile errors before backend check");
        return false;
    }
    const auto cPath = fs::temp_directory_path() / "noqeri_grammar_1_5_check.c";
    const auto asmPath = fs::temp_directory_path() / "noqeri_grammar_1_5_check.s";
    if (!noe::PortableCBackend{}.emitSource(compiled.nir, cPath, compiled.diagnostics)) {
        compiled.diagnostics.print("<c-emit>");
        fail(name, "PortableCBackend failed");
        return false;
    }
    if (!noe::NativeBackend{}.emitAssembly(compiled.nir, asmPath, compiled.diagnostics)) {
        compiled.diagnostics.print("<native-emit>");
        fail(name, "NativeBackend failed");
        return false;
    }
    std::error_code ec;
    const auto cSize = fs::file_size(cPath, ec);
    const auto asmSize = fs::file_size(asmPath, ec);
    fs::remove(cPath, ec);
    fs::remove(asmPath, ec);
    if (cSize == 0 || asmSize == 0) {
        fail(name, "emitted backend output is empty");
        return false;
    }
    return true;
}

} // namespace

int main() {
    bool ok = false;

    // 1. fn / struct aliases, := decls, expression body, generics + nested >> + [N]T
    {
        const std::string src = R"(
struct Box<T> {
    val: T
}
fn add(a: int, b: int): int = a + b
fn id<T>(x: T): T = x
fn main(): int {
    x := 10
    y: int := 20
    x = add(x, y)
    arr: [4]int := [5; 4]
    let p: Box<Box<int>>
    p.val.val = id(12)
    return x + arr[0] + arr[3] + p.val.val
}
)";
        const auto v = evalChecked("aliases_generics_arrays", src, &ok);
        if (!ok || v != 52) return fail("aliases_generics_arrays", "expected 52, got " + std::to_string(v));
        if (!checkNativeAndCEmit("aliases_generics_arrays", src)) return 1;
    }

    // 2. loop, range for (.. and ..=), continue/break
    {
        const std::string src = R"(
fn main(): int {
    sum := 0
    for i in 0..5 {
        if i == 2 { continue }
        sum = sum + i
    }
    for j in 1..=3 {
        sum = sum + j
    }
    k := 0
    loop {
        k = k + 1
        if k == 4 { break }
    }
    return sum + k
}
)";
        // 0 + 1 + 3 + 4 = 8; + (1+2+3=6) = 14; + 4 = 18
        const auto v = evalChecked("loops_ranges", src, &ok);
        if (!ok || v != 18) return fail("loops_ranges", "expected 18, got " + std::to_string(v));
        if (!checkNativeAndCEmit("loops_ranges", src)) return 1;
    }

    // 3. defer LIFO on normal exit, return, and break
    {
        const std::string src = R"(
fn push_digit(log: &mut int, d: int): void {
    *log = (*log) * 10 + d
}
fn early_return(log: &mut int): int {
    defer push_digit(log, 1)
    defer {
        push_digit(log, 2)
    }
    if true {
        defer push_digit(log, 3)
        return 42
    }
    return 0
}
fn main(): int {
    acc := 0
    r := early_return(&mut acc)
    for i in 0..3 {
        defer push_digit(&mut acc, 9)
        if i == 1 { break }
    }
    // early_return defers LIFO: 3, then 2, then 1 => acc = 321
    // loop iter 0 normal exit pushes 9 -> 3219; iter 1 break pushes 9 -> 32199
    if r != 42 { return -1 }
    return acc
}
)";
        const auto v = evalChecked("defer_lifo", src, &ok);
        if (!ok || v != 32199) return fail("defer_lifo", "expected 32199, got " + std::to_string(v));
        if (!checkNativeAndCEmit("defer_lifo", src)) return 1;
    }

    // 4. Conditional expression if ... then ... else ...
    {
        const std::string src = R"(
fn side(flag: &mut int, v: int): int {
    *flag = *flag + 1
    return v
}
fn main(): int {
    calls := 0
    chosen := if 3 > 1 then side(&mut calls, 100) else side(&mut calls, 200)
    second := if 1 > 3 then 10 else 20
    return chosen + second + calls * 1000
}
)";
        // Short-circuit: calls should be 1 => 1120
        const auto v = evalChecked("if_then_else", src, &ok);
        if (!ok || v != 1120) return fail("if_then_else", "expected 1120, got " + std::to_string(v));
        if (!checkNativeAndCEmit("if_then_else", src)) return 1;
    }

    // 5. Comprehensions ([x in src], [x in src if cond], [x in src: tx], [x in src if cond: tx])
    {
        const std::string src = R"(
fn main(): int {
    nums := [1, 2, 6, 8]
    a := [x in nums if x > 2]
    b := [x in nums: x * 2]
    c := [x in nums if x > 2: x * 2]
    s: []int := slice(nums)
    d := [x in s if x == 2: x + 10]
    return a[0] + a[1] + b[0] + c[0] + c[1] + d[0] + (len(a) as int)
}
)";
        // a=[6,8] (14), b[0]=2, c=[12,16] (28), d=[12], len(a)=2 => 14+2+28+12+2 = 58
        const auto v = evalChecked("comprehensions", src, &ok);
        if (!ok || v != 58) return fail("comprehensions", "expected 58, got " + std::to_string(v));
    }

    // 6. Bitwise operators &, |, ^, <<, >>, ~
    {
        const std::string src = R"(
fn main(): int {
    a: u32 := 0x0F
    b: u32 := 0x33
    x := (a & b) as int           // 0x03 = 3
    y := (a | b) as int           // 0x3F = 63
    z := (a ^ b) as int           // 0x3C = 60
    s1 := ((1 as u32) << 4) as int // 16
    s2 := ((64 as u32) >> 2) as int // 16
    inv := (~(0 as u8)) as int     // 255
    return x + y + z + s1 + s2 + inv
}
)";
        // 3 + 63 + 60 + 16 + 16 + 255 = 413
        const auto v = evalChecked("bitwise", src, &ok);
        if (!ok || v != 413) return fail("bitwise", "expected 413, got " + std::to_string(v));
        if (!checkNativeAndCEmit("bitwise", src)) return 1;
    }

    // 7. wrapping.* and saturating.*
    {
        const std::string src = R"(
fn main(): int {
    w1 := wrapping.add(250 as u8, 10 as u8) as int   // 4
    w2 := wrapping.sub(2 as u8, 5 as u8) as int     // 253
    w3 := wrapping.mul(16 as u8, 17 as u8) as int   // 16
    s1 := saturating.add(250 as u8, 20 as u8) as int // 255
    s2 := saturating.sub(3 as u8, 9 as u8) as int   // 0
    s3 := saturating.add(120 as i8, 30 as i8) as int // 127
    s4 := saturating.sub(-120 as i8, 30 as i8) as int // -128
    return w1 + w2 + w3 + s1 + s2 + s3 + s4
}
)";
        // 4 + 253 + 16 + 255 + 0 + 127 - 128 = 527
        const auto v = evalChecked("wrapping_saturating", src, &ok);
        if (!ok || v != 527) return fail("wrapping_saturating", "expected 527, got " + std::to_string(v));
        if (!checkNativeAndCEmit("wrapping_saturating", src)) return 1;
    }

    // 8. @bits(u16, order: lsb0), @align, @packed, sizeof/alignof, raw.borrow_slice
    {
        const std::string src = R"(
@bits(u16, order: lsb0)
struct Header {
    version: u4
    flags: u4
    length: u8
}
@align(64)
struct Frame {
    data: [64]u8
}
@noalloc
@noblock
@abi("C")
@section(".text.checksum")
export fn sum_bytes(view: []u8): u32 {
    total: u32 := 0
    for b in view {
        total = wrapping.add(total, b as u32)
    }
    return total
}
fn main(): int {
    let h: Header
    h.version = 1
    h.flags = 2
    h.length = 3
    let rawBits: int = 0
    unsafe {
        p := (&h) as *u16
        rawBits = (*p) as int
    }
    let fr: Frame
    fr.data[0] = 10
    fr.data[1] = 20
    let s: u32 = 0
    unsafe {
        v := raw.borrow_slice(&fr.data[0], 64)
        s = sum_bytes(v)
    }
    sz := sizeof(Header) as int
    al := alignof(Frame) as int
    // rawBits = 0x0321 = 801; s = 30; sz = 2; al = 64 => 897
    if (h.version as int) != 1 || (h.flags as int) != 2 || (h.length as int) != 3 { return -1 }
    return rawBits + (s as int) + sz + al
}
)";
        const auto v = evalChecked("bits_align_attributes", src, &ok);
        if (!ok || v != 897) return fail("bits_align_attributes", "expected 897, got " + std::to_string(v));
        if (!checkNativeAndCEmit("bits_align_attributes", src)) return 1;
    }

    // 9. Contextual keywords compatibility (existing code using loop/defer/then as variable names)
    {
        const std::string src = R"(
fn main(): int {
    let loop = 10
    let defer = 20
    let then = 30
    return loop + defer + then
}
)";
        const auto v = evalChecked("contextual_compat", src, &ok);
        if (!ok || v != 60) return fail("contextual_compat", "expected 60, got " + std::to_string(v));
    }

    // 10. Negative & Security Tests
    {
        // @noalloc direct allocation
        auto r1 = noe::compileSource(R"(
@noalloc
fn bad(): int {
    xs := [1, 2]
    xs.push(3)
    return 0
}
)");
        if (!hasDiag(r1, "NQR-S6101")) return fail("neg_noalloc_direct", "expected NQR-S6101");

        // @noalloc transitive allocation
        auto r2 = noe::compileSource(R"(
fn helper(): int {
    xs := [1, 2, 3]
    ys := [x in xs: x * 2]
    return len(ys) as int
}
@noalloc
fn outer(): int = helper()
)");
        if (!hasDiag(r2, "NQR-S6101")) return fail("neg_noalloc_transitive", "expected NQR-S6101");

        // @noblock violation
        auto r3 = noe::compileSource(R"(
extern fn sleep(ms: int): void
@noblock
fn wait_here(): void { sleep(1) }
)");
        if (!hasDiag(r3, "NQR-S6102")) return fail("neg_noblock", "expected NQR-S6102");

        // Immutable reference &T write rejected
        auto r4 = noe::compileSource(R"(
fn mutate(r: &int): void {
    *r = 5
}
)");
        if (!hasDiag(r4, "NQR-T3132")) return fail("neg_immut_ref", "expected NQR-T3132");

        // Escaping local &int rejected
        auto r5 = noe::compileSource(R"(
fn leak(): &int {
    x := 5
    return &x
}
)");
        if (!hasDiag(r5, "NQR-L4101")) return fail("neg_escape_ref", "expected NQR-L4101");

        // Non-power-of-two @align rejected
        auto r6 = noe::compileSource(R"(
@align(3)
struct Bad { a: int }
)");
        if (!hasDiag(r6, "NQR-P2040")) return fail("neg_align", "expected NQR-P2040");

        // Incompatible conditional expression branches
        auto r7 = noe::compileSource(R"(
fn main(): int {
    x := if true then 1 else "nope"
    return 0
}
)");
        if (!hasDiag(r7, "NQR-T3130")) return fail("neg_cond_mismatch", "expected NQR-T3130");

        // &mut of const rejected
        auto r8 = noe::compileSource(R"(
fn main(): int {
    const x = 10
    p := &mut x
    return *p
}
)");
        if (!hasDiag(r8, "NQR-T3014")) return fail("neg_mut_const", "expected NQR-T3014");
    }

    // 11. Formatter styles (Preserve, Compact, Readable) and idempotence
    {
        noe::Diagnostics d;
        const std::string raw = R"(function add(a: int, b: int): int {
    let x = a + b
    let mask = (~x & 0xFF) ^ 1
    return mask << 1
}
record Point { x: int, y: int })";
        const std::string c1 = noe::Formatter{}.format(raw, d, noe::FormatStyle::Compact);
        const std::string c2 = noe::Formatter{}.format(c1, d, noe::FormatStyle::Compact);
        if (d.hasErrors() || c1 != c2) return fail("formatter_compact_idempotent", "compact not idempotent");
        if (c1.find("fn add") == std::string::npos || c1.find("x := ") == std::string::npos || c1.find("struct Point") == std::string::npos)
            return fail("formatter_compact_tokens", "compact missing fn/struct/:=\n" + c1);

        const std::string rd1 = noe::Formatter{}.format(c1, d, noe::FormatStyle::Readable);
        const std::string rd2 = noe::Formatter{}.format(rd1, d, noe::FormatStyle::Readable);
        if (d.hasErrors() || rd1 != rd2) return fail("formatter_readable_idempotent", "readable not idempotent");
        if (rd1.find("function add") == std::string::npos || rd1.find("let x = ") == std::string::npos || rd1.find("record Point") == std::string::npos)
            return fail("formatter_readable_tokens", "readable missing function/record/let=\n" + rd1);
    }

    // 12. Expanded processor/instruction control, asm effects, and comptime assertions
    {
        const std::string src = R"(
@align(64)
struct CacheLine { data: [64]u8 }
comptime {
    assert(sizeof(CacheLine) == 64)
    assert(alignof(CacheLine) == 64)
}
@section(".text.boot")
@noalloc
@noblock
export fn probe(x: u64): u64 {
    unsafe {
        asm("nop", effects: .none)
        asm("nop", effects: .memory)
        intrinsic("compiler.fence")
        intrinsic("cpu.mfence")
        intrinsic("cpu.lfence")
        intrinsic("cpu.sfence")
        intrinsic("x86.pause")
        intrinsic("x86.nop")
        p := intrinsic("cpu.popcnt", x)
        z := intrinsic("cpu.clz", x)
        t := intrinsic("cpu.ctz", x)
        b32 := intrinsic("cpu.bswap32", 0x12345678 as u32) as u64
        b64 := intrinsic("cpu.bswap64", x)
        rl := intrinsic("cpu.rotl64", x, 4 as u32)
        rr := intrinsic("cpu.rotr64", x, 4 as u32)
        return p + z + t + (b32 & (0xFF as u64)) + (b64 & (0xFF as u64)) + (rl & (0xFF as u64)) + (rr & (0xFF as u64))
    }
}
fn main(): int {
    return probe(0x0102030405060708 as u64) as int
}
)";
        // popcnt=13, clz=7, ctz=3, b32&0xFF=0x12(18), b64&0xFF=0x01(1), rl&0xFF=0x80(128), rr&0xFF=0x70(112) => 282
        const auto v = evalChecked("processor_intrinsics", src, &ok);
        if (!ok || v != 282) return fail("processor_intrinsics", "expected 282, got " + std::to_string(v));
        if (!checkNativeAndCEmit("processor_intrinsics", src)) return 1;

        // Privileged bare-metal x86 intrinsics must emit cleanly to C11 and Native x86-64
        const std::string bareMetal = R"(
@abi("C")
@section(".text.kernel")
@noalloc
@noblock
export fn bare_ops(port: u16, addr: *u8): u64 {
    unsafe {
        intrinsic("x86.cli")
        intrinsic("x86.out8", port, 0xAA as u8)
        _v := intrinsic("x86.in8", port)
        cr3 := intrinsic("x86.read_cr3")
        intrinsic("x86.write_cr3", cr3)
        intrinsic("x86.invlpg", addr)
        intrinsic("x86.clflush", addr)
        intrinsic("cpu.prefetch", addr)
        intrinsic("x86.sti")
        return cr3
    }
}
)";
        if (!checkNativeAndCEmit("bare_metal_privileged", bareMetal)) return 1;

        // Freestanding C11 emit succeeds for bare-metal and rejects hosted allocations
        auto compBare = noe::compileSource(bareMetal);
        if (compBare.diagnostics.hasErrors()) return fail("freestanding_compile", "unexpected compile error");
        const auto fsPath = std::filesystem::temp_directory_path() / "noqeri_g15_freestanding.c";
        if (!noe::PortableCBackend{}.emitSource(compBare.nir, fsPath, compBare.diagnostics, true))
            return fail("freestanding_emit", "freestanding C11 emit failed");
        std::error_code ec;
        std::filesystem::remove(fsPath, ec);

        auto compHosted = noe::compileSource(R"(
fn main(): int {
    nums := [1, 2]
    nums.append(3)
    return nums.length() as int
}
)");
        if (noe::PortableCBackend{}.emitSource(compHosted.nir, fsPath, compHosted.diagnostics, true))
            return fail("freestanding_rejects_hosted", "expected freestanding emit to reject growable list");
        std::filesystem::remove(fsPath, ec);
    }

    // 13. Additional Static Safety Checks (comptime assert, @bits/@packed refs, StoreMemory escape)
    {
        auto rComptime = noe::compileSource(R"(
struct S { a: u8 }
comptime { assert(sizeof(S) == 99) }
)");
        if (!hasDiag(rComptime, "NQR-T3135")) return fail("neg_comptime_assert", "expected NQR-T3135");

        auto rBitRef = noe::compileSource(R"(
@bits(u16, order: lsb0)
struct H { a: u4, b: u12 }
fn main(): int {
    let h: H
    p := &h.a
    return 0
}
)");
        if (!hasDiag(rBitRef, "NQR-T3133")) return fail("neg_bitfield_ref", "expected NQR-T3133");

        auto rPackedRef = noe::compileSource(R"(
@packed
struct P { tag: u8, val: u64 }
fn main(): int {
    let p: P
    q := &p.val
    return 0
}
)");
        if (!hasDiag(rPackedRef, "NQR-T3134")) return fail("neg_packed_ref", "expected NQR-T3134");

        auto rAsmEff = noe::compileSource(R"(
fn main(): int {
    unsafe { asm("nop", effects: .bogus) }
    return 0
}
)");
        if (!hasDiag(rAsmEff, "NQR-T3136")) return fail("neg_asm_effect", "expected NQR-T3136");
    }

    // 14. @bits validation, freestanding print, ordered/fetch atomics, @abi("C") signatures, cpuid
    {
        auto rBadOrder = noe::compileSource(R"(
@bits(u16, order: big)
struct B { a: u8, b: u8 }
)");
        if (!hasDiag(rBadOrder, "NQR-P2045")) return fail("bits_bad_order", "expected NQR-P2045");

        auto rBadBacking = noe::compileSource(R"(
@bits(u128, order: lsb0)
struct B { a: u8 }
)");
        if (!hasDiag(rBadBacking, "NQR-P2045")) return fail("bits_bad_backing", "expected NQR-P2045");

        auto rOverflow = noe::compileSource(R"(
@bits(u8, order: lsb0)
struct B { a: u4, b: u5 }
)");
        if (!hasDiag(rOverflow, "NQR-P2045")) return fail("bits_overflow", "expected NQR-P2045");

        auto rNonInt = noe::compileSource(R"(
@bits(u32, order: lsb0)
struct B { a: float }
)");
        if (!hasDiag(rNonInt, "NQR-P2045")) return fail("bits_non_int", "expected NQR-P2045");

        bool ok = false;
        const auto atomicSum = evalChecked("ordered_fetch_atomics", R"(
fn main(): int {
    let x: u64 = 10
    unsafe {
        p := &x
        atomic.store_release(p, 20 as u64)
        a := atomic.load_acquire(p)
        b := atomic.fetch_add(p, 5 as u64)
        c := atomic.fetch_sub(p, 3 as u64)
        d := atomic.fetch_or(p, 1 as u64)
        atomic.fence_acq_rel()
        return (a + b + c + d + atomic.load_relaxed(p)) as int
    }
}
)", &ok);
        if (!ok || atomicSum != (20 + 20 + 25 + 22 + 23))
            return fail("ordered_fetch_atomics", "unexpected atomic sum " + std::to_string(atomicSum));

        auto rAbiC = noe::compileSource(R"(
@abi("C")
extern fn c_helper(a: u32, b: float): u32

@abi("C")
export fn nq_c_entry(x: u32, y: float): u32 {
    return x + (y as u32)
}

@abi("C")
export fn nq_c_void(x: u32): void {
}
)");
        if (rAbiC.diagnostics.hasErrors()) return fail("abi_c_compile", "unexpected compile errors");
        const auto cPath = std::filesystem::temp_directory_path() / "noqeri_abi_c_check.c";
        if (!noe::PortableCBackend{}.emitSource(rAbiC.nir, cPath, rAbiC.diagnostics, false))
            return fail("abi_c_emit", "PortableCBackend failed");
        std::ifstream ifs(cPath);
        std::string emitted((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        std::error_code ec;
        std::filesystem::remove(cPath, ec);
        if (emitted.find("extern uint32_t c_helper(uint32_t, double);") == std::string::npos ||
            emitted.find("uint32_t nq_c_entry(uint32_t p0, double p1)") == std::string::npos ||
            emitted.find("void nq_c_void(uint32_t p0)") == std::string::npos) {
            return fail("abi_c_signatures", "missing exact C ABI signatures in emitted C");
        }

        auto rFsPrint = noe::compileSource("print(42)\n");
        if (rFsPrint.diagnostics.hasErrors()) return fail("fs_print_compile", "unexpected errors");
        const auto fsPath = std::filesystem::temp_directory_path() / "noqeri_fs_print_check.c";
        if (!noe::PortableCBackend{}.emitSource(rFsPrint.nir, fsPath, rFsPrint.diagnostics, true))
            return fail("fs_print_emit", "freestanding emit failed");
        std::ifstream fsIfs(fsPath);
        std::string fsEmitted((std::istreambuf_iterator<char>(fsIfs)), std::istreambuf_iterator<char>());
        std::filesystem::remove(fsPath, ec);
        if (fsEmitted.find("if(!nq_abi_write)nq_trap();") == std::string::npos)
            return fail("fs_print_fail_closed", "freestanding nq_print must fail closed when nq_abi_write is NULL");

#if defined(__x86_64__) || defined(_M_X64)
        if (!checkNativeAndCEmit("cpuid_intrinsics", R"(
fn main(): int {
    unsafe {
        a := intrinsic("x86.cpuid_eax", 0, 0)
        b := intrinsic("x86.cpuid_ebx", 0, 0)
        c := intrinsic("x86.cpuid_ecx", 0, 0)
        d := intrinsic("x86.cpuid_edx", 0, 0)
        return (a ^ b ^ c ^ d) as int
    }
}
)", true)) return 1;
#endif
    }

    // 15. Tiled/packed/fused AI GEMM kernels (f32, f64, bf16, f16, transpose, bias+ReLU, batched)
    {
        const size_t M = 70, N = 75, K = 67;
        std::vector<float> A(M * K), B(K * N), C(M * N, 0.0f), bias(N);
        for (size_t i = 0; i < M * K; ++i) A[i] = static_cast<float>((i % 13) - 6) * 0.25f;
        for (size_t i = 0; i < K * N; ++i) B[i] = static_cast<float>((i % 11) - 5) * 0.25f;
        for (size_t j = 0; j < N; ++j) bias[j] = static_cast<float>(j % 5) - 1.5f;
        if (nq_compute_gemm_f32(M, N, K, 1.0f, A.data(), K, 0, B.data(), N, 0, 0.0f, C.data(), N, bias.data(), NQ_ACT_RELU) != 0)
            return fail("gemm_f32", "nq_compute_gemm_f32 failed");
        for (size_t i = 0; i < M; ++i) {
            for (size_t j = 0; j < N; ++j) {
                float ref = bias[j];
                for (size_t k = 0; k < K; ++k) ref += A[i * K + k] * B[k * N + j];
                if (ref < 0.0f) ref = 0.0f;
                if (std::fabs(C[i * N + j] - ref) > 1e-3f)
                    return fail("gemm_f32_diff", "mismatch at (" + std::to_string(i) + "," + std::to_string(j) + ")");
            }
        }

        // f64 with transB = 1
        std::vector<double> Ad(M * K), Bd(N * K), Cd(M * N, 0.0);
        for (size_t i = 0; i < M * K; ++i) Ad[i] = static_cast<double>((i % 7) - 3) * 0.5;
        for (size_t i = 0; i < N * K; ++i) Bd[i] = static_cast<double>((i % 9) - 4) * 0.5;
        if (nq_compute_gemm_f64(M, N, K, 1.0, Ad.data(), K, 0, Bd.data(), K, 1, 0.0, Cd.data(), N, nullptr, NQ_ACT_NONE) != 0)
            return fail("gemm_f64_transB", "nq_compute_gemm_f64 failed");
        for (size_t i = 0; i < M; ++i) {
            for (size_t j = 0; j < N; ++j) {
                double ref = 0.0;
                for (size_t k = 0; k < K; ++k) ref += Ad[i * K + k] * Bd[j * K + k];
                if (std::fabs(Cd[i * N + j] - ref) > 1e-9)
                    return fail("gemm_f64_diff", "f64 transB mismatch");
            }
        }

        // bf16 & f16 -> f32 accumulation
        auto f32_to_bf16 = [](float f) -> uint16_t {
            uint32_t u = 0; std::memcpy(&u, &f, 4); return static_cast<uint16_t>(u >> 16);
        };
        std::vector<uint16_t> Ab(4 * 4, f32_to_bf16(2.0f)), Bb(4 * 4, f32_to_bf16(3.0f));
        std::vector<float> Cb(16, 0.0f);
        if (nq_compute_gemm_bf16_f32(4, 4, 4, 1.0f, Ab.data(), 4, 0, Bb.data(), 4, 0, 0.0f, Cb.data(), 4, nullptr, NQ_ACT_NONE) != 0)
            return fail("gemm_bf16", "nq_compute_gemm_bf16_f32 failed");
        if (std::fabs(Cb[0] - 24.0f) > 1e-3f) return fail("gemm_bf16_val", "expected 24.0");

        std::vector<uint16_t> Ah(16, 0x3C00u), Bh(16, 0x4000u); // 1.0 * 2.0 in IEEE f16
        std::fill(Cb.begin(), Cb.end(), 0.0f);
        if (nq_compute_gemm_f16_f32(4, 4, 4, 1.0f, Ah.data(), 4, 0, Bh.data(), 4, 0, 0.0f, Cb.data(), 4, nullptr, NQ_ACT_NONE) != 0)
            return fail("gemm_f16", "nq_compute_gemm_f16_f32 failed");
        if (std::fabs(Cb[0] - 8.0f) > 1e-3f) return fail("gemm_f16_val", "expected 8.0");

        // GEMM backward with ReLU: Z = A * B + bias, Y = ReLU(Z), verify dA, dB, dbias
        std::vector<float> Z(M * N, 0.0f), dY(M * N, 1.0f), dA(M * K, 0.0f), dB(K * N, 0.0f), dbias(N, 0.0f);
        if (nq_compute_gemm_f32(M, N, K, 1.0f, A.data(), K, 0, B.data(), N, 0, 0.0f, Z.data(), N, bias.data(), NQ_ACT_NONE) != 0)
            return fail("gemm_bwd_fwd", "pre-activation forward failed");
        if (nq_compute_gemm_backward_f32(M, N, K, A.data(), K, B.data(), N, dY.data(), N, Z.data(), N, NQ_ACT_RELU, dA.data(), K, dB.data(), N, dbias.data()) != 0)
            return fail("gemm_bwd", "nq_compute_gemm_backward_f32 failed");
        for (size_t j = 0; j < N; ++j) {
            float ref_db = 0.0f;
            for (size_t i = 0; i < M; ++i) if (Z[i * N + j] > 0.0f) ref_db += dY[i * N + j];
            if (std::fabs(dbias[j] - ref_db) > 1e-3f) return fail("gemm_bwd_dbias", "dbias mismatch");
        }
        float ref_dA00 = 0.0f;
        for (size_t j = 0; j < N; ++j) ref_dA00 += ((Z[j] > 0.0f) ? dY[j] : 0.0f) * B[j];
        if (std::fabs(dA[0] - ref_dA00) > 1e-3f) return fail("gemm_bwd_dA", "dA[0] mismatch");
        float ref_dB00 = 0.0f;
        for (size_t i = 0; i < M; ++i) ref_dB00 += A[i * K] * ((Z[i * N] > 0.0f) ? dY[i * N] : 0.0f);
        if (std::fabs(dB[0] - ref_dB00) > 1e-3f) return fail("gemm_bwd_dB", "dB[0] mismatch");
    }

    // 16. Noqeri Web CoC project & DRY resource generator (noqeri new --web & noqeri gen resource)
    {
        namespace fs = std::filesystem;
        const fs::path webRoot = fs::temp_directory_path() / "noqeri_web_coc_test";
        std::error_code ec;
        fs::remove_all(webRoot, ec);
        noe::Diagnostics diag;
        noe::PackageManager pm;
        if (!pm.createWebProject(webRoot, "blog", diag) || diag.hasErrors())
            return fail("web_create_project", "createWebProject failed");
        if (!pm.generateWebArtifact(webRoot, "resource", "Post", {{"title", "str"}, {"body", "text"}}, diag) || diag.hasErrors())
            return fail("web_gen_resource", "generateWebArtifact failed");

        for (const char* expected : {
                 "project.nqon", "noqeri.lock", "config/stack.nqon",
                 "app/routes/index.noqeri", "app/views/home.noqeri", "migrations/0001_init.sql",
                 "app/models/post.noeql", "app/models/post.noqeri",
                 "app/routes/posts.noqeri", "app/views/posts.noqeri",
                 "migrations/0002_create_posts.sql", "tests/posts_test.noqeri"}) {
            if (!fs::is_regular_file(webRoot / expected))
                return fail("web_layout", std::string("missing scaffolded file: ") + expected);
        }

        for (const char* srcFile : {
                 "app/routes/index.noqeri", "app/models/post.noqeri",
                 "app/routes/posts.noqeri", "tests/routes_test.noqeri", "tests/posts_test.noqeri"}) {
            std::ifstream ifs(webRoot / srcFile);
            std::string code((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
            auto compiled = noe::compileSource(code);
            if (compiled.diagnostics.hasErrors()) {
                compiled.diagnostics.print(srcFile);
                fs::remove_all(webRoot, ec);
                return fail("web_compile_generated", std::string("generated file failed to compile: ") + srcFile);
            }
        }
        fs::remove_all(webRoot, ec);
    }

    std::cout << "grammar_1_5_test: all assertions passed\n";
    return 0;
}
