#pragma once
#include "nir.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>
#include <string>

namespace noe::detail {
// A deliberately closed scalar subset of NIR. Unsupported operations fail
// before a file is emitted. LLVM promotes these private slots to SSA at -O1+.
class DirectLlvm {
public:
    bool emit(const NirProgram& program, std::string& ir, std::string& error) {
        ir.clear();error.clear();symbols_.clear();externs_.clear();out_.str("");out_.clear();
        for(std::size_t n=0;n<program.functions.size();++n) {
            const auto& fn=program.functions[n];
            if(!symbols_.emplace(fn.name,Symbol{"@nq_fn_"+std::to_string(n),&fn}).second)
                return fail(error,"duplicate function: "+fn.name);
        }
        metadataRegs_=program.entry.nextReg;
        for(const auto& fn:program.functions)metadataRegs_=std::max(metadataRegs_,static_cast<std::size_t>(fn.nextReg));
        metadataEligible_.assign(metadataRegs_,false);
        for(Reg r=0;r<program.entry.nextReg;++r)
            if(r<program.entry.registerTypes.size()&&metadataScalar(program.entry.registerTypes[r].kind))metadataEligible_[r]=true;
        for(const auto& fn:program.functions)
            for(Reg r=0;r<fn.nextReg;++r)
                if(r<fn.registerTypes.size()&&metadataScalar(fn.registerTypes[r].kind))metadataEligible_[r]=true;
        metadataCache_.assign(metadataRegs_, std::string{});
        if(metadataRegs_){
            std::vector<std::size_t> eligible;
            eligible.reserve(metadataRegs_);
            for(std::size_t r=0;r<metadataRegs_;++r) if(metadataEligible_[r]) eligible.push_back(r);
            for(std::size_t r : eligible) {
                std::string m=", !alias.scope !"+std::to_string(10000+r*2);
                if(eligible.size()>1) m+=", !noalias !"+std::to_string(10001+r*2);
                metadataCache_[r]=std::move(m);
            }
        }
        if(!program.entry.params.empty())return fail(error,"entry must not take scalar arguments");
        for(const auto& fn:program.functions){
            if(fn.isExtern){externs_.emplace(fn.name,fn.params.size());continue;}
            if(!function(fn,symbols_.at(fn.name).name,error,false))return false;
        }
        if(!function(program.entry,"@nq_entry",error,true))return false;
        out_<<"declare void @llvm.trap()\n"
            <<"%struct.nq_abi = type { i32, i32, ptr, ptr }\n"
            <<"@nq_active_abi = internal global ptr null\n"
            <<"@.nq_fmt_i64 = private unnamed_addr constant [6 x i8] c\"%lld\\0A\\00\"\n"
            <<"@.nq_fmt_u64 = private unnamed_addr constant [6 x i8] c\"%llu\\0A\\00\"\n"
            <<"@.nq_fmt_f64 = private unnamed_addr constant [4 x i8] c\"%f\\0A\\00\"\n"
            <<"@.nq_fmt_str = private unnamed_addr constant [5 x i8] c\"%.*s\\00\"\n"
            <<"@.nq_str_true = private unnamed_addr constant [6 x i8] c\"true\\0A\\00\"\n"
            <<"@.nq_str_false = private unnamed_addr constant [7 x i8] c\"false\\0A\\00\"\n"
            <<"declare i32 @printf(ptr, ...)\n"
            <<"declare i32 @snprintf(ptr, i64, ptr, ...)\n"
            <<"declare i64 @strlen(ptr)\n"
            <<"declare i32 @strcmp(ptr, ptr)\n"
            <<"define internal i64 @nq_str_eq(i64 %a, i64 %b) {\nentry:\n  %same = icmp eq i64 %a, %b\n  br i1 %same, label %ret_true, label %check_null\ncheck_null:\n  %an = icmp eq i64 %a, 0\n  %bn = icmp eq i64 %b, 0\n  %any_null = or i1 %an, %bn\n  br i1 %any_null, label %ret_false, label %do_cmp\ndo_cmp:\n  %pa = inttoptr i64 %a to ptr\n  %pb = inttoptr i64 %b to ptr\n  %c = call i32 @strcmp(ptr %pa, ptr %pb)\n  %eq = icmp eq i32 %c, 0\n  %r = zext i1 %eq to i64\n  ret i64 %r\nret_true:\n  ret i64 1\nret_false:\n  ret i64 0\n}\n"
            <<"define internal void @nq_write_buf(ptr %buf, i64 %len) {\nentry:\n"
            <<"  %abi = load ptr, ptr @nq_active_abi\n  %has_abi = icmp ne ptr %abi, null\n  br i1 %has_abi, label %check_write, label %fallback\n"
            <<"check_write:\n  %wptr = getelementptr inbounds %struct.nq_abi, ptr %abi, i32 0, i32 3\n  %wfn = load ptr, ptr %wptr\n  %has_w = icmp ne ptr %wfn, null\n  br i1 %has_w, label %do_write, label %fallback\n"
            <<"do_write:\n  %cptr = getelementptr inbounds %struct.nq_abi, ptr %abi, i32 0, i32 2\n  %ctx = load ptr, ptr %cptr\n  %ign = call i32 %wfn(ptr %ctx, ptr %buf, i64 %len)\n  ret void\n"
            <<"fallback:\n  %len32 = trunc i64 %len to i32\n  %p = call i32 (ptr, ...) @printf(ptr @.nq_fmt_str, i32 %len32, ptr %buf)\n  ret void\n}\n"
            <<"define internal void @nq_print_i64(i64 %v) {\nentry:\n  %buf = alloca [64 x i8]\n  %n = call i32 (ptr, i64, ptr, ...) @snprintf(ptr %buf, i64 64, ptr @.nq_fmt_i64, i64 %v)\n  %n64 = sext i32 %n to i64\n  call void @nq_write_buf(ptr %buf, i64 %n64)\n  ret void\n}\n"
            <<"define internal void @nq_print_u64(i64 %v) {\nentry:\n  %buf = alloca [64 x i8]\n  %n = call i32 (ptr, i64, ptr, ...) @snprintf(ptr %buf, i64 64, ptr @.nq_fmt_u64, i64 %v)\n  %n64 = sext i32 %n to i64\n  call void @nq_write_buf(ptr %buf, i64 %n64)\n  ret void\n}\n"
            <<"define internal void @nq_print_f64(i64 %v) {\nentry:\n  %buf = alloca [64 x i8]\n  %d = bitcast i64 %v to double\n  %n = call i32 (ptr, i64, ptr, ...) @snprintf(ptr %buf, i64 64, ptr @.nq_fmt_f64, double %d)\n  %n64 = sext i32 %n to i64\n  call void @nq_write_buf(ptr %buf, i64 %n64)\n  ret void\n}\n"
            <<"define internal void @nq_print_bool(i64 %v) {\nentry:\n  %b = icmp ne i64 %v, 0\n  %p = select i1 %b, ptr @.nq_str_true, ptr @.nq_str_false\n  %len = select i1 %b, i64 5, i64 6\n  call void @nq_write_buf(ptr %p, i64 %len)\n  ret void\n}\n"
            <<"define internal void @nq_print_str(i64 %v) {\nentry:\n  %p = inttoptr i64 %v to ptr\n  %is_null = icmp eq ptr %p, null\n  br i1 %is_null, label %done, label %ok\nok:\n  %len = call i64 @strlen(ptr %p)\n  call void @nq_write_buf(ptr %p, i64 %len)\n  %nl = alloca i8\n  store i8 10, ptr %nl\n  call void @nq_write_buf(ptr %nl, i64 1)\n  br label %done\ndone:\n  ret void\n}\n"
            <<"define i64 @noqeri_entry(ptr %abi) {\nentry:\n  store ptr %abi, ptr @nq_active_abi\n  %r = call i64 @nq_entry()\n  ret i64 %r\n}\n";
        if(!std::getenv("NOQERI_EXTERNAL_MAIN"))
            out_<<"define i32 @main() {\nentry:\n  %r = call i64 @noqeri_entry(ptr null)\n  %x = trunc i64 %r to i32\n  ret i32 %x\n}\n";
        if(metadataRegs_){
            out_<<"!91 = distinct !{!91, !\"noqeri.leash.register-domain\"}\n";
            std::vector<std::size_t> eligible;
            eligible.reserve(metadataRegs_);
            for(std::size_t r=0;r<metadataRegs_;++r){
                out_<<"!"<<(100+r*2)<<" = distinct !{!"<<(100+r*2)<<", !91, !\"register-"<<r<<"\"}\n";
                if(metadataEligible_[r]) eligible.push_back(r);
            }
            for(std::size_t r : eligible){
                out_<<"!"<<(10000+r*2)<<" = !{!"<<(100+r*2)<<"}\n";
                if(eligible.size()>1){
                    out_<<"!"<<(10001+r*2)<<" = !{";
                    bool first=true;
                    for(std::size_t other : eligible)if(other!=r){
                        if(!first)out_<<", ";
                        out_<<"!"<<(100+other*2);first=false;
                    }
                    out_<<"}\n";
                }
            }
        }
        for(std::size_t si=0;si<strings_.size();++si){
            const auto& s=strings_[si];
            out_<<"@.nq_lit_"<<si<<" = private unnamed_addr constant ["<<(s.size()+1)<<" x i8] c\"";
            for(unsigned char ch:s){
                if(ch=='\\'||ch=='"'||ch<32||ch>=127){
                    char buf[8];std::snprintf(buf,sizeof(buf),"\\%02X",ch);out_<<buf;
                }else out_<<static_cast<char>(ch);
            }
            out_<<"\\00\"\n";
        }
        for(const auto& ext:externs_){
            out_<<"declare i64 @"<<ext.first<<"(";
            for(std::size_t n=0;n<ext.second;++n)out_<<(n?", ":"")<<"i64";
            out_<<")\n";
        }
        ir=out_.str();return true;
    }
private:
    struct Symbol {std::string name;const NirFunction* fn;};
    static bool isFloat(TypeKind k){return k==TypeKind::Float;}
    static bool scalar(TypeKind k) {
        return k==TypeKind::Int||k==TypeKind::I8||k==TypeKind::I16||k==TypeKind::I32||k==TypeKind::I64||
               k==TypeKind::U8||k==TypeKind::U16||k==TypeKind::U32||k==TypeKind::U64||
               k==TypeKind::Isize||k==TypeKind::Usize||k==TypeKind::Bool||
               k==TypeKind::Pointer||k==TypeKind::Null||k==TypeKind::Slice||
               k==TypeKind::String||k==TypeKind::Record||k==TypeKind::Array||isFloat(k);
    }
    static bool metadataScalar(TypeKind k){return scalar(k)&&k!=TypeKind::Pointer&&k!=TypeKind::Null&&k!=TypeKind::Slice&&k!=TypeKind::String&&k!=TypeKind::Record&&k!=TypeKind::Array;}
    static bool unsignedType(TypeKind k){return k==TypeKind::U8||k==TypeKind::U16||k==TypeKind::U32||k==TypeKind::U64||k==TypeKind::Usize;}
    static bool signedType(TypeKind k){return k==TypeKind::Int||k==TypeKind::I8||k==TypeKind::I16||k==TypeKind::I32||k==TypeKind::I64||k==TypeKind::Isize;}
    static bool fail(std::string& e,const std::string& reason){e=reason;return false;}
    std::string temp(){return "%t"+std::to_string(next_++);}
    static std::string slot(Reg r){return "%r"+std::to_string(r);}
    static std::string label(std::size_t pc){return "%p"+std::to_string(pc);}
    const std::string& metadata(Reg r) const {
        // Alias scopes are deliberately limited to independent scalar
        // register slots allocated by this closed emitter. Pointer/slice
        // views, overlapping offsets, loop-carried storage and foreign calls
        // never receive this metadata; those paths must remain MayAlias.
        static const std::string kEmpty;
        if(r>=metadataCache_.size())return kEmpty;
        return metadataCache_[r];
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
        std::map<std::string,TypeKind> varKinds;
        std::vector<TypeKind> regKinds(fn.nextReg);
        for(Reg r=0;r<fn.nextReg;++r)regKinds[r]=fn.registerTypes[r].kind;
        for(std::size_t n=0;n<fn.params.size();++n){
            if(!vars.emplace(fn.params[n],vars.size()).second)return bad("duplicate parameter");
            varKinds[fn.params[n]]=fn.paramTypes[n].kind;
        }
        for(const auto& i:fn.code)if(i.op==NirOp::Load||i.op==NirOp::Store||i.op==NirOp::AddressOf)vars.emplace(i.text,vars.size());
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
            if(i.dest&&kind!=TypeKind::Unknown)regKinds[*i.dest]=kind;
            for(auto r:i.args)if(r>=fn.nextReg||!scalar(fn.registerTypes[r].kind))return bad("invalid or non-scalar operand");
            auto shape=[&](std::size_t n,bool dest){return i.args.size()==n&&i.dest.has_value()==dest;};
            auto result=[&](std::size_t n){return shape(n,true)&&scalar(kind);};
            out_<<"p"<<pc<<":\n";
            const auto normalizeScalar=[&](TypeKind k,std::string val)->std::string{
                if(k==TypeKind::Bool)return boolean(truth(val));
                if(k==TypeKind::I8||k==TypeKind::I16||k==TypeKind::I32||k==TypeKind::U8||k==TypeKind::U16||k==TypeKind::U32){
                    const unsigned bits=(k==TypeKind::I8||k==TypeKind::U8)?8:(k==TypeKind::I16||k==TypeKind::U16)?16:32;
                    const bool isSig=(k==TypeKind::I8||k==TypeKind::I16||k==TypeKind::I32);
                    auto n=temp();out_<<"  "<<n<<" = trunc i64 "<<val<<" to i"<<bits<<"\n";
                    auto e=temp();out_<<"  "<<e<<" = "<<(isSig?"sext":"zext")<<" i"<<bits<<" "<<n<<" to i64\n";
                    return e;
                }
                return val;
            };
            switch(i.op){
                case NirOp::Const:{
                    if(!shape(0,true))return bad("constant shape");
                    if(auto v=std::get_if<std::int64_t>(&i.literal);v&&scalar(kind))store(*i.dest,normalizeScalar(kind,std::to_string(*v)));
                    else if(auto v=std::get_if<bool>(&i.literal);v&&kind==TypeKind::Bool)store(*i.dest,*v?"1":"0");
                    else if(auto v=std::get_if<double>(&i.literal);v&&isFloat(kind)){
                        std::uint64_t bits=0;std::memcpy(&bits,v,sizeof(bits));
                        store(*i.dest,std::to_string(static_cast<std::int64_t>(bits)));
                    }else if(auto v=std::get_if<std::string>(&i.literal)){
                        const std::size_t si=strings_.size();
                        strings_.push_back(*v);
                        auto addr=temp();out_<<"  "<<addr<<" = ptrtoint ptr @.nq_lit_"<<si<<" to i64\n";
                        store(*i.dest,addr);
                    }else if(kind==TypeKind::Null){
                        store(*i.dest,"0");
                    }else return bad("non-scalar constant");
                    break;
                }
                case NirOp::Load:{
                    if(!result(0))return bad("load shape/type");
                    if(auto it=varKinds.find(i.text);it!=varKinds.end()&&it->second!=TypeKind::Unknown)regKinds[*i.dest]=it->second;
                    auto v="%v"+std::to_string(vars.at(i.text));auto ok=temp();out_<<"  "<<ok<<" = load i1, ptr "<<v<<"_ok\n";guard(ok);
                    auto t=temp();out_<<"  "<<t<<" = load i64, ptr "<<v<<"\n";store(*i.dest,t);break;
                }
                case NirOp::Store:{
                    if(!shape(1,false))return bad("store shape");
                    if(regKinds[i.args[0]]!=TypeKind::Unknown)varKinds[i.text]=regKinds[i.args[0]];
                    auto a=read(i.args[0]);auto v="%v"+std::to_string(vars.at(i.text));out_<<"  store i64 "<<a<<", ptr "<<v<<"\n  store i1 true, ptr "<<v<<"_ok\n";break;
                }
                case NirOp::Cast:{
                    if(!result(1))return bad("unsupported scalar cast");
                    auto a=read(i.args[0]);
                    const auto srcKind=fn.registerTypes[i.args[0]].kind;
                    if(isFloat(kind)){
                        if(isFloat(srcKind)){store(*i.dest,a);}
                        else{
                            auto fp=temp();out_<<"  "<<fp<<" = "<<(unsignedType(srcKind)?"uitofp":"sitofp")<<" i64 "<<a<<" to double\n";
                            auto bits=temp();out_<<"  "<<bits<<" = bitcast double "<<fp<<" to i64\n";
                            store(*i.dest,bits);
                        }
                    }else if(isFloat(srcKind)){
                        auto fp=temp();out_<<"  "<<fp<<" = bitcast i64 "<<a<<" to double\n";
                        if(kind==TypeKind::Bool){auto cmp=temp();out_<<"  "<<cmp<<" = fcmp one double "<<fp<<", 0.0\n";store(*i.dest,boolean(cmp));}
                        else{
                            const char* lo="-9223372036854775809.0";
                            const char* hi="9223372036854775808.0";
                            if(kind==TypeKind::I8){lo="-129.0";hi="128.0";}
                            else if(kind==TypeKind::U8){lo="-1.0";hi="256.0";}
                            else if(kind==TypeKind::I16){lo="-32769.0";hi="32768.0";}
                            else if(kind==TypeKind::U16){lo="-1.0";hi="65536.0";}
                            else if(kind==TypeKind::I32){lo="-2147483649.0";hi="2147483648.0";}
                            else if(kind==TypeKind::U32){lo="-1.0";hi="4294967296.0";}
                            else if(kind==TypeKind::U64||kind==TypeKind::Usize){lo="-1.0";hi="18446744073709551616.0";}
                            auto okLo=temp();out_<<"  "<<okLo<<" = fcmp ogt double "<<fp<<", "<<lo<<"\n";
                            auto okHi=temp();out_<<"  "<<okHi<<" = fcmp olt double "<<fp<<", "<<hi<<"\n";
                            auto inRng=temp();out_<<"  "<<inRng<<" = and i1 "<<okLo<<", "<<okHi<<"\n";
                            guard(inRng);
                            auto iv=temp();out_<<"  "<<iv<<" = "<<(unsignedType(kind)?"fptoui":"fptosi")<<" double "<<fp<<" to i64\n";
                            if(kind==TypeKind::I8||kind==TypeKind::I16||kind==TypeKind::I32||kind==TypeKind::U8||kind==TypeKind::U16||kind==TypeKind::U32){
                                const unsigned bits=(kind==TypeKind::I8||kind==TypeKind::U8)?8:(kind==TypeKind::I16||kind==TypeKind::U16)?16:32;
                                const bool isSig=(kind==TypeKind::I8||kind==TypeKind::I16||kind==TypeKind::I32);
                                auto n=temp();out_<<"  "<<n<<" = trunc i64 "<<iv<<" to i"<<bits<<"\n";
                                auto e=temp();out_<<"  "<<e<<" = "<<(isSig?"sext":"zext")<<" i"<<bits<<" "<<n<<" to i64\n";
                                store(*i.dest,e);
                            }else store(*i.dest,iv);
                        }
                    }else if(kind==TypeKind::Bool){auto t=truth(a);store(*i.dest,boolean(t));}
                    else if(kind==TypeKind::I8||kind==TypeKind::I16||kind==TypeKind::I32||kind==TypeKind::U8||kind==TypeKind::U16||kind==TypeKind::U32){
                        const unsigned bits=(kind==TypeKind::I8||kind==TypeKind::U8)?8:(kind==TypeKind::I16||kind==TypeKind::U16)?16:32;
                        const bool isSig=(kind==TypeKind::I8||kind==TypeKind::I16||kind==TypeKind::I32);
                        auto n=temp();out_<<"  "<<n<<" = trunc i64 "<<a<<" to i"<<bits<<"\n";
                        auto e=temp();out_<<"  "<<e<<" = "<<(isSig?"sext":"zext")<<" i"<<bits<<" "<<n<<" to i64\n";
                        store(*i.dest,e);
                    }else store(*i.dest,a);
                    break;
                }
                case NirOp::Unary:{
                    if(!result(1))return bad("unary shape/type");
                    auto a=read(i.args[0]);auto t=temp();
                    if(i.text=="-"&&isFloat(kind)){
                        auto fp=temp();out_<<"  "<<fp<<" = bitcast i64 "<<a<<" to double\n";
                        auto neg=temp();out_<<"  "<<neg<<" = fneg double "<<fp<<"\n";
                        out_<<"  "<<t<<" = bitcast double "<<neg<<" to i64\n";
                    }else if(i.text=="-"){out_<<"  "<<t<<" = sub i64 0, "<<a<<"\n";t=normalizeScalar(kind,t);}
                    else if(i.text=="!"){out_<<"  "<<t<<" = icmp eq i64 "<<a<<", 0\n";t=boolean(t);}
                    else return bad("unsupported unary operator");
                    store(*i.dest,t);break;
                }
                case NirOp::Binary:{
                    if(!result(2))return bad("binary shape/type");
                    const auto a=read(i.args[0]),b=read(i.args[1]);auto t=temp();
                    const auto& op=i.text;
                    const auto lhsKind=regKinds[i.args[0]];
                    const auto rhsKind=regKinds[i.args[1]];
                    if(isFloat(lhsKind)){
                        auto fa=temp();out_<<"  "<<fa<<" = bitcast i64 "<<a<<" to double\n";
                        auto fb=temp();out_<<"  "<<fb<<" = bitcast i64 "<<b<<" to double\n";
                        if(op=="+"||op=="-"||op=="*"||op=="/"){
                            const char* fop=op=="+"?"fadd":op=="-"?"fsub":op=="*"?"fmul":"fdiv";
                            auto fr=temp();out_<<"  "<<fr<<" = "<<fop<<" double "<<fa<<", "<<fb<<"\n";
                            out_<<"  "<<t<<" = bitcast double "<<fr<<" to i64\n";
                        }else if(op=="=="||op=="!="||op=="<"||op=="<="||op==">"||op==">="){
                            const char* fpred=op=="=="?"oeq":op=="!="?"one":op=="<"?"olt":op=="<="?"ole":op==">"?"ogt":"oge";
                            out_<<"  "<<t<<" = fcmp "<<fpred<<" double "<<fa<<", "<<fb<<"\n";t=boolean(t);
                        }else return bad("unsupported float binary operator "+op);
                        store(*i.dest,t);break;
                    }
                    if((lhsKind==TypeKind::String||rhsKind==TypeKind::String)&&(op=="=="||op=="!=")){
                        auto eq=temp();out_<<"  "<<eq<<" = call i64 @nq_str_eq(i64 "<<a<<", i64 "<<b<<")\n";
                        if(op=="!="){out_<<"  "<<t<<" = xor i64 "<<eq<<", 1\n";}
                        else{t=eq;}
                        store(*i.dest,t);break;
                    }
                    const bool isUns=unsignedType(lhsKind)||unsignedType(rhsKind);
                    if(isUns&&op!="=="&&op!="!="&&op!="<"&&op!="<="&&op!=">"&&op!=">="&&!unsignedType(regKinds[*i.dest]))regKinds[*i.dest]=TypeKind::U64;
                    if(op=="+"||op=="-"||op=="*"){out_<<"  "<<t<<" = "<<(op=="+"?"add":op=="-"?"sub":"mul")<<" i64 "<<a<<", "<<b<<"\n";t=normalizeScalar(kind,t);}
                    else if(op=="/"||op=="%"){
                        auto nz=temp();out_<<"  "<<nz<<" = icmp ne i64 "<<b<<", 0\n";guard(nz);
                        const char* inst=(op=="/")?(isUns?"udiv":"sdiv"):(isUns?"urem":"srem");
                        out_<<"  "<<t<<" = "<<inst<<" i64 "<<a<<", "<<b<<"\n";
                        t=normalizeScalar(kind,t);
                    }else if(op=="&"||op=="|"||op=="^"||op=="<<"||op==">>"){
                        const char* inst=op=="&"?"and":op=="|"?"or":op=="^"?"xor":op=="<<"?"shl":(isUns?"lshr":"ashr");
                        out_<<"  "<<t<<" = "<<inst<<" i64 "<<a<<", "<<b<<"\n";
                        t=normalizeScalar(kind,t);
                    }else if(op=="=="||op=="!="||op=="<"||op=="<="||op==">"||op==">="){
                        const auto prefix=isUns?"u":"s";
                        const std::string pred=op=="=="?"eq":op=="!="?"ne":std::string(prefix)+(op=="<"?"lt":op=="<="?"le":op==">"?"gt":"ge");
                        out_<<"  "<<t<<" = icmp "<<pred<<" i64 "<<a<<", "<<b<<"\n";t=boolean(t);
                    }else return bad("unsupported binary operator "+op);
                    store(*i.dest,t);break;
                }
                case NirOp::Call:
                case NirOp::EffectCall:{
                    if(i.text=="print"){
                        if(i.args.size()!=1)return bad("unsupported print arity");
                        const auto argKind=fn.registerTypes[i.args[0]].kind;
                        const auto a=read(i.args[0]);
                        const char* pfn=argKind==TypeKind::String?"@nq_print_str":argKind==TypeKind::Bool?"@nq_print_bool":isFloat(argKind)?"@nq_print_f64":unsignedType(argKind)?"@nq_print_u64":"@nq_print_i64";
                        out_<<"  call void "<<pfn<<"(i64 "<<a<<")\n";
                        if(i.dest)store(*i.dest,"0");
                        break;
                    }
                    const auto it=symbols_.find(i.text);
                    if(it!=symbols_.end()&&!it->second.fn->isExtern){
                        if(!i.dest||i.args.size()!=it->second.fn->params.size()||(!scalar(kind)&&kind!=TypeKind::Void))return bad("unsupported call "+i.text);
                        std::vector<std::string> args;for(auto r:i.args)args.push_back(read(r));
                        if(i.op==NirOp::EffectCall)out_<<"  call void asm sideeffect \"\", \"~{memory}\"()\n";
                        auto t=temp();out_<<"  "<<t<<" = call i64 "<<it->second.name<<"(";
                        for(std::size_t n=0;n<args.size();++n)out_<<(n?", ":"")<<"i64 "<<args[n];
                        out_<<")\n";
                        if(i.op==NirOp::EffectCall)out_<<"  call void asm sideeffect \"\", \"~{memory}\"()\n";
                        store(*i.dest,t);break;
                    }
                    if(!scalar(kind)&&kind!=TypeKind::Void)return bad("unsupported call "+i.text);
                    externs_.emplace(i.text,i.args.size());
                    std::vector<std::string> args;for(auto r:i.args)args.push_back(read(r));
                    if(i.op==NirOp::EffectCall)out_<<"  call void asm sideeffect \"\", \"~{memory}\"()\n";
                    auto t=temp();out_<<"  "<<t<<" = call i64 @"<<i.text<<"(";
                    for(std::size_t n=0;n<args.size();++n)out_<<(n?", ":"")<<"i64 "<<args[n];
                    out_<<")\n";
                    if(i.op==NirOp::EffectCall)out_<<"  call void asm sideeffect \"\", \"~{memory}\"()\n";
                    if(i.dest){t=normalizeScalar(kind,t);store(*i.dest,t);}break;
                }
                case NirOp::StackAlloc:{
                    if(!i.dest||!i.args.empty()||i.width==0||kind!=TypeKind::Pointer)
                        return bad("stack allocation shape/type");
                    auto memory=temp();out_<<"  "<<memory<<" = alloca i8, i64 "<<i.width<<"\n";
                    auto address=temp();out_<<"  "<<address<<" = ptrtoint ptr "<<memory<<" to i64\n";
                    store(*i.dest,address);break;
                }
                case NirOp::AddressOf:{
                    if(!i.dest||!i.args.empty()||kind!=TypeKind::Pointer||!vars.count(i.text))
                        return bad("address-of shape/type");
                    auto address=temp();out_<<"  "<<address<<" = ptrtoint ptr %v"<<vars.at(i.text)<<" to i64\n";
                    store(*i.dest,address);break;
                }
                case NirOp::PtrOffset:{
                    if(!i.dest||(i.args.size()!=1&&i.args.size()!=2)||kind!=TypeKind::Pointer||i.width==0)
                        return bad("pointer offset shape/type");
                    const auto base=read(i.args[0]);std::string offset=std::to_string(i.target);
                    if(i.args.size()==2){
                        const auto index=read(i.args[1]);auto scaled=temp();
                        out_<<"  "<<scaled<<" = mul i64 "<<index<<", "<<i.width<<"\n";offset=scaled;
                    }
                    auto address=temp();out_<<"  "<<address<<" = add i64 "<<base<<", "<<offset<<"\n";
                    store(*i.dest,address);break;
                }
                case NirOp::LoadMemory:{
                    if(!i.dest||i.args.size()!=1||!scalar(kind)||(i.width!=1&&i.width!=2&&i.width!=4&&i.width!=8))
                        return bad("memory load shape/type");
                    const auto address=read(i.args[0]);auto pointer=temp();
                    out_<<"  "<<pointer<<" = inttoptr i64 "<<address<<" to ptr\n";
                    const auto bits=static_cast<unsigned>(i.width*8);auto value=temp();
                    out_<<"  "<<value<<" = load "<<(i.isVolatile?"volatile ":"")<<"i"<<bits<<", ptr "<<pointer<<"\n";
                    if(bits<64){auto extended=temp();out_<<"  "<<extended<<" = "<<(signedType(kind)?"sext":"zext")<<" i"<<bits<<" "<<value<<" to i64\n";value=extended;}
                    store(*i.dest,value);break;
                }
                case NirOp::StoreMemory:{
                    if(i.dest||i.args.size()!=2||(i.width!=1&&i.width!=2&&i.width!=4&&i.width!=8))
                        return bad("memory store shape/type");
                    const auto address=read(i.args[0]);auto value=read(i.args[1]);auto pointer=temp();
                    out_<<"  "<<pointer<<" = inttoptr i64 "<<address<<" to ptr\n";
                    const auto bits=static_cast<unsigned>(i.width*8);
                    if(bits<64){auto narrowed=temp();out_<<"  "<<narrowed<<" = trunc i64 "<<value<<" to i"<<bits<<"\n";value=narrowed;}
                    out_<<"  store "<<(i.isVolatile?"volatile ":"")<<"i"<<bits<<" "<<value<<", ptr "<<pointer<<"\n";break;
                }
                case NirOp::MakeSlice:{
                    if(!i.dest||i.args.size()!=2)return bad("make_slice shape");
                    const auto ptrVal=read(i.args[0]),lenVal=read(i.args[1]);
                    auto mem=temp();out_<<"  "<<mem<<" = alloca [2 x i64]\n";
                    auto p0=temp();out_<<"  "<<p0<<" = getelementptr [2 x i64], ptr "<<mem<<", i64 0, i64 0\n";
                    out_<<"  store i64 "<<ptrVal<<", ptr "<<p0<<"\n";
                    auto p1=temp();out_<<"  "<<p1<<" = getelementptr [2 x i64], ptr "<<mem<<", i64 0, i64 1\n";
                    out_<<"  store i64 "<<lenVal<<", ptr "<<p1<<"\n";
                    auto addr=temp();out_<<"  "<<addr<<" = ptrtoint ptr "<<mem<<" to i64\n";
                    store(*i.dest,addr);break;
                }
                case NirOp::SliceData:{
                    if(!i.dest||i.args.size()!=1)return bad("slice_data shape");
                    const auto s=read(i.args[0]);
                    auto p=temp();out_<<"  "<<p<<" = inttoptr i64 "<<s<<" to ptr\n";
                    auto v=temp();out_<<"  "<<v<<" = load i64, ptr "<<p<<"\n";
                    store(*i.dest,v);break;
                }
                case NirOp::SliceLen:{
                    if(!i.dest||i.args.size()!=1)return bad("slice_len shape");
                    const auto s=read(i.args[0]);
                    auto p=temp();out_<<"  "<<p<<" = inttoptr i64 "<<s<<" to ptr\n";
                    auto p1=temp();out_<<"  "<<p1<<" = getelementptr i64, ptr "<<p<<", i64 1\n";
                    auto v=temp();out_<<"  "<<v<<" = load i64, ptr "<<p1<<"\n";
                    store(*i.dest,v);break;
                }
                case NirOp::CheckNonNull:{
                    if(!shape(1,false))return bad("null check shape");
                    const auto ptrVal=read(i.args[0]);
                    auto valid=temp();out_<<"  "<<valid<<" = icmp ne i64 "<<ptrVal<<", 0\n";guard(valid);break;
                }
                case NirOp::CheckBounds:{
                    if(!shape(2,false))return bad("bounds check shape");
                    const auto index=read(i.args[0]),length=read(i.args[1]);
                    auto valid=temp();out_<<"  "<<valid<<" = icmp ult i64 "<<index<<", "<<length<<"\n";guard(valid);break;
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
                case NirOp::AtomicLoad:{
                    const auto width=i.width?i.width:8;
                    if(!i.dest||i.args.size()!=1||!scalar(kind)||(width!=1&&width!=2&&width!=4&&width!=8))
                        return bad("atomic load shape/type");
                    const auto address=read(i.args[0]);auto pointer=temp();
                    out_<<"  "<<pointer<<" = inttoptr i64 "<<address<<" to ptr\n";
                    const auto bits=static_cast<unsigned>(width*8);auto value=temp();
                    out_<<"  "<<value<<" = load atomic i"<<bits<<", ptr "<<pointer<<" seq_cst, align "<<width<<"\n";
                    if(bits<64){auto extended=temp();out_<<"  "<<extended<<" = "<<(signedType(kind)?"sext":"zext")<<" i"<<bits<<" "<<value<<" to i64\n";value=extended;}
                    store(*i.dest,value);break;
                }
                case NirOp::AtomicStore:{
                    const auto width=i.width?i.width:8;
                    if(i.dest||i.args.size()!=2||(width!=1&&width!=2&&width!=4&&width!=8))
                        return bad("atomic store shape/type");
                    const auto address=read(i.args[0]);auto value=read(i.args[1]);auto pointer=temp();
                    out_<<"  "<<pointer<<" = inttoptr i64 "<<address<<" to ptr\n";
                    const auto bits=static_cast<unsigned>(width*8);
                    if(bits<64){auto narrowed=temp();out_<<"  "<<narrowed<<" = trunc i64 "<<value<<" to i"<<bits<<"\n";value=narrowed;}
                    out_<<"  store atomic i"<<bits<<" "<<value<<", ptr "<<pointer<<" seq_cst, align "<<width<<"\n";break;
                }
                case NirOp::AtomicExchange:{
                    const auto width=i.width?i.width:8;
                    if(!i.dest||i.args.size()!=2||!scalar(kind)||(width!=1&&width!=2&&width!=4&&width!=8))
                        return bad("atomic exchange shape/type");
                    const auto address=read(i.args[0]);auto value=read(i.args[1]);auto pointer=temp();
                    out_<<"  "<<pointer<<" = inttoptr i64 "<<address<<" to ptr\n";
                    const auto bits=static_cast<unsigned>(width*8);
                    if(bits<64){auto narrowed=temp();out_<<"  "<<narrowed<<" = trunc i64 "<<value<<" to i"<<bits<<"\n";value=narrowed;}
                    auto prev=temp();
                    out_<<"  "<<prev<<" = atomicrmw xchg ptr "<<pointer<<", i"<<bits<<" "<<value<<" seq_cst, align "<<width<<"\n";
                    if(bits<64){auto extended=temp();out_<<"  "<<extended<<" = "<<(signedType(kind)?"sext":"zext")<<" i"<<bits<<" "<<prev<<" to i64\n";prev=extended;}
                    store(*i.dest,prev);break;
                }
                case NirOp::AtomicFence:{
                    if(!shape(0,false))return bad("atomic fence shape");
                    out_<<"  fence seq_cst\n";break;
                }
                case NirOp::Nop:break;
                default:return bad("operation outside direct LLVM scalar subset");
            }
            out_<<"  br label "<<label(pc+1)<<"\n";
        }
        out_<<"p"<<fn.code.size()<<":\n  ret i64 0\n}\n";return true;
    }
    std::map<std::string,Symbol> symbols_;std::map<std::string,std::size_t> externs_;std::vector<std::string> strings_;std::ostringstream out_;std::size_t next_=0;std::size_t metadataRegs_=0;std::vector<bool> metadataEligible_;std::vector<std::string> metadataCache_;
};
} // namespace noe::detail
