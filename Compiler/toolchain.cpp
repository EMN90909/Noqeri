#include "toolchain.hpp"
#include "direct_llvm.hpp"
#include "loan_checker.hpp"
#include "targets.hpp"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#if !defined(_WIN32)
#include <unistd.h>
#endif

namespace noe {
namespace {
std::string configuredTool(const char* preferred,const char* fallback) {
    if(const char* value=std::getenv(preferred);value&&*value) return value;
    return fallback;
}
bool executableOnPath(const char* name) {
    if(!name||!*name) return false;
    const std::string path=std::getenv("PATH")?std::getenv("PATH"):"";
#if defined(_WIN32)
    constexpr char separator=';';
#else
    constexpr char separator=':';
#endif
    std::size_t begin=0;
    while(begin<=path.size()) {
        const auto end=path.find(separator,begin);
        const auto dir=path.substr(begin,end==std::string::npos?std::string::npos:end-begin);
        std::filesystem::path candidate=dir.empty()?std::filesystem::path(name):std::filesystem::path(dir)/name;
#if defined(_WIN32)
        if(std::filesystem::exists(candidate)||std::filesystem::exists(candidate.string()+".exe")) return true;
#else
        if(std::filesystem::exists(candidate)&&access(candidate.c_str(),X_OK)==0) return true;
#endif
        if(end==std::string::npos) break;
        begin=end+1;
    }
    return false;
}
}
const char* isaName(Isa isa) { switch (isa) { case Isa::SSE42:return "sse4.2"; case Isa::AVX2:return "avx2"; case Isa::AVX512:return "avx512"; case Isa::NEON:return "neon"; case Isa::CUDA:return "cuda"; default:return "generic"; } }
std::optional<Isa> parseIsa(const std::string& n) {
    if (n=="generic") return Isa::Generic;
    if (n=="sse4.2"||n=="sse42") return Isa::SSE42;
    if (n=="avx2") return Isa::AVX2;
    if (n=="avx-512"||n=="avx512") return Isa::AVX512;
    if (n=="neon") return Isa::NEON;
    if (n=="cuda") return Isa::CUDA;
    return std::nullopt;
}
void LeashArena::allocate(std::size_t bytes) {
    if (bytes > std::numeric_limits<std::size_t>::max()-liveBytes_ || (capacity_ && bytes > capacity_ - liveBytes_)) throw std::overflow_error("Leash arena capacity exceeded");
    liveBytes_ += bytes; ++allocations_;
}
void LeashArena::releaseTo(std::size_t checkpoint) noexcept {
    if (checkpoint>liveBytes_) checkpoint=0;
    if (liveBytes_>checkpoint) { liveBytes_=checkpoint; ++releases_; }
}
void LeashArena::releaseScope() { releaseTo(0); }
void LeashArena::Scope::close() noexcept {
    if (arena_) { arena_->releaseTo(checkpoint_); arena_=nullptr; }
}

bool AliasMutabilityChecker::check(const Program& program, Diagnostics& diagnostics) const {
    const auto before=diagnostics.items().size();
    detail::LexicalLoanChecker(diagnostics).entry(program);
    for(const auto& s:program.statements)
        if(auto fn=std::dynamic_pointer_cast<FunctionStmt>(s);fn&&!fn->isExtern&&!fn->isForward)
            detail::LexicalLoanChecker(diagnostics).function(*fn);
    return diagnostics.items().size()==before;
}
ThreadTraits SendSyncChecker::infer(const Program& program,const Type& type) const {
    ThreadTraitInference::Records records;
    for(const auto& statement:program.statements)
        if(auto record=std::dynamic_pointer_cast<RecordStmt>(statement);record&&record->genericParams.empty()){
            auto& fields=records[record->name];
            for(const auto& field:record->fields)fields.push_back(typeFromName(field.typeName));
        }
    return ThreadTraitInference(records).infer(type);
}

bool CheckedIrEvaluator::validate(const NirProgram& program, Diagnostics& d, std::size_t* count) const {
    std::size_t checked=0;
    auto validateFn=[&](const NirFunction& fn) {
        for (std::size_t pc=0;pc<fn.code.size();++pc) {
            const auto& i=fn.code[pc]; ++checked;
            if ((i.op==NirOp::Jump || i.op==NirOp::JumpIfFalse) && i.target>fn.code.size())
                d.error("NQR-I4401",{},"checked IR jump target is outside the function","regenerate NIR before optimization");
            if (i.dest && *i.dest>=fn.nextReg) d.error("NQR-I4402",{},"checked IR destination register is outside the function","repair the lowering contract");
            for (Reg r:i.args) if (r>=fn.nextReg) d.error("NQR-I4402",{},"checked IR uses an undefined register","the lowering pass produced malformed NIR");
            if (i.op==NirOp::CheckBounds && i.args.size()!=2) d.error("NQR-I4403",{},"checked bounds instruction requires index and length","repair the lowering contract");
            if ((i.op==NirOp::LoadMemory || i.op==NirOp::StoreMemory) && i.width==0) d.error("NQR-I4404",{},"checked IR memory access has zero width","use a typed non-zero memory width");
            const auto shape=[&](std::size_t args,bool dest){
                return i.args.size()==args&&i.dest.has_value()==dest;
            };
            bool valid=true;
            switch(i.op) {
                case NirOp::Const: valid=shape(0,true); break;
                case NirOp::Load: valid=shape(0,true); break;
                case NirOp::Store: valid=shape(1,false); break;
                case NirOp::Unary: valid=shape(1,true); break;
                case NirOp::Binary: valid=shape(2,true); break;
                case NirOp::Cast: valid=shape(1,true); break;
                case NirOp::Call: valid=i.dest.has_value(); break;
                case NirOp::AddressOf: valid=shape(0,true); break;
                case NirOp::LoadMemory: valid=shape(1,true); break;
                case NirOp::StoreMemory: valid=shape(2,false); break;
                case NirOp::PtrOffset: valid=i.dest.has_value()&&(i.args.size()==1||i.args.size()==2); break;
                case NirOp::StackAlloc: valid=shape(0,true)&&i.width!=0; break;
                case NirOp::MakeSlice: valid=shape(2,true); break;
                case NirOp::SliceData: case NirOp::SliceLen: valid=shape(1,true); break;
                case NirOp::CheckNonNull: valid=shape(1,false); break;
                case NirOp::CheckBounds: valid=shape(2,false); break;
                case NirOp::AtomicLoad: valid=shape(1,true); break;
                case NirOp::AtomicStore: valid=shape(2,false); break;
                case NirOp::AtomicExchange: valid=shape(2,true); break;
                case NirOp::AtomicCompareExchange: valid=shape(3,true); break;
                case NirOp::AtomicFence: valid=shape(0,false); break;
                case NirOp::Try: valid=shape(1,true); break;
                case NirOp::Throw: valid=shape(1,false); break;
                case NirOp::Jump: valid=shape(0,false); break;
                case NirOp::JumpIfFalse: valid=shape(1,false); break;
                case NirOp::Return: valid=!i.dest.has_value()&&i.args.size()<=1; break;
                case NirOp::Intrinsic: case NirOp::InlineAsm: case NirOp::Nop: break;
            }
            if(!valid) d.error("NQR-I4405",{},"checked IR instruction has an invalid operand shape","repair the lowering contract before invoking an AOT backend");
        }
    };
    validateFn(program.entry); for (const auto& fn:program.functions) validateFn(fn);
    if (count) *count=checked;
    return !d.hasErrors();
}

bool LeashVerifier::validate(const NirProgram& program, Diagnostics& d) const {
    auto verify=[&](const NirFunction& fn) {
        const std::size_t invalid=fn.code.size();
        std::vector<std::size_t> stackRoot(fn.nextReg,invalid);
        auto root=[&](Reg r)->std::size_t { return r<stackRoot.size()?stackRoot[r]:invalid; };
        auto propagate=[&](const NirInstruction& in) {
            if(!in.dest||*in.dest>=stackRoot.size()) return;
            std::size_t value=invalid;
            if(in.op==NirOp::StackAlloc) value=static_cast<std::size_t>(std::distance(fn.code.data(),&in));
            else if(in.op==NirOp::PtrOffset||in.op==NirOp::SliceData) {
                if(!in.args.empty()) value=root(in.args.front());
            } else if(in.op==NirOp::MakeSlice&&in.args.size()==2) value=root(in.args.front());
            stackRoot[*in.dest]=value;
        };
        for(const auto& in:fn.code) {
            if(in.op==NirOp::StackAlloc&&in.width==0)
                d.error("NQR-L5401",{},"Leash rejected a zero-sized stack allocation","use a non-empty value or remove the allocation");
            if(in.op==NirOp::Return&&!in.args.empty()&&root(in.args.front())!=invalid)
                d.error("NQR-L5402",{},"cannot return a pointer or slice backed by function-local storage","return owned data or borrow storage supplied by the caller");
            propagate(in);
        }
    };
    verify(program.entry); for(const auto& fn:program.functions) verify(fn);
    return !d.hasErrors();
}

bool UnifiedAotBackend::emit(const NirProgram& program, const std::filesystem::path& output,
                             const ToolchainOptions& options, Diagnostics& d) const {
    if (options.isa==Isa::CUDA) { d.error("NQR-K5201",{},"CUDA AOT requires the CUDA toolchain and is not available in this host build","install nvcc or select a CPU ISA"); return false; }
    CheckedIrEvaluator checked; if (!checked.validate(program,d)) return false;
    if(output.empty()) { d.error("NQR-K5200",{},"LLVM AOT output path is empty","provide an executable, object, assembly or LLVM IR output path"); return false; }
    std::error_code mkdirError;
    if(!output.parent_path().empty()) std::filesystem::create_directories(output.parent_path(),mkdirError);
    if(mkdirError) { d.error("NQR-K5200",{},"cannot create LLVM AOT output directory: "+mkdirError.message()); return false; }
    // Reuse the checked C bridge as the portable source of truth, then ask
    // clang to produce LLVM IR. This keeps interpreter, C and LLVM semantics aligned.
    const auto c=output.string()+(options.directLlvm?".etch.ll":".etch.c");
    if(options.directLlvm){
        std::string ir,error;
        if(!detail::DirectLlvm{}.emit(program,ir,error)){d.error("NQR-K5204",{},"direct LLVM cannot lower "+error,"use --backend=llvm for the current C11 bridge");return false;}
        std::ofstream stream(c,std::ios::binary);
        stream<<ir;stream.close();
        if(!stream){d.error("NQR-K5205",{},"cannot write direct LLVM input");return false;}
    }else if(!PortableCBackend{}.emitSource(program,c,d))return false;
    const auto optFlag=[&]() {
        switch (options.optimization) {
            case OptimizationLevel::O0:return std::string("-O0");
            case OptimizationLevel::O2:return std::string("-O2");
            case OptimizationLevel::O3:return std::string("-O3");
            case OptimizationLevel::Os:return std::string("-Os");
            case OptimizationLevel::Oz:return std::string("-Oz");
            default:return std::string("-O1");
        }
    };
    std::vector<std::string> args{optFlag()};
    if (options.isa==Isa::SSE42) args.emplace_back("-msse4.2");
    else if (options.isa==Isa::AVX2) args.emplace_back("-mavx2");
    else if (options.isa==Isa::AVX512) args.emplace_back("-mavx512f");
    else if (options.isa==Isa::NEON) {
#if defined(__aarch64__) || defined(_M_ARM64)
        args.emplace_back("-march=armv8-a+simd");
#elif defined(__arm__) || defined(_M_ARM)
        args.emplace_back("-mfpu=neon");
#else
        std::error_code ec;std::filesystem::remove(c,ec);
        d.error("NQR-K5203",{},"NEON requires an ARM host in the current AOT driver","choose a host-compatible ISA");return false;
#endif
    }
    if (options.thinLto) args.emplace_back("-flto=thin");
    const auto extension=output.extension().string();
    if (extension==".ll") { args.emplace_back("-S");args.emplace_back("-emit-llvm"); }
    else if (extension==".s") args.emplace_back("-S");
    else if (extension==".o") args.emplace_back("-c");
    else {
        args.emplace_back("-ffunction-sections");
        args.emplace_back("-fdata-sections");
        args.emplace_back("-Wl,--gc-sections");
        if(options.staticLink)args.emplace_back("-static");
        if(options.thinLto && executableOnPath("ld.lld")){
            args.emplace_back("-fuse-ld=lld");
            args.emplace_back("-Wl,--thinlto-jobs=0");
        }
    }
    args.push_back(std::filesystem::absolute(c).string());
    args.emplace_back("-o");args.push_back(std::filesystem::absolute(output).string());
    const auto compiler=configuredTool("NOQERI_LLVM","clang");
    const auto process=ProcessRunner{}.run(compiler,args,d);
    const int rc=process.launched?process.exitCode:-1;
    std::error_code ec; std::filesystem::remove(c,ec);
    if (rc!=0) { d.error("NQR-K5202",{},"LLVM AOT backend failed; clang/LLVM is required for the unified LLVM pipeline","install clang/LLVM or set NOQERI_LLVM to its executable path"); return false; }
    return true;
}
bool LoomLinker::link(const std::vector<std::filesystem::path>& objects,const std::filesystem::path& output,bool staticLink,Diagnostics& d) const {
    if (objects.empty()) { d.error("NQR-L5301",{},"Loom requires at least one object file"); return false; }
    if(output.empty()) { d.error("NQR-L5300",{},"Loom output path is empty"); return false; }
    std::error_code mkdirError;
    if(!output.parent_path().empty()) std::filesystem::create_directories(output.parent_path(),mkdirError);
    if(mkdirError) { d.error("NQR-L5300",{},"cannot create Loom output directory: "+mkdirError.message()); return false; }
    std::vector<std::string> args;
    if(staticLink)args.emplace_back("-static");
    args.emplace_back("-Wl,--gc-sections");
    for(const auto& o:objects){
        if(!std::filesystem::is_regular_file(o)){d.error("NQR-L5303",{},"Loom object input not found: "+o.string());return false;}
        args.push_back(std::filesystem::absolute(o).string());
    }
    args.emplace_back("-o");args.push_back(std::filesystem::absolute(output).string());
    const auto fallback=configuredTool("CXX","c++");
    const auto linker=configuredTool("NOQERI_LINKER",fallback.c_str());
    const auto process=ProcessRunner{}.run(linker,args,d);
    if(!process.launched||process.exitCode!=0){d.error("NQR-L5302",{},"Loom linker failed","check the platform C++ linker, libc availability and object files");return false;}
    return true;
}
} // namespace noe
