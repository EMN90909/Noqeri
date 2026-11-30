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

bool EtchSpecializer::specialize(NirProgram& program, Isa isa,
                                 std::vector<EtchInstance>* instances,
                                 Diagnostics& diagnostics) const {
    if (isa==Isa::CUDA) {
        const auto compiler=configuredTool("NOQERI_CUDA","nvcc");
        if (!executableOnPath(compiler.c_str())) {
            diagnostics.error("NQR-K5201",{},"CUDA Etch specialization requires nvcc, which is not available in this host build",
                              "install nvcc or select a CPU ISA");
            return false;
        }
    }
    std::unordered_map<std::string,std::string> symbols;
    symbols.reserve(program.functions.size());
    for (auto& fn : program.functions) {
        if (fn.isExtern) continue;
        if (!fn.genericParams.empty()) {
            diagnostics.error("NQR-K5206",{},"Etch received an unspecialized generic function '"+fn.name+"'",
                              "monomorphize generic calls before invoking the AOT backend");
            continue;
        }
        const std::string original=fn.name;
        std::string specialized=original;
        if (isa!=Isa::Generic && original.find("__etch_")==std::string::npos)
            specialized += "__etch_" + std::string(isaName(isa));
        symbols.emplace(original,specialized);
        fn.etchVariant=isaName(isa);
        if (instances) {
            EtchInstance instance;
            instance.function=original;
            const auto marker=original.find("__");
            if (marker!=std::string::npos) instance.typeArguments=original.substr(marker+2);
            instance.isa=isa;
            instance.symbol=specialized;
            instances->push_back(std::move(instance));
        }
    }
    auto rewrite=[&](NirFunction& fn) {
        for (auto& instruction : fn.code) {
            const auto it=symbols.find(instruction.text);
            if (it!=symbols.end()) instruction.text=it->second;
        }
    };
    // Rewrite call operands before changing definition names. This is a
    // static symbol substitution, not a runtime dispatch table.
    rewrite(program.entry);
    for (auto& fn : program.functions) rewrite(fn);
    for (auto& fn : program.functions) {
        const auto it=symbols.find(fn.name);
        if (it!=symbols.end()) fn.name=it->second;
    }
    return !diagnostics.hasErrors();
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

namespace {
std::string threadCalleeName(const ExprPtr& expression) {
    if (auto name=std::dynamic_pointer_cast<NameExpr>(expression)) return name->name;
    if (auto member=std::dynamic_pointer_cast<MemberExpr>(expression))
        if (auto base=std::dynamic_pointer_cast<NameExpr>(member->object))
            return base->name+"."+member->member;
    return {};
}

class ThreadBoundaryChecker {
public:
    ThreadBoundaryChecker(const Program& program, Diagnostics& diagnostics, bool allowUnsafe)
        :program_(program),diagnostics_(diagnostics),allowUnsafe_(allowUnsafe) {
        for (const auto& statement:program_.statements) {
            if (auto record=std::dynamic_pointer_cast<RecordStmt>(statement)) {
                auto& fields=records_[record->name];
                for (const auto& field:record->fields) fields.push_back(typeFromName(field.typeName));
            } else if (auto function=std::dynamic_pointer_cast<FunctionStmt>(statement)) {
                returns_[function->name]=function->returnType?typeFromName(*function->returnType):Type{};
            }
        }
        traits_=std::make_unique<ThreadTraitInference>(records_);
    }

    bool run() {
        for (const auto& topLevel:program_.statements) {
            if (auto function=std::dynamic_pointer_cast<FunctionStmt>(topLevel)) {
                if (!function->isExtern&&!function->isForward) {
                    env_.clear();
                    for (const auto& parameter:function->params)
                        env_[parameter.name]=parameter.annotation?typeFromName(*parameter.annotation):Type{};
                    this->statement(function->body);
                }
            } else this->statement(topLevel);
        }
        return !diagnostics_.hasErrors();
    }

private:
    Type expression(const ExprPtr& expression) {
        if (!expression) return {};
        if (auto name=std::dynamic_pointer_cast<NameExpr>(expression)) {
            auto it=env_.find(name->name);return it==env_.end()?Type{}:it->second;
        }
        if (auto literal=std::dynamic_pointer_cast<LiteralExpr>(expression)) {
            Type result;
            if (std::holds_alternative<std::int64_t>(literal->value)) result.kind=TypeKind::Int;
            else if (std::holds_alternative<double>(literal->value)) result.kind=TypeKind::Float;
            else if (std::holds_alternative<bool>(literal->value)) result.kind=TypeKind::Bool;
            else if (std::holds_alternative<std::string>(literal->value)) result.kind=TypeKind::String;
            else result.kind=TypeKind::Null;
            return result;
        }
        if (auto cast=std::dynamic_pointer_cast<CastExpr>(expression)) { expression_(cast->value); return typeFromName(cast->typeName); }
        if (auto unary=std::dynamic_pointer_cast<UnaryExpr>(expression)) {
            auto value=expression_(unary->operand);
            if (unary->op==TokenKind::Ampersand) { Type result;result.kind=TypeKind::Pointer;result.pointee=std::make_shared<Type>(value);return result; }
            if (unary->op==TokenKind::Star&&value.kind==TypeKind::Pointer&&value.pointee)return *value.pointee;
            return value;
        }
        if (auto binary=std::dynamic_pointer_cast<BinaryExpr>(expression)) {
            auto left=expression_(binary->left);expression_(binary->right);
            return binary->op==TokenKind::Equal?left:(binary->op==TokenKind::EqualEqual?Type{TypeKind::Bool}:left);
        }
        if (auto array=std::dynamic_pointer_cast<ArrayExpr>(expression)) {
            Type result;result.kind=TypeKind::Array;result.count=array->elements.size();
            if (!array->elements.empty()) result.element=std::make_shared<Type>(expression_(array->elements.front()));
            return result;
        }
        if (auto index=std::dynamic_pointer_cast<IndexExpr>(expression)) {
            auto object=expression_(index->object);expression_(index->index);
            if (object.element)return *object.element;
            return {};
        }
        if (auto member=std::dynamic_pointer_cast<MemberExpr>(expression)) {
            auto object=expression_(member->object);
            if (object.kind==TypeKind::Pointer&&object.pointee)object=*object.pointee;
            auto record=records_.find(object.recordName);
            if (record!=records_.end()) {
                // The structural map stores fields in declaration order. The
                // checker does not need offsets for a Send/Sync proof.
                const auto astRecord=std::find_if(program_.statements.begin(),program_.statements.end(),[&](const StmtPtr& s){
                    auto r=std::dynamic_pointer_cast<RecordStmt>(s);return r&&r->name==object.recordName;
                });
                if (astRecord!=program_.statements.end()) for (const auto& field:std::dynamic_pointer_cast<RecordStmt>(*astRecord)->fields)
                    if (field.name==member->member) return typeFromName(field.typeName);
            }
            return {};
        }
        if (auto call=std::dynamic_pointer_cast<CallExpr>(expression)) {
            const auto name=threadCalleeName(call->callee);
            for (const auto& argument:call->args) expression_(argument);
            if (name=="threadSpawn"||name=="thread_spawn"||name=="threadDetach"||name=="thread_detach")
                checkBoundary(*call,"Send",false);
            else if (name=="threadShare"||name=="thread_share")
                checkBoundary(*call,"Sync",true);
            auto it=returns_.find(name);return it==returns_.end()?Type{}:it->second;
        }
        if (auto record=std::dynamic_pointer_cast<AnonymousRecordExpr>(expression)) {
            for (const auto& field:record->fields) expression_(field.initializer);
        }
        return {};
    }

    Type expression_(const ExprPtr& value) { return expression(value); }

    void checkBoundary(const CallExpr& call,const char* trait,bool sync) {
        for (const auto& argument:call.args) {
            const Type type=expression_(argument);
            const auto inferred=traits_->infer(type);
            const bool safe=sync?inferred.sync:inferred.send;
            if (!safe&&!allowUnsafe_&&!unsafeDepth_)
                diagnostics_.error(sync?"NQR-R4303":"NQR-R4302",call.span,
                    std::string("thread boundary requires ")+trait+"; argument type '"+type.name()+"' is not eligible",
                    "move an owned Send value, share a Sync value through an atomic/synchronised API, or use an explicit unsafe block");
        }
    }

    void statement(const StmtPtr& stmt) {
        if (!stmt) return;
        if (auto let=std::dynamic_pointer_cast<LetStmt>(stmt)) { env_[let->name]=let->annotation?typeFromName(*let->annotation):expression_(let->initializer); return; }
        if (auto expressionStatement=std::dynamic_pointer_cast<ExprStmt>(stmt)) { expression_(expressionStatement->expr); return; }
        if (auto result=std::dynamic_pointer_cast<ReturnStmt>(stmt)) { expression_(result->value); return; }
        if (auto thrown=std::dynamic_pointer_cast<ThrowStmt>(stmt)) { expression_(thrown->value); return; }
        if (auto block=std::dynamic_pointer_cast<BlockStmt>(stmt)) {
            const auto saved=env_;if(block->isUnsafe)++unsafeDepth_;
            for (const auto& child:block->statements) statement(child);
            if(block->isUnsafe)--unsafeDepth_;env_=saved;return;
        }
        if (auto branch=std::dynamic_pointer_cast<IfStmt>(stmt)) { expression_(branch->condition);this->statement(branch->thenBranch);this->statement(branch->elseBranch);return; }
        if (auto loop=std::dynamic_pointer_cast<WhileStmt>(stmt)) { expression_(loop->condition);this->statement(loop->body);return; }
    }

    const Program& program_;Diagnostics& diagnostics_;bool allowUnsafe_=true;std::size_t unsafeDepth_=0;
    ThreadTraitInference::Records records_;std::unordered_map<std::string,Type> returns_,env_;
    std::unique_ptr<ThreadTraitInference> traits_;
};
} // namespace

bool SendSyncChecker::check(const Program& program,Diagnostics& diagnostics,bool allowUnsafe) const {
    const auto before=diagnostics.items().size();
    ThreadBoundaryChecker(program,diagnostics,allowUnsafe).run();
    return diagnostics.items().size()==before;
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
    std::unordered_map<std::string,const NirFunction*> functions;
    for(const auto& fn:program.functions) functions.emplace(fn.name,&fn);
    auto verify=[&](const NirFunction& fn) {
        const std::size_t invalid=fn.code.size();
        std::vector<std::size_t> stackRoot(fn.nextReg,invalid);
        // Keep direct stack derivations separate from local bindings. A local
        // binding may legally hold a caller-owned pointer; only a return that
        // is directly derived from this function's stack is an escape. The
        // full root graph is still used at call boundaries below.
        std::vector<std::size_t> directStackRoot(fn.nextReg,invalid);
        std::unordered_map<std::string,std::size_t> localRoot;
        auto root=[&](Reg r)->std::size_t { return r<stackRoot.size()?stackRoot[r]:invalid; };
        auto directRoot=[&](Reg r)->std::size_t { return r<directStackRoot.size()?directStackRoot[r]:invalid; };
        auto propagate=[&](const NirInstruction& in) {
            if(!in.dest||*in.dest>=stackRoot.size()) return;
            std::size_t value=invalid;
            std::size_t directValue=invalid;
            if(in.op==NirOp::StackAlloc) {
                value=static_cast<std::size_t>(std::distance(fn.code.data(),&in));
                directValue=value;
            }
            else if(in.op==NirOp::PtrOffset||in.op==NirOp::SliceData) {
                if(!in.args.empty()) value=root(in.args.front());
                if(!in.args.empty()) directValue=directRoot(in.args.front());
            } else if(in.op==NirOp::MakeSlice&&in.args.size()==2) {
                value=root(in.args.front());
                directValue=directRoot(in.args.front());
            }
            else if(in.op==NirOp::Load) {
                auto it=localRoot.find(in.text);
                if(it!=localRoot.end()) value=it->second;
            }
            stackRoot[*in.dest]=value;
            directStackRoot[*in.dest]=directValue;
        };
        for(const auto& in:fn.code) {
            if(in.op==NirOp::StackAlloc&&in.width==0)
                d.error("NQR-L5401",{},"Leash rejected a zero-sized stack allocation","use a non-empty value or remove the allocation");
            if(in.op==NirOp::Return&&!in.args.empty()&&directRoot(in.args.front())!=invalid)
                d.error("NQR-L5402",{},"cannot return a pointer or slice backed by function-local storage","return owned data or borrow storage supplied by the caller");
            if(in.op==NirOp::Store && !in.args.empty()) localRoot[in.text]=root(in.args.front());
            if(in.op==NirOp::Call) {
                const auto callee=functions.find(in.text);
                for(const auto arg:in.args) if(root(arg)!=invalid) {
                    // Calls to a checked Noqeri function with a non-pointer
                    // result are lexical borrows: the callee cannot return
                    // the local storage as an owned value. Unknown/foreign
                    // calls fail closed, as do pointer-returning callees.
                    const bool trustedRuntimeCall=in.text.rfind("nq",0)==0;
                    // The result/error primitives are imported generic
                    // functions in the standard library. They mutate caller
                    // storage but do not retain it; treat them like checked
                    // callees even when their generic instantiation is not in
                    // this module's NIR function table.
                    const bool trustedBorrowPrimitive=in.text.rfind("result_",0)==0 ||
                        in.text.rfind("typed_result_",0)==0 ||
                        in.text.rfind("outcome_",0)==0 ||
                        in.text.rfind("error_",0)==0;
                    const bool checkedCallee=trustedRuntimeCall || trustedBorrowPrimitive || callee!=functions.end();
                    if(!checkedCallee)
                        d.error("NQR-L5403",{},"cannot pass function-local storage to a call that may outlive its Leash scope",
                                "return owned data, pass caller-owned storage, or keep the operation inside the local scope");
                }
            }
            propagate(in);
        }
    };
    verify(program.entry); for(const auto& fn:program.functions) verify(fn);
    return !d.hasErrors();
}

bool UnifiedAotBackend::emit(const NirProgram& program, const std::filesystem::path& output,
                             const ToolchainOptions& options, Diagnostics& d) const {
    const bool cuda=options.isa==Isa::CUDA;
    if (cuda) {
        const auto compiler=configuredTool("NOQERI_CUDA","nvcc");
        if (!executableOnPath(compiler.c_str())) {
            d.error("NQR-K5201",{},"CUDA AOT requires nvcc, which is not available in this host build","install nvcc or select a CPU ISA");
            return false;
        }
    }
    CheckedIrEvaluator checked; if (!checked.validate(program,d)) return false;
    if(output.empty()) { d.error("NQR-K5200",{},"LLVM AOT output path is empty","provide an executable, object, assembly or LLVM IR output path"); return false; }
    std::error_code mkdirError;
    if(!output.parent_path().empty()) std::filesystem::create_directories(output.parent_path(),mkdirError);
    if(mkdirError) { d.error("NQR-K5200",{},"cannot create LLVM AOT output directory: "+mkdirError.message()); return false; }
    // Reuse the checked C bridge as the portable source of truth, then ask
    // clang to produce LLVM IR. This keeps interpreter, C and LLVM semantics aligned.
    const auto c=output.string()+(options.directLlvm?".etch.ll":(cuda?".etch.cu":".etch.c"));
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
    const bool executable=extension!=".ll"&&extension!=".s"&&extension!=".o";
    const auto objectOutput=output.string()+".loom.o";
    if (extension==".ll") { args.emplace_back("-S");args.emplace_back("-emit-llvm"); }
    else if (extension==".s") args.emplace_back("-S");
    else if (extension==".o") args.emplace_back("-c");
    else {
        // Emit an object first. Loom owns the final link so the standalone
        // contract is one auditable path for runtime and packaged modules.
        args.emplace_back("-c");
    }
    args.push_back(std::filesystem::absolute(c).string());
    args.emplace_back("-o");args.push_back(std::filesystem::absolute(executable?std::filesystem::path(objectOutput):output).string());
    const auto compiler=cuda?configuredTool("NOQERI_CUDA","nvcc"):configuredTool("NOQERI_LLVM","clang");
    if (cuda) {
        args.insert(args.begin(),"-x");
        args.insert(args.begin()+1,"cu");
    }
    const auto process=ProcessRunner{}.run(compiler,args,d);
    const int rc=process.launched?process.exitCode:-1;
    std::error_code ec; std::filesystem::remove(c,ec);
    if (rc!=0) { d.error("NQR-K5202",{},"LLVM AOT backend failed; clang/LLVM is required for the unified LLVM pipeline","install clang/LLVM or set NOQERI_LLVM to its executable path"); return false; }
    if (executable) {
        const bool linked=LoomLinker{}.link({objectOutput},output,options.staticLink,d,options.thinLto);
        std::filesystem::remove(objectOutput,ec);
        if (!linked) return false;
    }
    return true;
}
bool LoomLinker::link(const std::vector<std::filesystem::path>& objects,const std::filesystem::path& output,bool staticLink,Diagnostics& d,bool thinLto) const {
    if (objects.empty()) { d.error("NQR-L5301",{},"Loom requires at least one object file"); return false; }
    if(output.empty()) { d.error("NQR-L5300",{},"Loom output path is empty"); return false; }
    std::error_code mkdirError;
    if(!output.parent_path().empty()) std::filesystem::create_directories(output.parent_path(),mkdirError);
    if(mkdirError) { d.error("NQR-L5300",{},"cannot create Loom output directory: "+mkdirError.message()); return false; }
    std::vector<std::string> args;
    if(staticLink)args.emplace_back("-static");
    args.emplace_back("-Wl,--gc-sections");
    if(thinLto) {
        args.emplace_back("-flto=thin");
        if(executableOnPath("ld.lld")) {
            args.emplace_back("-fuse-ld=lld");
            args.emplace_back("-Wl,--thinlto-jobs=0");
        }
    }
    for(const auto& o:objects){
        if(!std::filesystem::is_regular_file(o)){d.error("NQR-L5303",{},"Loom object input not found: "+o.string());return false;}
        args.push_back(std::filesystem::absolute(o).string());
    }
    args.emplace_back("-o");args.push_back(std::filesystem::absolute(output).string());
    const auto fallback=thinLto?configuredTool("NOQERI_LLVM",configuredTool("CXX","c++").c_str()):configuredTool("CXX","c++");
    const auto linker=configuredTool("NOQERI_LINKER",fallback.c_str());
    const auto process=ProcessRunner{}.run(linker,args,d);
    if(!process.launched||process.exitCode!=0){d.error("NQR-L5302",{},"Loom linker failed","check the platform C++ linker, libc availability and object files");return false;}
    return true;
}
} // namespace noe
