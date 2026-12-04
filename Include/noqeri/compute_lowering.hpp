#pragma once
#include "nir.hpp"
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace noe::compute {
// Explicitly lift a pure, straight-line scalar float function to an
// elementwise tensor kernel. No ordinary function is silently offloaded.
// FP32 is an explicit alternate numerical mode; Noqeri float defaults to F64.
inline bool lowerElementwise(const NirFunction& fn,const std::vector<std::size_t>& shape,
                             Precision precision,ComputeKernel& output,std::string& error){
    error.clear();
    auto reject=[&](const char* why){error=why;return false;};
    std::size_t elements=0;
    if(!elementCount(shape,elements))return reject("invalid elementwise tensor shape");
    if(precision!=Precision::F64&&precision!=Precision::F32)return reject("source lowering supports f64 or explicit f32");
    if(fn.isExtern||!fn.genericParams.empty()||!fn.partitions.empty()||fn.resultType.kind!=TypeKind::Float||
       fn.params.size()!=fn.paramTypes.size())return reject("expected a defined, monomorphic float function");
    ComputeKernel k;k.name=fn.name;k.workgroupSize=64;
    std::unordered_map<std::string,std::uint32_t> locals;
    std::unordered_map<Reg,std::uint32_t> regs;
    std::uint32_t next=1;
    auto allocate=[&](){return next==std::numeric_limits<std::uint32_t>::max()?0u:next++;};
    for(std::size_t i=0;i<fn.params.size();++i){
        if(fn.paramTypes[i].kind!=TypeKind::Float)return reject("all elementwise parameters must be float");
        const auto id=allocate();
        if(!id||!locals.emplace(fn.params[i],id).second)return reject("invalid elementwise parameter identity");
        k.values.push_back({id,precision,shape});
    }
    bool returned=false;
    for(const auto& in:fn.code){
        if(in.op==NirOp::Nop)continue;
        if(returned)return reject("elementwise lowering requires one terminal return");
        if(in.isVolatile)return reject("volatile effects cannot be lifted");
        auto operand=[&](std::size_t at)->std::uint32_t{
            if(at>=in.args.size())return 0;
            const auto it=regs.find(in.args[at]);return it==regs.end()?0:it->second;
        };
        auto bind=[&](std::uint32_t id){
            return in.dest&&id&&regs.emplace(*in.dest,id).second;
        };
        auto floatDest=[&](){
            return in.dest&&(in.type.kind==TypeKind::Float||
                   (*in.dest<fn.registerTypes.size()&&fn.registerTypes[*in.dest].kind==TypeKind::Float));
        };
        if(in.op==NirOp::Load){
            const auto it=locals.find(in.text);
            if(it==locals.end()||!floatDest()||!in.args.empty()||!bind(it->second))
                return reject("elementwise load is not a known local float");
        }else if(in.op==NirOp::Store){
            if(in.args.size()!=1||!operand(0)||in.dest||
               (!locals.count(in.text)&&in.text.rfind("__nq_binding_",0)!=0))
                return reject("elementwise store must target a function-local binding");
            locals[in.text]=operand(0);
        }else if(in.op==NirOp::Const){
            const auto value=std::get_if<double>(&in.literal);
            const auto id=allocate();
            if(!value||!floatDest()||!in.args.empty()||!bind(id))return reject("expected a float constant");
            k.instructions.push_back({ComputeOp::Constant,id,{},precision,shape,*value});
        }else if(in.op==NirOp::Binary){
            const auto id=allocate();
            if(!floatDest()||in.args.size()!=2||!operand(0)||!operand(1)||!bind(id)||
               (in.text!="+"&&in.text!="*"))return reject("elementwise lowering supports float addition and multiplication");
            k.instructions.push_back({in.text=="+"?ComputeOp::Add:ComputeOp::Multiply,id,{operand(0),operand(1)},precision,shape});
        }else if(in.op==NirOp::Return){
            const auto id=allocate();
            if(in.args.size()!=1||!operand(0)||!id)return reject("elementwise return requires a defined float value");
            // Materialize a distinct final output, including parameter returns.
            k.instructions.push_back({ComputeOp::Convert,id,{operand(0)},precision,shape});
            returned=true;
        }else return reject("control flow, calls, memory and other effects are not supported by elementwise lowering");
    }
    if(!returned)return reject("elementwise function has no return");
    if(!Validator{}.validate(k,error))return false;
    output=std::move(k);return true;
}
}
