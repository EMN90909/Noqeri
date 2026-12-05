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
    // A checkpoint from another/older scope must not clear live allocations.
    arena.releaseTo(9);
    assert(arena.liveBytes()==8);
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

    NirProgram escaped;
    escaped.entry.name="entry";
    escaped.entry.nextReg=2;
    escaped.entry.registerTypes.assign(2,type(TypeKind::Pointer));
    escaped.entry.code.push_back(allocation);
    NirInstruction bind;
    bind.op=NirOp::Store;
    bind.text="local";
    bind.args={0};
    escaped.entry.code.push_back(bind);
    NirInstruction reload;
    reload.op=NirOp::Load;
    reload.dest=1;
    reload.text="local";
    escaped.entry.code.push_back(reload);
    NirInstruction call;
    call.op=NirOp::Call;
    call.args={1};
    call.text="sink";
    escaped.entry.code.push_back(call);
    Diagnostics escapedDiagnostics;
    assert(!LeashVerifier{}.validate(escaped,escapedDiagnostics));
    assert(escapedDiagnostics.hasErrors());

    NirProgram reloadedEscape;
    reloadedEscape.entry.name="entry";
    reloadedEscape.entry.nextReg=2;
    reloadedEscape.entry.registerTypes.assign(2,type(TypeKind::Pointer));
    reloadedEscape.entry.code.push_back(allocation);
    reloadedEscape.entry.code.push_back(bind);
    reloadedEscape.entry.code.push_back(reload);
    NirInstruction returned;
    returned.op=NirOp::Return;
    returned.args={1};
    reloadedEscape.entry.code.push_back(returned);
    Diagnostics reloadedDiagnostics;
    assert(!LeashVerifier{}.validate(reloadedEscape,reloadedDiagnostics));
    assert(reloadedDiagnostics.hasErrors());

    // Negative: zero-sized StackAlloc must fail (NQR-L5401)
    NirProgram zeroAlloc;
    zeroAlloc.entry.name="entry";
    zeroAlloc.entry.nextReg=1;
    zeroAlloc.entry.registerTypes.assign(1,type(TypeKind::Pointer));
    NirInstruction zero;
    zero.op=NirOp::StackAlloc;
    zero.dest=0;
    zero.width=0;
    zeroAlloc.entry.code.push_back(zero);
    Diagnostics zeroDiag;
    assert(!LeashVerifier{}.validate(zeroAlloc,zeroDiag));
    assert(zeroDiag.hasErrors());

    // Negative: PtrOffset derived from StackAlloc escaping via Return must fail (NQR-L5402)
    NirProgram offsetEscape;
    offsetEscape.entry.name="entry";
    offsetEscape.entry.resultType=type(TypeKind::Pointer);
    offsetEscape.entry.nextReg=2;
    offsetEscape.entry.registerTypes.assign(2,type(TypeKind::Pointer));
    offsetEscape.entry.code.push_back(allocation);
    NirInstruction ptrOffset;
    ptrOffset.op=NirOp::PtrOffset;
    ptrOffset.dest=1;
    ptrOffset.args={0};
    ptrOffset.target=4;
    ptrOffset.width=4;
    offsetEscape.entry.code.push_back(ptrOffset);
    offsetEscape.entry.code.push_back(returned);
    Diagnostics offsetDiag;
    assert(!LeashVerifier{}.validate(offsetEscape,offsetDiag));
    assert(offsetDiag.hasErrors());

    // Positive: returning an owned by-value Record backed by StackAlloc is valid (fb4f866)
    NirProgram recordReturn;
    recordReturn.entry.name="entry";
    recordReturn.entry.resultType=type(TypeKind::Record);
    recordReturn.entry.nextReg=1;
    recordReturn.entry.registerTypes.assign(1,type(TypeKind::Pointer));
    recordReturn.entry.code.push_back(allocation);
    NirInstruction retRec;
    retRec.op=NirOp::Return;
    retRec.args={0};
    recordReturn.entry.code.push_back(retRec);
    Diagnostics recDiag;
    assert(LeashVerifier{}.validate(recordReturn,recDiag));
    assert(!recDiag.hasErrors());

    std::cout << "Leash scope and ownership verification passed\n";
}
