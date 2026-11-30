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

    NirProgram cuda;
    Diagnostics cudaDiagnostics;
    assert(!EtchSpecializer{}.specialize(cuda,Isa::CUDA,nullptr,cudaDiagnostics));
    assert(cudaDiagnostics.hasErrors());
    std::cout << "Etch static ISA specialization passed\n";
}
