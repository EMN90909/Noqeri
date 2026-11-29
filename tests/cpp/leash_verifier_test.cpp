#include "toolchain.hpp"
#include <cassert>
#include <cstdint>
#include <iostream>

using namespace noe;

static Type type(TypeKind kind) { Type result; result.kind=kind; return result; }

int main() {
    LeashArena arena(64);
    arena.allocate(8);
    {
        auto outer=arena.scope();
        arena.allocate(16);
        {
            auto inner=arena.scope();
            arena.allocate(8);
            assert(arena.liveBytes()==32);
        }
        assert(arena.liveBytes()==24);
        arena.allocate(8);
        outer.close();
    }
    assert(arena.liveBytes()==8);
    assert(arena.releases()==2);
    arena.releaseScope();
    assert(arena.liveBytes()==0);

    NirProgram invalid;
    invalid.entry.name="entry";
    invalid.entry.nextReg=2;
    invalid.entry.registerTypes.assign(2,type(TypeKind::Pointer));
    NirInstruction allocation;
    allocation.op=NirOp::StackAlloc;
    allocation.dest=0;
    allocation.width=8;
    invalid.entry.code.push_back(allocation);
    NirInstruction offset;
    offset.op=NirOp::PtrOffset;
    offset.dest=1;
    offset.args={0};
    offset.target=0;
    invalid.entry.code.push_back(offset);
    NirInstruction ret;
    ret.op=NirOp::Return;
    ret.args={1};
    invalid.entry.code.push_back(ret);
    Diagnostics rejected;
    assert(!LeashVerifier{}.validate(invalid,rejected));
    assert(rejected.hasErrors());

    NirProgram valid;
    valid.entry.name="entry";
    valid.entry.nextReg=2;
    valid.entry.registerTypes.assign(2,type(TypeKind::Pointer));
    valid.entry.code.push_back(allocation);
    NirInstruction load;
    load.op=NirOp::LoadMemory;
    load.dest=1;
    load.args={0};
    load.width=8;
    load.type=type(TypeKind::Int);
    valid.entry.code.push_back(load);
    ret.args={1};
    valid.entry.code.push_back(ret);
    Diagnostics accepted;
    assert(LeashVerifier{}.validate(valid,accepted));
    assert(!accepted.hasErrors());

    std::cout << "Leash scope and ownership verification passed\n";
}
