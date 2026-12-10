// Browser embedding of the real Stage-0 frontend and checked NIR interpreter.
// No native host ABI, filesystem services, subprocesses, FFI or network services.
#include "noqeri/noqeri.hpp"
#include <chrono>
#include <cstring>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <unordered_set>
#include <emscripten/emscripten.h>

namespace {
constexpr size_t limit = 65536;
std::string output, answer;
bool truncated=false;
int write_output(void*,const char* data,size_t n){
    const size_t take=std::min(n,limit-output.size());
    output.append(data,take);
    if(take<n)truncated=true;
    return 0;
}
std::string quote(const std::string& text){
    std::string s="\"";
    const char* hex="0123456789abcdef";
    for(unsigned char c:text){
        if(c=='"'||c=='\\'){s+='\\';s+=char(c);}
        else if(c<32){s+="\\u00";s+=hex[c>>4];s+=hex[c&15];}
        else s+=char(c);
    }
    return s+"\"";
}
std::string value(const noe::NirValue& v){
    if(auto p=std::get_if<std::string>(&v))return *p;
    if(auto p=std::get_if<int64_t>(&v))return std::to_string(*p);
    if(auto p=std::get_if<double>(&v))return std::to_string(*p);
    if(auto p=std::get_if<bool>(&v))return *p?"true":"false";
    return "null";
}
const noqeri_abi browserAbi={NOQERI_ABI_VERSION,sizeof(noqeri_abi),nullptr,write_output,nullptr,nullptr,0,nullptr};
}
namespace noe {
// Deliberately link this narrow ABI in place of the desktop host implementation.
const noqeri_abi* defaultNoqeriAbi(){return &browserAbi;}
const noqeri_abi* defaultHostApi(){return &browserAbi;}
std::optional<NirValue> callNoqeriAbi(const noqeri_abi*,const std::string& name,const std::vector<NirValue>& args,std::string& error){
    if(name=="print"){
        for(size_t i=0;i<args.size();++i){
            if(i)write_output(nullptr," ",1);
            auto text=value(args[i]);write_output(nullptr,text.data(),text.size());
        }
        write_output(nullptr,"\n",1);return NirValue(std::monostate{});
    }
    if(name=="platform"&&args.empty())return NirValue(std::string("browser-wasm"));
    if(name=="textLength"&&args.size()==1&&std::holds_alternative<std::string>(args[0]))return NirValue(int64_t(std::get<std::string>(args[0]).size()));
    if(name=="clockMillis"&&args.empty())return NirValue(int64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()));
    error="Host service is not available in browser mode: "+name;return std::nullopt;
}
std::optional<NirValue> callAbiFunction(const noqeri_abi* abi,const std::string& name,const std::vector<NirValue>& args,std::string& error){return callNoqeriAbi(abi,name,args,error);}
}
extern "C" EMSCRIPTEN_KEEPALIVE const char* noqeri_browser_execute(const char* source,int run){
    output.clear();truncated=false;
    std::ostringstream errors;
    auto* previous=std::cerr.rdbuf(errors.rdbuf());
    struct Restore{std::streambuf* previous;~Restore(){std::cerr.rdbuf(previous);}} restore{previous};
    std::string diagnostics="[]",message;
    int code=0;
    try {
        if(!source||std::strlen(source)>limit)throw std::runtime_error("Source exceeds 64 KiB");
        std::string input(source);
        noe::Diagnostics lexical;
        auto tokens=noe::Lexer(input,lexical).lex();
        for(const auto& token:tokens){
            // No source-level imports, extern declarations or unsafe blocks.
            if(token.kind==noe::TokenKind::Import||token.kind==noe::TokenKind::Extern||token.kind==noe::TokenKind::Unsafe)
                lexical.error("NQR-BROWSER-001",token.span,"Imports, native FFI and unsafe blocks require native mode");
        }
        if(lexical.hasErrors()){diagnostics=lexical.toJson("<playground>");code=2;}
        else {
            noe::CompileOptions options;
            options.allowUnsafe=false;options.parallel=false;options.jobs=1;
            options.optimization=noe::OptimizationLevel::O0;
            auto compiled=noe::compileSource(input,options);
            if(compiled.diagnostics.hasErrors()){diagnostics=compiled.diagnostics.toJson("<playground>");code=2;}
            else if(run) {
                // Reject explicit host and extern calls even if they survive frontend lowering.
                auto verify=[](const noe::NirFunction& fn){
                    if(fn.isExtern||!fn.partitions.empty())throw std::runtime_error("Native extern or distributed execution requires native mode");
                    for(const auto& op:fn.code){
                        if(op.op==noe::NirOp::InlineAsm||(op.op==noe::NirOp::Call&&(op.text=="host"||op.text=="abi")))
                            throw std::runtime_error("Inline assembly and host calls require native mode");
                    }
                };
                verify(compiled.nir.entry);for(const auto& fn:compiled.nir.functions)verify(fn);
                code=noe::Interpreter(&browserAbi,true).run(compiled.nir);
            }
        }
    } catch(const std::exception& e){code=3;message=e.what();}
    if(!errors.str().empty())message+=(message.empty()?"":"\n")+errors.str().substr(0,limit);
    answer="{\"exitCode\":"+std::to_string(code)+",\"stdout\":"+quote(output)+",\"stderr\":"+quote(message)+",\"diagnostics\":"+diagnostics+",\"truncated\":"+(truncated?"true":"false")+"}";
    return answer.c_str();
}
