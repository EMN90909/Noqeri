#include "noqeri/toolchain.hpp"
#include <cassert>
#include <iostream>
#include <limits>
#include <stdexcept>
int main() {
    noe::LeashArena arena(32);
    arena.allocate(8);
    assert(arena.liveBytes()==8 && arena.allocations()==1);
    arena.releaseScope();
    assert(arena.liveBytes()==0 && arena.releases()==1);
    noe::LeashArena unlimited;
    unlimited.allocate(std::numeric_limits<std::size_t>::max());
    bool overflow=false;
    try { unlimited.allocate(1); } catch(const std::overflow_error&) { overflow=true; }
    if(!overflow)return 1;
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
    program.entry.code[0].dest=1;
    noe::Diagnostics malformed;
    if(noe::CheckedIrEvaluator{}.validate(program,malformed))return 1;
    auto alias=noe::compileSource("function bad(): int { let data: [int; 2] = [1, 2]; let view: []int = slice(data); if true { data[0] = 4; } return view[0]; }");
    if(!alias.diagnostics.hasErrors())return 1;
    auto allowed=noe::compileSource("function good(): int { let data: [int; 2] = [1, 2]; { let view: []int = slice(data); print(view[0]); } data[0] = 4; return data[0]; }");
    if(allowed.diagnostics.hasErrors())return 1;
    noe::CompileOptions safe; safe.allowUnsafe=false;
    auto raw=noe::compileSource("function read(p: *int): int { return p[0]; }",safe);
    if(!raw.diagnostics.hasErrors())return 1;
    auto scoped=noe::compileSource("function read(p: *int): int { unsafe { return p[0]; } }",safe);
    if(scoped.diagnostics.hasErrors())return 1;
    noe::NirProgram invalidMemory;
    invalidMemory.entry.nextReg=2;
    constant.dest=0;
    invalidMemory.entry.code.push_back(constant);
    noe::NirInstruction load;
    load.op=noe::NirOp::LoadMemory;load.dest=1;load.args={0};load.width=8;
    invalidMemory.entry.code.push_back(load);
    if(noe::Interpreter(nullptr,true).run(invalidMemory)!=1)return 1;
    noe::NirProgram validMemory;
    validMemory.entry.nextReg=3;
    noe::NirInstruction allocation;
    allocation.op=noe::NirOp::StackAlloc;allocation.dest=0;allocation.width=8;
    validMemory.entry.code.push_back(allocation);
    constant.dest=1;constant.literal=std::int64_t(42);
    validMemory.entry.code.push_back(constant);
    noe::NirInstruction store;
    store.op=noe::NirOp::StoreMemory;store.args={0,1};store.width=8;
    validMemory.entry.code.push_back(store);
    load.dest=2;
    validMemory.entry.code.push_back(load);
    if(noe::Interpreter(nullptr,true).run(validMemory)!=0)return 1;
    std::cout << "toolchain checks passed\n";
    return 0;
}
