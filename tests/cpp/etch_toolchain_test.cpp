#include "toolchain.hpp"
#include <cassert>
#include <iostream>

using namespace noe;

int main() {
    NirProgram program;
    program.entry.name="__entry";
    NirInstruction call;
    call.op=NirOp::Call;
    call.dest=0;
    call.text="dot__i64";
    program.entry.code.push_back(call);
    program.entry.nextReg=1;

    NirFunction kernel;
    kernel.name="dot__i64";
    kernel.nextReg=1;
    kernel.registerTypes.resize(1);
    program.functions.push_back(kernel);

    Diagnostics diagnostics;
    std::vector<EtchInstance> instances;
    assert(EtchSpecializer{}.specialize(program,Isa::AVX2,&instances,diagnostics));
    assert(!diagnostics.hasErrors());
    assert(program.functions.front().name=="dot__i64__etch_avx2");
    assert(program.functions.front().etchVariant=="avx2");
    assert(program.entry.code.front().text=="dot__i64__etch_avx2");
    assert(instances.size()==1);
    assert(instances.front().symbol=="dot__i64__etch_avx2");

    // Package/module composition may discover the same monomorphized kernel
    // twice. Identical bodies collapse to one private specialization.
    NirProgram duplicate;
    NirFunction first;first.name="kernel__i64";first.nextReg=1;first.registerTypes.resize(1);
    NirFunction second=first;
    duplicate.functions={first,second};
    Diagnostics duplicateDiagnostics;
    assert(EtchSpecializer{}.specialize(duplicate,Isa::Generic,nullptr,duplicateDiagnostics));
    assert(!duplicateDiagnostics.hasErrors()&&duplicate.functions.size()==1);

    // A same-named but different body is a package collision, not a safe
    // deduplication opportunity.
    NirProgram conflict;
    NirFunction left=first,right=first;
    NirInstruction marker;marker.op=NirOp::Const;marker.dest=0;marker.literal=std::int64_t{1};
    left.code.push_back(marker);marker.literal=std::int64_t{2};right.code.push_back(marker);
    conflict.functions={left,right};
    Diagnostics conflictDiagnostics;
    assert(!EtchSpecializer{}.specialize(conflict,Isa::Generic,nullptr,conflictDiagnostics));
    assert(conflictDiagnostics.hasErrors());

    assert(hostSupportsIsa(Isa::Generic));
    assert(parseIsa("sse2") == Isa::SSE2 && std::string(isaName(Isa::SSE2)) == "sse2");
    assert(parseIsa("sse4.2") == Isa::SSE42 && std::string(isaName(Isa::SSE42)) == "sse4.2");
    assert(parseIsa("avx2+fma") == Isa::AVX2 && std::string(isaName(Isa::AVX2)) == "avx2");
    assert(parseIsa("avx512") == Isa::AVX512 && std::string(isaName(Isa::AVX512)) == "avx512");
    assert(parseIsa("avx10") == Isa::AVX10 && std::string(isaName(Isa::AVX10)) == "avx10");
    assert(parseIsa("neon") == Isa::NEON && std::string(isaName(Isa::NEON)) == "neon");
    assert(parseIsa("sve") == Isa::SVE && std::string(isaName(Isa::SVE)) == "sve");
    assert(parseIsa("sve2") == Isa::SVE2 && std::string(isaName(Isa::SVE2)) == "sve2");
    assert(parseIsa("rvv") == Isa::RVV && std::string(isaName(Isa::RVV)) == "rvv");

    NirProgram cuda;
    Diagnostics cudaDiagnostics;
    assert(!EtchSpecializer{}.specialize(cuda,Isa::CUDA,nullptr,cudaDiagnostics));
    assert(cudaDiagnostics.hasErrors());
    std::cout << "Etch static ISA specialization passed\n";
}
