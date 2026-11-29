#include "noqeri/toolchain.hpp"
#include <cassert>
#include <iostream>
int main() {
    noe::LeashArena arena(32);
    arena.allocate(8);
    assert(arena.liveBytes()==8 && arena.allocations()==1);
    arena.releaseScope();
    assert(arena.liveBytes()==0 && arena.releases()==1);
    noe::NirProgram program;
    program.entry.nextReg=1;
    noe::NirInstruction constant;
    constant.op=noe::NirOp::Const;
    constant.dest=0;
    constant.literal=std::int64_t(1);
    program.entry.code.push_back(constant);
    noe::Diagnostics diagnostics;
    std::size_t count=0;
    assert(noe::CheckedIrEvaluator{}.validate(program,diagnostics,&count));
    assert(count==1);
    std::cout << "toolchain checks passed\n";
    return 0;
}
