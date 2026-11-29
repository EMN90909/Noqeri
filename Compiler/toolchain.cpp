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

namespace noe {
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
void LeashArena::releaseScope() { if (liveBytes_) { liveBytes_=0; ++releases_; } }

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
        }
    };
    validateFn(program.entry); for (const auto& fn:program.functions) validateFn(fn);
    if (count) *count=checked;
    return !d.hasErrors();
}

bool UnifiedAotBackend::emit(const NirProgram& program, const std::filesystem::path& output,
                             const ToolchainOptions& options, Diagnostics& d) const {
    if (options.isa==Isa::CUDA) { d.error("NQR-K5201",{},"CUDA AOT requires the CUDA toolchain and is not available in this host build","install nvcc or select a CPU ISA"); return false; }
    CheckedIrEvaluator checked; if (!checked.validate(program,d)) return false;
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
        if(options.staticLink)args.emplace_back("-static");
#if defined(__linux__)
        if(options.thinLto){args.emplace_back("-fuse-ld=lld");args.emplace_back("-Wl,--thinlto-jobs=0");}
#endif
    }
    args.push_back(std::filesystem::absolute(c).string());
    args.emplace_back("-o");args.push_back(std::filesystem::absolute(output).string());
    const auto process=ProcessRunner{}.run("clang",args,d);
    const int rc=process.launched?process.exitCode:-1;
    std::error_code ec; std::filesystem::remove(c,ec);
    if (rc!=0) { d.error("NQR-K5202",{},"LLVM AOT backend failed; clang is required for --backend=llvm","install clang/LLVM or use --backend=c"); return false; }
    return true;
}
bool LoomLinker::link(const std::vector<std::filesystem::path>& objects,const std::filesystem::path& output,bool staticLink,Diagnostics& d) const {
    if (objects.empty()) { d.error("NQR-L5301",{},"Loom requires at least one object file"); return false; }
    std::vector<std::string> args;
    if(staticLink)args.emplace_back("-static");
    for(const auto& o:objects){
        if(!std::filesystem::is_regular_file(o)){d.error("NQR-L5303",{},"Loom object input not found: "+o.string());return false;}
        args.push_back(std::filesystem::absolute(o).string());
    }
    args.emplace_back("-o");args.push_back(std::filesystem::absolute(output).string());
    const auto process=ProcessRunner{}.run("g++",args,d);
    if(!process.launched||process.exitCode!=0){d.error("NQR-L5302",{},"Loom static linker failed","check the platform libc and object files");return false;}
    return true;
}
} // namespace noe
