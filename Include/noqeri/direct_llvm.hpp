#pragma once
#include "nir.hpp"
#include <algorithm>
#include <map>
#include <sstream>
#include <string>

namespace noe::detail {
// A deliberately closed scalar subset of NIR. Unsupported operations fail
// before a file is emitted. LLVM promotes these private slots to SSA at -O1+.
class DirectLlvm {
public:
    bool emit(const NirProgram& program, std::string& ir, std::string& error) {
        ir.clear();error.clear();symbols_.clear();out_.str("");out_.clear();
        for(std::size_t n=0;n<program.functions.size();++n) {
            const auto& fn=program.functions[n];
            if(!symbols_.emplace(fn.name,Symbol{"@nq_fn_"+std::to_string(n),&fn}).second)
                return fail(error,"duplicate function: "+fn.name);
        }
        metadataRegs_=program.entry.nextReg;
        for(const auto& fn:program.functions)metadataRegs_=std::max(metadataRegs_,static_cast<std::size_t>(fn.nextReg));
        metadataEligible_.assign(metadataRegs_,false);
        for(Reg r=0;r<program.entry.nextReg;++r)
            if(r<program.entry.registerTypes.size()&&scalar(program.entry.registerTypes[r].kind))metadataEligible_[r]=true;
        for(const auto& fn:program.functions)
            for(Reg r=0;r<fn.nextReg;++r)
                if(r<fn.registerTypes.size()&&scalar(fn.registerTypes[r].kind))metadataEligible_[r]=true;
        if(!program.entry.params.empty())return fail(error,"entry must not take scalar arguments");
        for(const auto& fn:program.functions)
            if(!function(fn,symbols_.at(fn.name).name,error,false))return false;
        if(!function(program.entry,"@nq_entry",error,true))return false;
        out_<<"declare void @llvm.trap()\n"
            <<"define i64 @noqeri_entry(ptr %abi) {\nentry:\n  %r = call i64 @nq_entry()\n  ret i64 %r\n}\n"
            <<"define i32 @main() {\nentry:\n  %r = call i64 @noqeri_entry(ptr null)\n  %x = trunc i64 %r to i32\n  ret i32 %x\n}\n";
        if(metadataRegs_){
            out_<<"!91 = distinct !{!\"noqeri.leash.register-domain\"}\n";
            for(std::size_t r=0;r<metadataRegs_;++r)
                out_<<"!"<<(100+r*2)<<" = distinct !{!91, !\"register-"<<r<<"\"}\n";
        }
        ir=out_.str();return true;
    }
private:
    struct Symbol {std::string name;const NirFunction* fn;};
    static bool scalar(TypeKind k) {
        return k==TypeKind::Int||k==TypeKind::I64||k==TypeKind::U64||k==TypeKind::Isize||k==TypeKind::Usize||k==TypeKind::Bool;
    }
    static bool unsignedType(TypeKind k){return k==TypeKind::U64||k==TypeKind::Usize;}
    static bool fail(std::string& e,const std::string& reason){e=reason;return false;}
    std::string temp(){return "%t"+std::to_string(next_++);}
    static std::string slot(Reg r){return "%r"+std::to_string(r);}
    static std::string label(std::size_t pc){return "%p"+std::to_string(pc);}
    std::string metadata(Reg r) const {
        // Alias scopes are deliberately limited to independent scalar
        // register slots allocated by this closed emitter. Pointer/slice
        // views, overlapping offsets, loop-carried storage and foreign calls
        // never receive this metadata; those paths must remain MayAlias.
        if(r>=metadataRegs_||r>=metadataEligible_.size()||!metadataEligible_[r])return {};
        std::ostringstream noalias;
        bool first=true;
        for(std::size_t other=0;other<metadataRegs_;++other)if(other!=r&&metadataEligible_[other]){
            if(!first)noalias<<", ";
            noalias<<"!"<<(100+other*2);first=false;
        }
        return " !alias.scope !{"+std::string("!")+std::to_string(100+r*2)+"} !noalias !{"+noalias.str()+"}";
    }
    std::string read(Reg r) {
        auto valid=temp();out_<<"  "<<valid<<" = load i1, ptr "<<slot(r)<<"_ok\n";
        guard(valid);
        auto t=temp();out_<<"  "<<t<<" = load i64, ptr "<<slot(r)<<metadata(r)<<"\n";return t;
    }
    void guard(const std::string& cond){
        const auto n=next_++;out_<<"  br i1 "<<cond<<", label %ok"<<n<<", label %trap\nok"<<n<<":\n";
    }
    std::string truth(const std::string& a){auto t=temp();out_<<"  "<<t<<" = icmp ne i64 "<<a<<", 0\n";return t;}
    std::string boolean(const std::string& a){auto t=temp();out_<<"  "<<t<<" = zext i1 "<<a<<" to i64\n";return t;}
    void store(Reg r,const std::string& value){out_<<"  store i64 "<<value<<", ptr "<<slot(r)<<metadata(r)<<"\n  store i1 true, ptr "<<slot(r)<<"_ok\n";}
    bool function(const NirFunction& fn,const std::string& symbol,std::string& error,bool entry) {
        auto bad=[&](const std::string& what){return fail(error,fn.name+": "+what);};
        if(fn.isExtern||!fn.genericParams.empty()||!fn.partitions.empty()||fn.nextReg>1000000||fn.code.size()>1000000)
            return bad("external, unspecialized, distributed or oversized function");
        if(fn.params.size()!=fn.paramTypes.size()||fn.registerTypes.size()<fn.nextReg)return bad("missing type metadata");
        if(!entry&&!scalar(fn.resultType.kind)&&fn.resultType.kind!=TypeKind::Void)return bad("non-scalar return type");
        for(const auto& t:fn.paramTypes)if(!scalar(t.kind))return bad("non-scalar parameter");
        std::map<std::string,std::size_t> vars;
        for(const auto& p:fn.params)if(!vars.emplace(p,vars.size()).second)return bad("duplicate parameter");
        for(const auto& i:fn.code)if(i.op==NirOp::Load||i.op==NirOp::Store)vars.emplace(i.text,vars.size());
        next_=0;
        out_<<"define internal i64 "<<symbol<<"(";
        for(std::size_t n=0;n<fn.params.size();++n)out_<<(n?", ":"")<<"i64 %a"<<n;
        out_<<") {\nentry:\n";
        for(Reg r=0;r<fn.nextReg;++r)out_<<"  "<<slot(r)<<" = alloca i64\n  "<<slot(r)<<"_ok = alloca i1\n  store i1 false, ptr "<<slot(r)<<"_ok\n";
        for(const auto& v:vars)out_<<"  %v"<<v.second<<" = alloca i64\n  %v"<<v.second<<"_ok = alloca i1\n  store i1 false, ptr %v"<<v.second<<"_ok\n";
        for(std::size_t n=0;n<fn.params.size();++n){const auto v=vars.at(fn.params[n]);out_<<"  store i64 %a"<<n<<", ptr %v"<<v<<"\n  store i1 true, ptr %v"<<v<<"_ok\n";}
        out_<<"  br label %p0\ntrap:\n  call void @llvm.trap()\n  unreachable\n";
        for(std::size_t pc=0;pc<fn.code.size();++pc){
            const auto& i=fn.code[pc];const auto kind=i.type.kind;
            if(i.dest&&*i.dest>=fn.nextReg)return bad("invalid destination");
            for(auto r:i.args)if(r>=fn.nextReg||!scalar(fn.registerTypes[r].kind))return bad("invalid or non-scalar operand");
            auto shape=[&](std::size_t n,bool dest){return i.args.size()==n&&i.dest.has_value()==dest;};
            auto result=[&](std::size_t n){return shape(n,true)&&scalar(kind);};
            out_<<"p"<<pc<<":\n";
            switch(i.op){
                case NirOp::Const:{
                    if(!shape(0,true))return bad("constant shape");
                    if(auto v=std::get_if<std::int64_t>(&i.literal);v&&scalar(kind))store(*i.dest,std::to_string(*v));
                    else if(auto v=std::get_if<bool>(&i.literal);v&&kind==TypeKind::Bool)store(*i.dest,*v?"1":"0");
                    else return bad("non-scalar constant");
                    break;
                }
                case NirOp::Load:{
                    if(!result(0))return bad("load shape/type");
                    auto v="%v"+std::to_string(vars.at(i.text));auto ok=temp();out_<<"  "<<ok<<" = load i1, ptr "<<v<<"_ok\n";guard(ok);
                    auto t=temp();out_<<"  "<<t<<" = load i64, ptr "<<v<<"\n";store(*i.dest,t);break;
                }
                case NirOp::Store:{
                    if(!shape(1,false))return bad("store shape");
                    auto a=read(i.args[0]);auto v="%v"+std::to_string(vars.at(i.text));out_<<"  store i64 "<<a<<", ptr "<<v<<"\n  store i1 true, ptr "<<v<<"_ok\n";break;
                }
                case NirOp::Cast:{
                    if(!result(1)||kind==TypeKind::Bool)return bad("unsupported scalar cast");
                    store(*i.dest,read(i.args[0]));break;
                }
                case NirOp::Unary:{
                    if(!result(1))return bad("unary shape/type");
                    auto a=read(i.args[0]);auto t=temp();
                    if(i.text=="-")out_<<"  "<<t<<" = sub i64 0, "<<a<<"\n";
                    else if(i.text=="!"){out_<<"  "<<t<<" = icmp eq i64 "<<a<<", 0\n";t=boolean(t);}
                    else return bad("unsupported unary operator");
                    store(*i.dest,t);break;
                }
                case NirOp::Binary:{
                    if(!result(2))return bad("binary shape/type");
                    const auto a=read(i.args[0]),b=read(i.args[1]);auto t=temp();
                    const auto& op=i.text;
                    if(op=="+"||op=="-"||op=="*")out_<<"  "<<t<<" = "<<(op=="+"?"add":op=="-"?"sub":"mul")<<" i64 "<<a<<", "<<b<<"\n";
                    else if(op=="=="||op=="!="||op=="<"||op=="<="||op==">"||op==">="){
                        const auto prefix=unsignedType(fn.registerTypes[i.args[0]].kind)?"u":"s";
                        const std::string pred=op=="=="?"eq":op=="!="?"ne":std::string(prefix)+(op=="<"?"lt":op=="<="?"le":op==">"?"gt":"ge");
                        out_<<"  "<<t<<" = icmp "<<pred<<" i64 "<<a<<", "<<b<<"\n";t=boolean(t);
                    }else return bad("unsupported binary operator "+op);
                    store(*i.dest,t);break;
                }
                case NirOp::Call:{
                    const auto it=symbols_.find(i.text);
                    if(it==symbols_.end()||!i.dest||i.args.size()!=it->second.fn->params.size()||(!scalar(kind)&&kind!=TypeKind::Void))return bad("unsupported call "+i.text);
                    std::vector<std::string> args;for(auto r:i.args)args.push_back(read(r));
                    auto t=temp();out_<<"  "<<t<<" = call i64 "<<it->second.name<<"(";
                    for(std::size_t n=0;n<args.size();++n)out_<<(n?", ":"")<<"i64 "<<args[n];
                    out_<<")\n";store(*i.dest,t);break;
                }
                case NirOp::Jump:
                    if(!shape(0,false)||i.target>fn.code.size())return bad("invalid jump");
                    out_<<"  br label "<<label(i.target)<<"\n";continue;
                case NirOp::JumpIfFalse:{
                    if(!shape(1,false)||i.target>fn.code.size())return bad("invalid conditional jump");
                    auto t=truth(read(i.args[0]));out_<<"  br i1 "<<t<<", label "<<label(pc+1)<<", label "<<label(i.target)<<"\n";continue;
                }
                case NirOp::Return:{
                    if(i.dest||i.args.size()>1)return bad("invalid return");
                    auto a=i.args.empty()?std::string("0"):read(i.args[0]);out_<<"  ret i64 "<<a<<"\n";continue;
                }
                case NirOp::Nop:break;
                default:return bad("operation outside direct LLVM scalar subset");
            }
            out_<<"  br label "<<label(pc+1)<<"\n";
        }
        out_<<"p"<<fn.code.size()<<":\n  ret i64 0\n}\n";return true;
    }
    std::map<std::string,Symbol> symbols_;std::ostringstream out_;std::size_t next_=0;std::size_t metadataRegs_=0;std::vector<bool> metadataEligible_;
};
} // namespace noe::detail
