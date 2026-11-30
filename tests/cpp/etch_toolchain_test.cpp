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

    NirProgram cuda;
    Diagnostics cudaDiagnostics;
    assert(!EtchSpecializer{}.specialize(cuda,Isa::CUDA,nullptr,cudaDiagnostics));
    assert(cudaDiagnostics.hasErrors());
    std::cout << "Etch static ISA specialization passed\n";
}
