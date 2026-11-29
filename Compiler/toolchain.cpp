#include "toolchain.hpp"
#include "targets.hpp"
#include <algorithm>
#include <cstdlib>
#include <fstream>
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
    if (capacity_ && bytes > capacity_ - liveBytes_) throw std::overflow_error("Leash arena capacity exceeded");
    liveBytes_ += bytes; ++allocations_;
}
void LeashArena::releaseScope() { if (liveBytes_) { liveBytes_=0; ++releases_; } }

namespace {
bool mutableBorrow(const std::optional<std::string>& a) {
    return a && (a->find("&mut")!=std::string::npos || a->find("mut ")!=std::string::npos);
}
bool sharedBorrow(const std::optional<std::string>& a) {
    return a && (a->find("&")!=std::string::npos || a->rfind("[]",0)==0);
}
void aliasBlock(const std::shared_ptr<BlockStmt>& block, Diagnostics& d) {
    if (!block) return;
    std::unordered_map<std::string, bool> borrows;
    for (const auto& statement : block->statements) {
        if (auto let=std::dynamic_pointer_cast<LetStmt>(statement)) {
            if (sharedBorrow(let->annotation)) {
                // A view is live until the end of this lexical block. This is
                // deliberately conservative and catches mid-scope mutation.
                if (auto n=std::dynamic_pointer_cast<NameExpr>(let->initializer)) borrows[n->name]=mutableBorrow(let->annotation);
                else if (auto i=std::dynamic_pointer_cast<IndexExpr>(let->initializer))
                    if (auto n=std::dynamic_pointer_cast<NameExpr>(i->object)) borrows[n->name]=mutableBorrow(let->annotation);
            }
        } else if (auto expr=std::dynamic_pointer_cast<ExprStmt>(statement)) {
            auto assignment=std::dynamic_pointer_cast<BinaryExpr>(expr->expr);
            if (assignment && assignment->op==TokenKind::Equal) {
                if (auto target=std::dynamic_pointer_cast<NameExpr>(assignment->left)) {
                    auto it=borrows.find(target->name);
                    if (it!=borrows.end()) d.error("NQR-A4201", target->span,
                        "cannot mutate storage while a borrow/view is live ('"+target->name+"')",
                        "end the borrow's scope before mutating the source");
                    for (const auto& [source,isMut] : borrows) if (isMut && target->name==source)
                        d.error("NQR-A4202", target->span, "mutable and shared borrows overlap", "use one mutable reference or shared references, never both");
                }
            }
        } else if (auto nested=std::dynamic_pointer_cast<BlockStmt>(statement)) aliasBlock(nested,d);
        else if (auto branch=std::dynamic_pointer_cast<IfStmt>(statement)) {
            aliasBlock(std::dynamic_pointer_cast<BlockStmt>(branch->thenBranch),d);
            aliasBlock(std::dynamic_pointer_cast<BlockStmt>(branch->elseBranch),d);
        } else if (auto loop=std::dynamic_pointer_cast<WhileStmt>(statement)) aliasBlock(std::dynamic_pointer_cast<BlockStmt>(loop->body),d);
    }
}
}

bool AliasMutabilityChecker::check(const Program& program, Diagnostics& diagnostics) const {
    const auto before=diagnostics.items().size();
    for (const auto& s:program.statements) if (auto fn=std::dynamic_pointer_cast<FunctionStmt>(s)) aliasBlock(fn->body,diagnostics);
    return diagnostics.items().size()==before;
}
bool SendSyncChecker::check(const Program& program, Diagnostics& diagnostics) const {
    const auto before=diagnostics.items().size();
    // Raw pointers are not implicitly Send/Sync. The explicit annotation is
    // intentionally opt-in so existing pointer APIs remain source-compatible.
    for (const auto& s:program.statements) if (auto fn=std::dynamic_pointer_cast<FunctionStmt>(s)) {
        bool threaded=fn->name.find("thread")!=std::string::npos || fn->name.find("spawn")!=std::string::npos;
        if (!threaded) continue;
        for (const auto& p:fn->params) if (p.annotation && p.annotation->find("*")!=std::string::npos &&
                                             p.annotation->find("*Thread")==std::string::npos)
            diagnostics.error("NQR-R4301",p.span,"raw pointer parameter is not Send/Sync for concurrent use","pass an owned value or explicitly isolate the unsafe kernel");
    }
    return diagnostics.items().size()==before;
}

bool CheckedIrEvaluator::validate(const NirProgram& program, Diagnostics& d, std::size_t* count) const {
    std::size_t checked=0;
    auto validateFn=[&](const NirFunction& fn) {
        for (std::size_t pc=0;pc<fn.code.size();++pc) {
            const auto& i=fn.code[pc]; ++checked;
            if ((i.op==NirOp::Jump || i.op==NirOp::JumpIfFalse) && i.target>=fn.code.size())
                d.error("NQR-I4401",{},"checked IR jump target is outside the function","regenerate NIR before optimization");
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
    const auto c=output.string()+".etch.c";
    if (!PortableCBackend{}.emitSource(program,c,d)) return false;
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
    std::string command="clang "+optFlag()+" ";
    if (options.isa==Isa::SSE42) command += "-msse4.2 ";
    else if (options.isa==Isa::AVX2) command += "-mavx2 ";
    else if (options.isa==Isa::AVX512) command += "-mavx512f ";
    else if (options.isa==Isa::NEON) command += "-mfpu=neon ";
    if (options.thinLto) command += "-flto=thin ";
    const auto extension=output.extension().string();
    if (extension==".ll") command += "-S -emit-llvm ";
    else if (extension==".s") command += "-S ";
    else if (extension==".o") command += "-c ";
    else if (options.staticLink) command += "-static ";
    command += "\""+c+"\" -o \""+output.string()+"\"";
    const int rc=std::system(command.c_str()); std::error_code ec; std::filesystem::remove(c,ec);
    if (rc!=0) { d.error("NQR-K5202",{},"LLVM AOT backend failed; clang is required for --backend=llvm","install clang/LLVM or use --backend=c"); return false; }
    return true;
}
bool LoomLinker::link(const std::vector<std::filesystem::path>& objects,const std::filesystem::path& output,bool staticLink,Diagnostics& d) const {
    if (objects.empty()) { d.error("NQR-L5301",{},"Loom requires at least one object file"); return false; }
    std::string command="g++ "; if (staticLink) command+="-static ";
    for (const auto& o:objects) command += "\""+o.string()+"\" ";
    command += "-o \""+output.string()+"\"";
    if (std::system(command.c_str())!=0) { d.error("NQR-L5302",{},"Loom static linker failed","check the platform libc and object files"); return false; }
    return true;
}
} // namespace noe
