#include "direct_llvm.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
using namespace noe;
static void expectAt(bool v,int line){if(!v){std::cerr<<"direct LLVM expectation failed at line "<<line<<'\n';std::abort();}}
#define expect(value) expectAt((value),__LINE__)
static Type type(TypeKind kind){Type t;t.kind=kind;return t;}
static NirInstruction ins(NirOp op,std::optional<Reg> dest={},std::vector<Reg> args={},std::string text={},TypeKind k=TypeKind::Unknown){NirInstruction i;i.op=op;i.dest=dest;i.args=std::move(args);i.text=std::move(text);i.type=type(k);return i;}
static NirInstruction constant(Reg r,std::int64_t v){auto i=ins(NirOp::Const,r,{},"",TypeKind::Int);i.literal=v;return i;}
int main(int argc,char** argv){
    expect(argc==2);
    NirProgram p;NirFunction f;f.name="twice";f.params={"n"};f.paramTypes={type(TypeKind::Int)};f.resultType=type(TypeKind::Int);f.nextReg=3;f.registerTypes.assign(3,type(TypeKind::Int));
    f.code={ins(NirOp::Load,0,{},"n",TypeKind::Int),constant(1,2),ins(NirOp::Binary,2,{0,1},"*",TypeKind::Int),ins(NirOp::Return,{},{2})};p.functions.push_back(f);
    auto& e=p.entry;e.name="entry";e.nextReg=5;e.registerTypes.assign(5,type(TypeKind::Int));e.registerTypes[3]=type(TypeKind::Bool);
    auto branch=ins(NirOp::JumpIfFalse,{},{3});branch.target=6;
    e.code={constant(0,21),ins(NirOp::Call,1,{0},"twice",TypeKind::Int),constant(2,42),ins(NirOp::Binary,3,{1,2},"==",TypeKind::Bool),branch,ins(NirOp::Return,{},{1}),constant(4,99),ins(NirOp::Return,{},{4})};
    detail::DirectLlvm emitter;std::string ir,error;expect(emitter.emit(p,ir,error));expect(ir.find("define i64 @noqeri_entry")!=std::string::npos);expect(ir.find("!alias.scope")!=std::string::npos);std::ofstream(argv[1])<<ir;
    p.entry.code[0].op=NirOp::Try;expect(!emitter.emit(p,ir,error)&&ir.empty()&&!error.empty());
    p.entry.code[0]=constant(0,21);p.entry.code[4].target=100;expect(!emitter.emit(p,ir,error));
    p.entry.code[4].target=6;p.entry.code[1].text="missing";expect(!emitter.emit(p,ir,error));
    NirProgram memory;memory.entry.name="memory";memory.entry.nextReg=5;
    memory.entry.registerTypes={type(TypeKind::Pointer),type(TypeKind::Int),type(TypeKind::Pointer),type(TypeKind::Int),type(TypeKind::Int)};
    auto allocation=ins(NirOp::StackAlloc,0,{},"",TypeKind::Pointer);allocation.width=16;
    auto offset=ins(NirOp::PtrOffset,2,{0,1},"",TypeKind::Pointer);offset.width=8;
    auto store=ins(NirOp::StoreMemory,{},{2,3});store.width=8;
    auto load=ins(NirOp::LoadMemory,4,{2},"",TypeKind::Int);load.width=8;
    memory.entry.code={allocation,constant(1,1),offset,constant(3,42),store,load,ins(NirOp::Return,{},{4})};
    expect(emitter.emit(memory,ir,error));
    expect(ir.find("alloca i8, i64 16")!=std::string::npos);
    expect(ir.find("inttoptr i64")!=std::string::npos);
    expect(ir.find("load i64, ptr")!=std::string::npos);
    // Pointer registers must remain MayAlias (no speculative !alias.scope on memory ops)
    const auto storeMemPos=ir.find("store i64 %t");
    expect(storeMemPos!=std::string::npos);
    const auto storeMemLineEnd=ir.find('\n',storeMemPos);
    expect(ir.substr(storeMemPos,storeMemLineEnd-storeMemPos).find("!alias.scope")==std::string::npos);
    std::cout<<"direct LLVM scalar emitter tests passed\n";
}
