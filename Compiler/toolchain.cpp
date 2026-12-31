#include <iostream>
#include <chrono>
#include "toolchain.hpp"
#include "direct_llvm.hpp"
#include "loan_checker.hpp"
#include "targets.hpp"
#include "noqeri/compute_features.hpp"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <atomic>
#include <thread>
#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <unistd.h>
#else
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
bool clangLike(const std::string& tool) {
    return tool.find("clang")!=std::string::npos || tool.find("clang++")!=std::string::npos || tool.find("llvm")!=std::string::npos;
}

std::filesystem::path runningExecutable() {
#if defined(_WIN32)
    std::vector<char> buffer(32768);
    const auto length=GetModuleFileNameA(nullptr,buffer.data(),static_cast<DWORD>(buffer.size()));
    if(length>0&&length<buffer.size())return std::filesystem::path(std::string(buffer.data(),length));
#elif defined(__APPLE__)
    std::uint32_t size=0;
    _NSGetExecutablePath(nullptr,&size);
    std::vector<char> buffer(size+1);
    if(size&&_NSGetExecutablePath(buffer.data(),&size)==0)return std::filesystem::path(buffer.data());
#elif defined(__linux__)
    std::error_code error;
    auto executable=std::filesystem::read_symlink("/proc/self/exe",error);
    if(!error)return executable;
#endif
    return {};
}

std::optional<std::filesystem::path> sdkIncludeDirectory() {
    std::vector<std::filesystem::path> candidates;
    if (const char* configured=std::getenv("NOQERI_INCLUDE_DIR");configured&&*configured)
        candidates.emplace_back(configured);
    if (const char* sdk=std::getenv("NOQERI_SDK_ROOT");sdk&&*sdk)
        candidates.emplace_back(std::filesystem::path(sdk)/"include");

    const auto executable=runningExecutable();
    if(!executable.empty()) {
        const auto directory=executable.parent_path();
        candidates.emplace_back(directory/"../include");
        // Source-tree builds place the compiler in build*/ and headers in
        // the adjacent Include/ directory.
        candidates.emplace_back(directory/"../Include");
        candidates.emplace_back(directory/"include");
    }
    candidates.emplace_back(std::filesystem::current_path()/"Include");
#if !defined(_WIN32)
    candidates.emplace_back("/usr/local/include");
    candidates.emplace_back("/usr/include");
#endif
    std::error_code ec;
    for(auto candidate:candidates) {
        candidate=std::filesystem::weakly_canonical(candidate,ec);
        if(ec){ec.clear();continue;}
        if(std::filesystem::is_regular_file(candidate/"noqeri/version.hpp",ec))
            return candidate;
        ec.clear();
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> sdkLibrary(const std::string& name) {
    std::vector<std::filesystem::path> directories;
    if(const char* configured=std::getenv("NOQERI_LIBRARY_DIR");configured&&*configured)
        directories.emplace_back(configured);
    if(const char* sdk=std::getenv("NOQERI_SDK_ROOT");sdk&&*sdk)
        directories.emplace_back(std::filesystem::path(sdk)/"lib");
    const auto executable=runningExecutable();
    if(!executable.empty()) {
        directories.emplace_back(executable.parent_path());
        directories.emplace_back(executable.parent_path()/"../lib");
    }
    directories.emplace_back(std::filesystem::current_path()/"build");
    directories.emplace_back(std::filesystem::current_path()/"lib");
#if defined(_WIN32)
    const std::vector<std::string> filenames{name+".lib","lib"+name+".a"};
#else
    const std::vector<std::string> filenames{"lib"+name+".a","lib"+name+".so"};
#endif
    std::error_code ec;
    for(const auto& directory:directories)for(const auto& filename:filenames){
        const auto candidate=directory/filename;
        if(std::filesystem::is_regular_file(candidate,ec))
            return std::filesystem::absolute(candidate);
        ec.clear();
    }
    return std::nullopt;
}
bool appendEmbeddedAssetsImpl(const std::filesystem::path& source,
                          const std::vector<std::filesystem::path>& assets,
                          Diagnostics& d) {
    if(assets.empty())return true;
    std::unordered_set<std::string> names;
    for(const auto& asset:assets){
        const auto name=asset.filename().u8string();
        if(name.empty()||!names.insert(name).second){
            d.error("NQR-L5302",{},"duplicate or empty embedded asset basename: "+name,"use distinct asset filenames");
            return false;
        }
    }
    std::vector<std::uint64_t> sizes;
    std::ofstream out(source,std::ios::binary|std::ios::app);
    if(!out){d.error("NQR-L5300",{},"cannot append embedded assets to generated source","choose a writable build output directory");return false;}
    out<<"\n#include <stddef.h>\n#include <stdint.h>\n"
        <<"#if defined(__ELF__) && defined(__has_attribute)\n"
        <<"#if __has_attribute(retain)\n#define NQ_EMBED_USED __attribute__((used,retain))\n#endif\n#endif\n"
        <<"#ifndef NQ_EMBED_USED\n#if defined(__GNUC__) || defined(__clang__)\n#define NQ_EMBED_USED __attribute__((used))\n#else\n#define NQ_EMBED_USED\n#endif\n#endif\n"
        <<"#if defined(_MSC_VER)\n#if defined(_M_IX86)\n#pragma comment(linker, \"/include:_nq_embedded_asset_lookup\")\n#else\n#pragma comment(linker, \"/include:nq_embedded_asset_lookup\")\n#endif\n#endif\n"
        <<"struct nq_embedded_asset_record { const char* name; const unsigned char* data; size_t size; };\n"
        <<"#ifdef __cplusplus\nextern \"C\" {\n#endif\n";
    for(std::size_t index=0;index<assets.size();++index){
        std::ifstream in(assets[index],std::ios::binary|std::ios::ate);
        if(!in){d.error("NQR-L5301",{},"embedded asset cannot be opened: "+assets[index].string(),"provide a readable .nqnx or model asset path");return false;}
        const auto end=in.tellg();
        if(end<0||static_cast<std::uint64_t>(end)>256u*1024u*1024u){d.error("NQR-L5302",{},"embedded asset exceeds the 256 MiB compiler limit: "+assets[index].string(),"use an external model file or split the asset");return false;}
        sizes.push_back(static_cast<std::uint64_t>(end));
        in.seekg(0);
        out<<"NQ_EMBED_USED const unsigned char nq_embedded_asset_"<<index<<"[] = {\n";
        std::uint64_t offset=0; unsigned char byte=0;
        if(end==0)out<<"0";
        while(in.read(reinterpret_cast<char*>(&byte),1)){
            if((offset++%16u)==0)out<<"  ";
            out<<"0x"<<std::hex<<std::setw(2)<<std::setfill('0')<<static_cast<unsigned>(byte)<<std::dec;
            if(offset<static_cast<std::uint64_t>(end))out<<", ";
            if((offset%16u)==0)out<<"\n";
        }
        out<<"\n};\nNQ_EMBED_USED const size_t nq_embedded_asset_"<<index<<"_size = "<<static_cast<std::uint64_t>(end)<<";\n";
        if(!in.eof()||offset!=sizes.back()){d.error("NQR-L5303",{},"failed while reading embedded asset: "+assets[index].string());return false;}
    }
    out<<"NQ_EMBED_USED const struct nq_embedded_asset_record nq_embedded_assets[] = {\n";
    for(std::size_t index=0;index<assets.size();++index){
        out<<"  { \"";
        // Fixed-width octal escapes preserve arbitrary UTF-8 filename bytes,
        // including quotes, backslashes and adjacent hexadecimal digits.
        for(unsigned char ch:assets[index].filename().u8string())
            out<<"\\"<<std::oct<<std::setw(3)<<std::setfill('0')<<static_cast<unsigned>(ch)<<std::dec;
        out<<"\", nq_embedded_asset_"<<index<<", "<<sizes[index]<<" },\n";
    }
    out<<"};\nNQ_EMBED_USED const size_t nq_embedded_asset_count = "<<assets.size()<<";\n"
        <<"NQ_EMBED_USED const struct nq_embedded_asset_record* nq_embedded_asset_lookup(const char* name) {\n"
        <<"  if(!name) return (const struct nq_embedded_asset_record*)0;\n"
        <<"  for(size_t i=0;i<nq_embedded_asset_count;++i) { const char* a=nq_embedded_assets[i].name; const char* b=name; while(*a&&*b&&*a==*b){++a;++b;} if(!*a&&!*b) return &nq_embedded_assets[i]; } return (const struct nq_embedded_asset_record*)0;\n}\n"
        <<"#ifdef __cplusplus\n}\n#endif\n";
    return out.good();
}
}
bool appendEmbeddedAssets(const std::filesystem::path& source,
                          const std::vector<std::filesystem::path>& assets,Diagnostics& d){
    return appendEmbeddedAssetsImpl(source,assets,d);
}
const char* isaName(Isa isa) {
    switch (isa) {
        case Isa::SSE2: return "sse2";
        case Isa::SSE42: return "sse4.2";
        case Isa::AVX2: return "avx2";
        case Isa::AVX512: return "avx512";
        case Isa::AVX10: return "avx10";
        case Isa::NEON: return "neon";
        case Isa::SVE: return "sve";
        case Isa::SVE2: return "sve2";
        case Isa::RVV: return "rvv";
        case Isa::CUDA: return "cuda";
        default: return "generic";
    }
}
std::optional<Isa> parseIsa(const std::string& n) {
    if (n=="generic") return Isa::Generic;
    if (n=="sse2") return Isa::SSE2;
    if (n=="sse4.2"||n=="sse42") return Isa::SSE42;
    if (n=="avx2"||n=="avx2+fma"||n=="avx2-fma") return Isa::AVX2;
    if (n=="avx-512"||n=="avx512") return Isa::AVX512;
    if (n=="avx10"||n=="avx10.1") return Isa::AVX10;
    if (n=="neon"||n=="arm-neon") return Isa::NEON;
    if (n=="sve"||n=="arm-sve") return Isa::SVE;
    if (n=="sve2"||n=="arm-sve2") return Isa::SVE2;
    if (n=="rvv"||n=="riscv-rvv") return Isa::RVV;
    if (n=="cuda") return Isa::CUDA;
    return std::nullopt;
}
bool hostSupportsIsa(Isa isa) {
    if (isa==Isa::Generic) return true;
    if (const char* overrideValue=std::getenv("NOQERI_ASSUME_ISA");
        overrideValue&&std::string(overrideValue)=="1") return true;
    const auto features=compute::detail::cpuFeatures();
    switch (isa) {
        case Isa::SSE2:return (features&NQ_COMPUTE_SSE2)!=0;
        case Isa::SSE42:return (features&NQ_COMPUTE_SSE42)!=0;
        case Isa::AVX2:return (features&NQ_COMPUTE_AVX2)!=0;
        case Isa::AVX512:return (features&NQ_COMPUTE_AVX512F)!=0;
        case Isa::AVX10:return (features&NQ_COMPUTE_AVX10)!=0;
        case Isa::NEON:return (features&NQ_COMPUTE_NEON)!=0;
        case Isa::SVE:return (features&NQ_COMPUTE_SVE)!=0;
        case Isa::SVE2:return (features&NQ_COMPUTE_SVE2)!=0;
        case Isa::RVV:return (features&NQ_COMPUTE_RVV)!=0;
        case Isa::CUDA:
            return executableOnPath(configuredTool("NOQERI_CUDA","nvcc").c_str());
        case Isa::Generic:
            return true;
    }
    return false;
}

namespace {
bool sameInstruction(const NirInstruction& a,const NirInstruction& b) {
    return a.op==b.op&&a.dest==b.dest&&a.type==b.type&&a.text==b.text&&
           a.literal==b.literal&&a.args==b.args&&a.target==b.target&&
           a.width==b.width&&a.isVolatile==b.isVolatile;
}
bool sameFunctionBody(const NirFunction& a,const NirFunction& b) {
    if(a.params!=b.params||a.paramTypes!=b.paramTypes||a.resultType!=b.resultType||
       a.code.size()!=b.code.size()||a.registerTypes!=b.registerTypes||a.nextReg!=b.nextReg||
       a.isExtern!=b.isExtern||a.isExport!=b.isExport) return false;
    for(std::size_t i=0;i<a.code.size();++i) if(!sameInstruction(a.code[i],b.code[i])) return false;
    return true;
}
std::uint64_t fnv1a(const std::string& value) {
    std::uint64_t hash=1469598103934665603ULL;
    for(unsigned char byte:value){hash^=byte;hash*=1099511628211ULL;}
    return hash;
}
std::string hex64(std::uint64_t value) {
    static constexpr char digits[]="0123456789abcdef";
    std::string result(16,'0');
    for(int i=15;i>=0;--i){result[static_cast<std::size_t>(i)]=digits[value&15u];value>>=4;}
    return result;
}
std::filesystem::path thinLtoCachePath(const std::filesystem::path& output,
                                       const ToolchainOptions& options,
                                       const std::string& compiler) {
    const char* overrideRoot=std::getenv("NOQERI_THINLTO_CACHE_DIR");
    const auto root=(overrideRoot&&*overrideRoot)?std::filesystem::path(overrideRoot):
        (output.parent_path().empty()?std::filesystem::path("."):output.parent_path())/".noqeri-thinlto-cache";
    std::string fingerprint=std::string("noqeri-")+NOQERI_COMPILER_VERSION+
        ":leash-alias-v2:llvm="+compiler+":isa="+isaName(options.isa)+
        ":opt="+std::to_string(static_cast<int>(options.optimization))+
        ":direct="+(options.directLlvm?"1":"0")+":static="+(options.staticLink?"1":"0");
    std::error_code ec;
    if(!compiler.empty()) {
        const auto status=std::filesystem::status(compiler,ec);
        if(!ec&&std::filesystem::is_regular_file(status)) {
            fingerprint += ":size="+std::to_string(static_cast<unsigned long long>(std::filesystem::file_size(compiler,ec)));
            const auto mtime=std::filesystem::last_write_time(compiler,ec).time_since_epoch().count();
            fingerprint += ":mtime="+std::to_string(static_cast<long long>(mtime));
        }
    }
    return root/hex64(fnv1a(fingerprint));
}
}
void LeashArena::allocate(std::size_t bytes) {
    if (bytes > std::numeric_limits<std::size_t>::max()-liveBytes_ || (capacity_ && bytes > capacity_ - liveBytes_)) throw std::overflow_error("Leash arena capacity exceeded");
    liveBytes_ += bytes; ++allocations_;
}
void LeashArena::releaseTo(std::size_t checkpoint) noexcept {
    // A stale or forged checkpoint must never free a live arena.  Scope
    // unwinding is best-effort/noexcept, so fail closed rather than turning a
    // bookkeeping error into an unexpected release of every allocation.
    if (checkpoint>liveBytes_) return;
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
    std::vector<NirFunction> uniqueFunctions;
    uniqueFunctions.reserve(program.functions.size());
    std::unordered_map<std::string,std::size_t> seen;
    for (auto& fn : program.functions) {
        if (fn.isExtern) {
            uniqueFunctions.push_back(std::move(fn));
            continue;
        }
        if (!fn.genericParams.empty()) {
            diagnostics.error("NQR-K5206",{},"Etch received an unspecialized generic function '"+fn.name+"'",
                              "monomorphize generic calls before invoking the AOT backend");
            continue;
        }
        const std::string original=fn.name;
        std::string specialized=original;
        if (isa!=Isa::Generic && original.find("__etch_")==std::string::npos)
            specialized += "__etch_" + std::string(isaName(isa));
        const auto duplicate=seen.find(original);
        if(duplicate!=seen.end()) {
            // A package graph can carry the same monomorphized Etch instance
            // from two Stashes. Identical bodies are one specialization, not
            // two strong definitions. Conflicting bodies are rejected rather
            // than silently selecting whichever module was visited first.
            if(!sameFunctionBody(uniqueFunctions[duplicate->second],fn))
                diagnostics.error("NQR-K5207",{},"conflicting Etch instantiations for '"+original+"'",
                                  "keep one canonical generic definition or change the specialization name");
            continue;
        }
        seen.emplace(original,uniqueFunctions.size());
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
        uniqueFunctions.push_back(std::move(fn));
    }
    if(diagnostics.hasErrors()) return false;
    program.functions=std::move(uniqueFunctions);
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
                if(function->isExtern)externs_.insert(function->name);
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
            return binary->op==TokenKind::Equal?left:(binary->op==TokenKind::EqualEqual?typeFromName("bool"):left);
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
            if (name=="threadSpawn"||name=="thread_spawn"||name=="thread.spawn"||
                name=="threadDetach"||name=="thread_detach"||name=="thread.detach"||
                name=="taskSpawn"||name=="task.spawn"||
                name=="swarmDispatch"||name=="swarm.dispatch"||name=="nq_swarm_dispatch") {
                if(externs_.count(name)&&!allowUnsafe_&&!unsafeDepth_)
                    diagnostics_.error("NQR-R4301",call->span,
                        "raw thread entry/context transfer requires an explicit unsafe block",
                        "use a checked task API with Send/Sync values, or isolate the raw thread ABI call in unsafe { ... }");
                checkBoundary(*call,"Send",false);
            } else if (name=="threadShare"||name=="thread_share"||name=="thread.share")
                checkBoundary(*call,"Sync",true);
            auto it=returns_.find(name);return it==returns_.end()?Type{}:it->second;
        }
        if (auto record=std::dynamic_pointer_cast<AnonymousRecordExpr>(expression)) {
            for (const auto& field:record->fields) expression_(field.initializer);
        }
        if (auto cond=std::dynamic_pointer_cast<ConditionalExpr>(expression)) {
            expression_(cond->condition);
            auto a=expression_(cond->thenExpr);
            expression_(cond->elseExpr);
            return a;
        }
        if (auto comp=std::dynamic_pointer_cast<ComprehensionExpr>(expression)) {
            expression_(comp->source);expression_(comp->filter);expression_(comp->body);
            Type l;l.kind=TypeKind::List;l.element=std::make_shared<Type>(comp->elementType);
            return l;
        }
        return {};
    }

    Type expression_(const ExprPtr& value) { return expression(value); }

    void checkBoundary(const CallExpr& call,const char* trait,bool sync) {
        for (const auto& argument:call.args) {
            if(auto lambda=std::dynamic_pointer_cast<LambdaExpr>(argument)) {
                std::unordered_set<std::string> captures;
                collectCaptures(lambda->body,lambda->parameter,captures);
                if(!captures.empty()&&!allowUnsafe_&&!unsafeDepth_)
                    diagnostics_.error("NQR-R4304",lambda->span,
                        "thread task captures local state and cannot establish an ownership transfer",
                        "move an owned Send value into the task, pass a synchronised handle, or isolate the capture in unsafe { ... }");
                // A closure with captures has no implicit Send/Sync ABI. Do
                // not let the structural empty type below produce a less
                // actionable duplicate diagnostic.
                continue;
            }
            const Type type=expression_(argument);
            const auto inferred=traits_->infer(type);
            const bool safe=sync?inferred.sync:inferred.send;
            if (!safe&&!allowUnsafe_&&!unsafeDepth_)
                diagnostics_.error(sync?"NQR-R4303":"NQR-R4302",call.span,
                    std::string("thread boundary requires ")+trait+"; argument type '"+type.name()+"' is not eligible",
                    "move an owned Send value, share a Sync value through an atomic/synchronised API, or use an explicit unsafe block");
        }
    }

    void collectCaptures(const ExprPtr& value,const std::string& parameter,
                         std::unordered_set<std::string>& captures) const {
        if(!value)return;
        if(auto name=std::dynamic_pointer_cast<NameExpr>(value)) {
            if(name->name!=parameter)captures.insert(name->name);
            return;
        }
        if(auto unary=std::dynamic_pointer_cast<UnaryExpr>(value)) { collectCaptures(unary->operand,parameter,captures);return; }
        if(auto binary=std::dynamic_pointer_cast<BinaryExpr>(value)) { collectCaptures(binary->left,parameter,captures);collectCaptures(binary->right,parameter,captures);return; }
        if(auto call=std::dynamic_pointer_cast<CallExpr>(value)) { collectCaptures(call->callee,parameter,captures);for(const auto& arg:call->args)collectCaptures(arg,parameter,captures);return; }
        if(auto cast=std::dynamic_pointer_cast<CastExpr>(value)) { collectCaptures(cast->value,parameter,captures);return; }
        if(auto index=std::dynamic_pointer_cast<IndexExpr>(value)) { collectCaptures(index->object,parameter,captures);collectCaptures(index->index,parameter,captures);return; }
        if(auto member=std::dynamic_pointer_cast<MemberExpr>(value)) { collectCaptures(member->object,parameter,captures);return; }
        if(auto array=std::dynamic_pointer_cast<ArrayExpr>(value)) { for(const auto& item:array->elements)collectCaptures(item,parameter,captures);return; }
        if(auto record=std::dynamic_pointer_cast<AnonymousRecordExpr>(value)) { for(const auto& field:record->fields)collectCaptures(field.initializer,parameter,captures);return; }
        if(auto interpolation=std::dynamic_pointer_cast<InterpolatedStringExpr>(value)) { for(const auto& part:interpolation->parts)collectCaptures(part,parameter,captures);return; }
        if(auto cond=std::dynamic_pointer_cast<ConditionalExpr>(value)) { collectCaptures(cond->condition,parameter,captures);collectCaptures(cond->thenExpr,parameter,captures);collectCaptures(cond->elseExpr,parameter,captures);return; }
        if(auto comp=std::dynamic_pointer_cast<ComprehensionExpr>(value)) { collectCaptures(comp->source,parameter,captures);if(comp->varName!=parameter){collectCaptures(comp->filter,parameter,captures);collectCaptures(comp->body,parameter,captures);}return; }
        if(auto nested=std::dynamic_pointer_cast<LambdaExpr>(value)) { collectCaptures(nested->body,nested->parameter,captures); }
    }

    void statement(const StmtPtr& stmt) {
        if (!stmt) return;
        if (auto let=std::dynamic_pointer_cast<LetStmt>(stmt)) { env_[let->name]=let->annotation?typeFromName(*let->annotation):expression_(let->initializer); return; }
        if (auto expressionStatement=std::dynamic_pointer_cast<ExprStmt>(stmt)) { expression_(expressionStatement->expr); return; }
        if (auto result=std::dynamic_pointer_cast<ReturnStmt>(stmt)) { expression_(result->value); return; }
        if (auto thrown=std::dynamic_pointer_cast<ThrowStmt>(stmt)) { expression_(thrown->value); return; }
        if (auto def=std::dynamic_pointer_cast<DeferStmt>(stmt)) { statement(def->action); return; }
        if (auto block=std::dynamic_pointer_cast<BlockStmt>(stmt)) {
            const auto saved=env_;if(block->isUnsafe)++unsafeDepth_;
            for (const auto& child:block->statements) statement(child);
            if(block->isUnsafe)--unsafeDepth_;
            env_=saved;
            return;
        }
        if (auto branch=std::dynamic_pointer_cast<IfStmt>(stmt)) { expression_(branch->condition);this->statement(branch->thenBranch);this->statement(branch->elseBranch);return; }
        if (auto loop=std::dynamic_pointer_cast<WhileStmt>(stmt)) { expression_(loop->condition);this->statement(loop->body);return; }
    }

    const Program& program_;Diagnostics& diagnostics_;bool allowUnsafe_=false;std::size_t unsafeDepth_=0;
    ThreadTraitInference::Records records_;std::unordered_map<std::string,Type> returns_,env_;
    std::unordered_set<std::string> externs_;
    std::unique_ptr<ThreadTraitInference> traits_;
};
} // namespace

bool SendSyncChecker::check(const Program& program,Diagnostics& diagnostics,bool allowUnsafe) const {
    const auto before=diagnostics.items().size();
    ThreadBoundaryChecker(program,diagnostics,allowUnsafe).run();
    return diagnostics.items().size()==before;
}

bool CheckedIrEvaluator::validate(const NirProgram& program, Diagnostics& d, std::size_t* count, std::size_t jobs) const {
    for(const auto& kernel:program.computeKernels){
        std::string error;
        if(!compute::Validator{}.validate(kernel,error)){
            d.error("NQR-I4501",{},"invalid NIR Compute kernel '"+kernel.name+"': "+error,
                    "repair the compute lowering before selecting a CPU or GPU target");
            return false;
        }
    }
    std::atomic<std::size_t> checked{0};
    const auto resolvedType=[&](const Type& type, const auto& self)->bool {
        if(type.kind==TypeKind::Unknown||type.kind==TypeKind::Generic)return false;
        if(type.kind==TypeKind::Pointer)
            return type.pointee&&self(*type.pointee,self);
        if(type.kind==TypeKind::Array||type.kind==TypeKind::Slice||type.kind==TypeKind::List)
            return type.element&&self(*type.element,self);
        return true;
    };
    auto validateFn=[&](const NirFunction& fn, Diagnostics& localDiag) {
        std::size_t localChecked=0;
        for (std::size_t pc=0;pc<fn.code.size();++pc) {
            const auto& i=fn.code[pc]; ++localChecked;
            if ((i.op==NirOp::Jump || i.op==NirOp::JumpIfFalse) && i.target>=fn.code.size())
                localDiag.error("NQR-I4401",{},"checked IR jump target is outside the function","regenerate NIR before optimization");
            if (i.dest && *i.dest>=fn.nextReg) localDiag.error("NQR-I4402",{},"checked IR destination register is outside the function","repair the lowering contract");
            for (Reg r:i.args) if (r>=fn.nextReg) localDiag.error("NQR-I4402",{},"checked IR uses an undefined register","the lowering pass produced malformed NIR");
            // Compiler-produced NIR always carries a complete register type
            // table.  Keep hand-authored opaque IR fixtures compatible, but
            // reject missing or unresolved entries once a table is present.
            if(!fn.registerTypes.empty()) {
                if(i.dest && *i.dest>=fn.registerTypes.size())
                    localDiag.error("NQR-I4408",{},"checked IR destination has no register type entry","rebuild NIR with a type for every produced value");
                for(Reg r:i.args) if(r>=fn.registerTypes.size())
                    localDiag.error("NQR-I4408",{},"checked IR operand has no register type entry","rebuild NIR with a type for every operand");
                if(i.dest && *i.dest<fn.registerTypes.size() &&
                   !resolvedType(fn.registerTypes[*i.dest],resolvedType))
                    localDiag.error("NQR-I4409",{},"checked IR value in '"+fn.name+"' at pc "+std::to_string(pc)+" has unresolved type "+fn.registerTypes[*i.dest].name(),"resolve all generic and aggregate element types before lowering");
                for(Reg r:i.args) if(r<fn.registerTypes.size() &&
                   !resolvedType(fn.registerTypes[r],resolvedType))
                    localDiag.error("NQR-I4409",{},"checked IR operand in '"+fn.name+"' at pc "+std::to_string(pc)+" has unresolved type "+fn.registerTypes[r].name(),"resolve all generic and aggregate element types before lowering");
            }
            if (i.dest && *i.dest<fn.registerTypes.size() &&
                fn.registerTypes[*i.dest].kind==TypeKind::Unknown)
                localDiag.error("NQR-I4407",{},"checked IR value in '"+fn.name+"' at pc "+std::to_string(pc)+" is unresolved",
                        "add an explicit type annotation or resolve the generic before lowering to an executable backend");
            if (i.op==NirOp::CheckBounds && i.args.size()!=2) localDiag.error("NQR-I4403",{},"checked bounds instruction requires index and length","repair the lowering contract");
            if ((i.op==NirOp::LoadMemory || i.op==NirOp::StoreMemory) && i.width==0) localDiag.error("NQR-I4404",{},"checked IR memory access has zero width","use a typed non-zero memory width");
            if ((i.op==NirOp::AtomicLoad || i.op==NirOp::AtomicStore || i.op==NirOp::AtomicExchange || i.op==NirOp::AtomicCompareExchange) &&
                (i.width!=1 && i.width!=2 && i.width!=4 && i.width!=8))
                localDiag.error("NQR-I4410",{},"checked IR atomic access has an unsupported width","use a naturally sized 1, 2, 4 or 8 byte atomic access");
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
                case NirOp::Call:
                case NirOp::EffectCall: valid=i.dest.has_value(); break;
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
            if(!valid) localDiag.error("NQR-I4405",{},"checked IR instruction has an invalid operand shape","repair the lowering contract before invoking an AOT backend");
        }
        checked.fetch_add(localChecked,std::memory_order_relaxed);
        const auto n=fn.code.size();
        if(!n)return;
        std::vector<std::vector<std::size_t>> predecessors(n);
        auto edge=[&](std::size_t from,std::size_t to){if(to<n)predecessors[to].push_back(from);};
        for(std::size_t pc=0;pc<n;++pc){
            const auto& in=fn.code[pc];
            if(in.op==NirOp::Jump)edge(pc,in.target);
            else if(in.op==NirOp::JumpIfFalse){edge(pc,in.target);if(pc+1<n)edge(pc,pc+1);}
            else if(in.op!=NirOp::Return&&in.op!=NirOp::Throw&&pc+1<n)edge(pc,pc+1);
        }
        const std::size_t words=(static_cast<std::size_t>(fn.nextReg)+63u)/64u;
        if(words>0){
            std::vector<std::uint64_t> incomingFlat(n*words,0);
            std::vector<std::uint64_t> outgoingFlat(n*words,~std::uint64_t{0});
            const unsigned rem=static_cast<unsigned>(fn.nextReg%64u);
            const std::uint64_t tailMask=rem?((std::uint64_t{1}<<rem)-1u):~std::uint64_t{0};
            for(std::size_t pc=1;pc<n;++pc)outgoingFlat[pc*words+(words-1)]&=tailMask;
            std::fill(outgoingFlat.begin(),outgoingFlat.begin()+words,0);
            std::vector<bool> reachable(n,false);reachable[0]=true;
            std::vector<std::uint64_t> next(words,0);
            bool changed=true;
            for(std::size_t iteration=0;changed&&iteration<=n+1;++iteration){
                changed=false;
                for(std::size_t pc=0;pc<n;++pc){
                    if(pc!=0&&predecessors[pc].empty())continue;
                    if(pc==0){
                        std::fill(next.begin(),next.end(),0);
                    }else{
                        const std::size_t firstPred=predecessors[pc].front()*words;
                        std::copy(outgoingFlat.begin()+firstPred,outgoingFlat.begin()+firstPred+words,next.begin());
                        for(std::size_t p=1;p<predecessors[pc].size();++p){
                            const std::size_t predOff=predecessors[pc][p]*words;
                            for(std::size_t w=0;w<words;++w)next[w]&=outgoingFlat[predOff+w];
                        }
                    }
                    const std::size_t inOff=pc*words;
                    bool inDiff=false;
                    for(std::size_t w=0;w<words;++w){
                        if(incomingFlat[inOff+w]!=next[w]){incomingFlat[inOff+w]=next[w];inDiff=true;}
                    }
                    if(inDiff)changed=true;
                    reachable[pc]=true;
                    if(fn.code[pc].dest){
                        const Reg dr=*fn.code[pc].dest;
                        if(dr<fn.nextReg)next[dr/64u]|=(std::uint64_t{1}<<(dr%64u));
                    }
                    bool outDiff=false;
                    for(std::size_t w=0;w<words;++w){
                        if(outgoingFlat[inOff+w]!=next[w]){outgoingFlat[inOff+w]=next[w];outDiff=true;}
                    }
                    if(outDiff)changed=true;
                }
            }
            for(std::size_t pc=0;pc<n;++pc){
                if(!reachable[pc])continue;
                const std::size_t inOff=pc*words;
                for(const auto reg:fn.code[pc].args){
                    const bool defined=(reg<fn.nextReg)&&((incomingFlat[inOff+(reg/64u)]>>(reg%64u))&1u)!=0;
                    if(!defined)
                        localDiag.error("NQR-I4406",{},"checked IR reads a register before it is definitely defined",
                                "define the value on every control-flow path before using it");
                }
            }
        }
    };
    validateFn(program.entry, d);
    const std::size_t fnCount=program.functions.size();
    if(fnCount<8||jobs==1){
        for(const auto& fn:program.functions) validateFn(fn, d);
    }else{
        std::size_t workers=jobs;
        if(workers==0){
            const unsigned hw=std::thread::hardware_concurrency();
            workers=hw>0?static_cast<std::size_t>(hw):1;
        }
        workers=std::min<std::size_t>(workers,fnCount);
        if(workers<=1){
            for(const auto& fn:program.functions) validateFn(fn, d);
        }else{
            std::vector<Diagnostics> perFnDiag(fnCount);
            std::atomic<std::size_t> nextIdx{0};
            std::vector<std::thread> threads;
            threads.reserve(workers-1);
            auto worker=[&](){
                for(;;){
                    const std::size_t idx=nextIdx.fetch_add(1,std::memory_order_relaxed);
                    if(idx>=fnCount)break;
                    validateFn(program.functions[idx],perFnDiag[idx]);
                }
            };
            for(std::size_t w=1;w<workers;++w)threads.emplace_back(worker);
            worker();
            for(auto& t:threads)t.join();
            for(const auto& pd:perFnDiag)d.merge(pd);
        }
    }
    if (count) *count=checked.load(std::memory_order_relaxed);
    return !d.hasErrors();
}

bool LeashVerifier::validate(const NirProgram& program, Diagnostics& d, std::size_t jobs) const {
    std::unordered_map<std::string,const NirFunction*> functions;
    functions.reserve(program.functions.size());
    for(const auto& fn:program.functions) functions.emplace(fn.name,&fn);
    auto verify=[&](const NirFunction& fn, Diagnostics& localDiag) {
        const std::size_t invalid=fn.code.size();
        std::vector<std::size_t> stackRoot(fn.nextReg,invalid);
        std::vector<std::size_t> directStackRoot(fn.nextReg,invalid);
        std::unordered_map<std::string,std::size_t> localRoot;
        localRoot.reserve(fn.code.size());
        auto root=[&](Reg r)->std::size_t { return r<stackRoot.size()?stackRoot[r]:invalid; };
        auto directRoot=[&](Reg r)->std::size_t { return r<directStackRoot.size()?directStackRoot[r]:invalid; };
        auto propagate=[&](const NirInstruction& in) {
            if(!in.dest||*in.dest>=stackRoot.size()) return;
            std::size_t value=invalid;
            std::size_t directValue=invalid;
            if(in.op==NirOp::StackAlloc||in.op==NirOp::AddressOf) {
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
                if(it!=localRoot.end()) directValue=it->second;
            }
            stackRoot[*in.dest]=value;
            directStackRoot[*in.dest]=directValue;
        };
        for(const auto& in:fn.code) {
            if(in.op==NirOp::StackAlloc&&in.width==0)
                localDiag.error("NQR-L5401",{},"Leash rejected a zero-sized stack allocation","use a non-empty value or remove the allocation");
            if(in.op==NirOp::Return&&!in.args.empty()&&directRoot(in.args.front())!=invalid) {
                TypeKind retKind=fn.resultType.kind;
                if(retKind==TypeKind::Unknown&&in.args.front()<fn.registerTypes.size())
                    retKind=fn.registerTypes[in.args.front()].kind;
                if(retKind==TypeKind::Pointer||retKind==TypeKind::Slice||retKind==TypeKind::Unknown)
                    localDiag.error("NQR-L5402",{},"cannot return a pointer or slice backed by function-local storage","return owned data or borrow storage supplied by the caller");
            }
            if(in.op==NirOp::StoreMemory&&in.args.size()==2&&directRoot(in.args[1])!=invalid&&root(in.args[0])==invalid) {
                TypeKind destPointeeKind=in.type.kind;
                if(destPointeeKind==TypeKind::Unknown&&in.args[0]<fn.registerTypes.size()){
                    const Type& destType=fn.registerTypes[in.args[0]];
                    if(destType.kind==TypeKind::Pointer&&destType.pointee)
                        destPointeeKind=destType.pointee->kind;
                }
                if(destPointeeKind==TypeKind::Pointer||destPointeeKind==TypeKind::Slice||destPointeeKind==TypeKind::Unknown) {
                    localDiag.error("NQR-L5404",{},"cannot store pointer derived from function-local storage into external/caller memory in '"+fn.name+"'",
                            "copy owned data or allocate in a caller-provided arena instead");
                }
            }
            if(in.op==NirOp::Store && !in.args.empty()) localRoot[in.text]=root(in.args.front());
            if(in.op==NirOp::Call||in.op==NirOp::EffectCall) {
                const auto callee=functions.find(in.text);
                for(const auto arg:in.args) if(root(arg)!=invalid) {
                    const bool trustedRuntimeCall=in.text.rfind("nq",0)==0;
                    const bool trustedBorrowPrimitive=in.text.rfind("result_",0)==0 ||
                        in.text.rfind("typed_result_",0)==0 ||
                        in.text.rfind("outcome_",0)==0 ||
                        in.text.rfind("error_",0)==0;
                    const bool checkedCallee=trustedRuntimeCall || trustedBorrowPrimitive || callee!=functions.end();
                    if(!checkedCallee)
                        localDiag.error("NQR-L5403",{},"cannot pass function-local storage to a call that may outlive its Leash scope",
                                "return owned data, pass caller-owned storage, or keep the operation inside the local scope");
                }
            }
            propagate(in);
        }
    };
    verify(program.entry, d);
    const std::size_t fnCount=program.functions.size();
    if(fnCount<8||jobs==1){
        for(const auto& fn:program.functions) verify(fn, d);
    }else{
        std::size_t workers=jobs;
        if(workers==0){
            const unsigned hw=std::thread::hardware_concurrency();
            workers=hw>0?static_cast<std::size_t>(hw):1;
        }
        workers=std::min<std::size_t>(workers,fnCount);
        if(workers<=1){
            for(const auto& fn:program.functions) verify(fn, d);
        }else{
            std::vector<Diagnostics> perFnDiag(fnCount);
            std::atomic<std::size_t> nextIdx{0};
            std::vector<std::thread> threads;
            threads.reserve(workers-1);
            auto worker=[&](){
                for(;;){
                    const std::size_t idx=nextIdx.fetch_add(1,std::memory_order_relaxed);
                    if(idx>=fnCount)break;
                    verify(program.functions[idx],perFnDiag[idx]);
                }
            };
            for(std::size_t w=1;w<workers;++w)threads.emplace_back(worker);
            worker();
            for(auto& t:threads)t.join();
            for(const auto& pd:perFnDiag)d.merge(pd);
        }
    }
    return !d.hasErrors();
}

bool UnifiedAotBackend::emit(const NirProgram& program, const std::filesystem::path& output,
                             const ToolchainOptions& options, Diagnostics& d) const {
    if(options.directLlvm&&!options.embeddedAssets.empty()){
        d.error("NQR-K5212",{},"direct LLVM cannot embed binary assets in this release","use the portable LLVM C bridge or embed the asset through an external runtime provider");
        return false;
    }
    if(!program.entry.partitions.empty()){
        d.error("NQR-PGAS301",{},"LLVM AOT does not yet lower @partition arrays to remote addresses; refusing local execution",
                "select a distributed backend or remove the @partition attribute");
        return false;
    }
    for(const auto& fn:program.functions)if(!fn.partitions.empty()){
        d.error("NQR-PGAS301",{},"LLVM AOT does not yet lower @partition arrays to remote addresses; refusing local execution",
                "select a distributed backend or remove the @partition attribute");
        return false;
    }
    const bool cuda=options.isa==Isa::CUDA;
    if (cuda) {
        const auto compiler=configuredTool("NOQERI_CUDA","nvcc");
        if (!executableOnPath(compiler.c_str())) {
            d.error("NQR-K5201",{},"CUDA AOT requires nvcc, which is not available in this host build","install nvcc or select a CPU ISA");
            return false;
        }
    }
    if(options.isa!=Isa::Generic&&options.isa!=Isa::CUDA&&!hostSupportsIsa(options.isa)) {
        d.error("NQR-K5208",{},"selected Etch ISA '"+std::string(isaName(options.isa))+"' is not supported by this host",
                "select --isa=generic or a host-supported profile; use NOQERI_ASSUME_ISA=1 only in a target-matched deployment");
        return false;
    }
    if(!options.skipValidation){
        CheckedIrEvaluator checked; if (!checked.validate(program,d)) return false;
    }
    if(output.empty()) { d.error("NQR-K5200",{},"LLVM AOT output path is empty","provide an executable, object, assembly or LLVM IR output path"); return false; }
    std::error_code mkdirError;
    if(!output.parent_path().empty()) std::filesystem::create_directories(output.parent_path(),mkdirError);
    if(mkdirError) { d.error("NQR-K5200",{},"cannot create LLVM AOT output directory: "+mkdirError.message()); return false; }
    // Reuse the checked C bridge as the portable source of truth, then ask
    // clang to produce LLVM IR. This keeps interpreter, C and LLVM semantics aligned.
    const auto lowerStart=std::chrono::steady_clock::now();
    const auto report=[&](const char* stage,std::chrono::steady_clock::time_point start){if(options.timePasses)std::cerr<<"[noqeri-time] "<<stage<<"="<<std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count()/1000.0<<"ms\n";};
    std::string c=output.string()+(cuda?".etch.cu":".etch.ll");
    if(!cuda){
        std::string ir,error;
        if(detail::DirectLlvm{}.emit(program,ir,error)){
            std::ofstream stream(c,std::ios::binary);
            stream<<ir;stream.close();
            if(!stream){d.error("NQR-K5205",{},"cannot write direct LLVM input");return false;}
        }else if(!options.directLlvm && !options.sourcePath.empty()){
            std::filesystem::path selfhostBin;
            for(const char* cand:{"build-selfhost-native/noqeri-stage4-native","build-selfhost-native/noqeri","build-selfhost-native/noqeri-stage4-native.exe","build-selfhost-native/noqeri.exe"}){
                if(std::filesystem::is_regular_file(cand)){selfhostBin=cand;break;}
            }
            if(selfhostBin.empty()){
                d.error("NQR-K5204",{},"direct LLVM cannot lower "+error,"run scripts/bootstrap-native.sh or use selfhost `noqeri build-exe --backend=llvm`");
                return false;
            }
            c=output.string()+".etch.c";
            const auto proc=ProcessRunner{}.run(selfhostBin,{"emit-c",options.sourcePath.string(),c},d);
            if(!proc.launched||proc.exitCode!=0){
                d.error("NQR-K5204",{},"direct LLVM cannot lower "+error+" and selfhost emit-c fallback failed");
                return false;
            }
        }else{
            d.error("NQR-K5204",{},"direct LLVM cannot lower "+error,"use selfhost `noqeri build-exe --backend=llvm`");
            return false;
        }
    }else {
        d.error("NQR-C8201",{},"CUDA C11 bridge retired from C++");return false;
    }
    report("llvm_direct_lowering",lowerStart);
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
    if(options.directLlvm) args.emplace_back("-Wno-override-module");
    // Benchmark harnesses provide the process entry point themselves and call
    // the stable noqeri_entry ABI. Keep ordinary AOT executables unchanged,
    // but allow generated C/assembly to be linked into that harness without
    // a duplicate main symbol.
    if(!options.directLlvm) args.emplace_back("-Dmain=noqeri_generated_main");
    if(!options.directLlvm) {
        if(const auto include=sdkIncludeDirectory()) {
            args.emplace_back("-I");
            args.push_back(include->string());
        }
    }
    if(options.freestanding && !cuda){
        args.emplace_back("-ffreestanding");
        args.emplace_back("-fno-stack-protector");
#if defined(__x86_64__) || defined(_M_X64)
        args.emplace_back("-mno-red-zone");
#endif
    }
    if (options.isa==Isa::SSE2) args.emplace_back("-msse2");
    else if (options.isa==Isa::SSE42) args.emplace_back("-msse4.2");
    else if (options.isa==Isa::AVX2) {
        args.emplace_back("-mavx2");
        if ((compute::detail::cpuFeatures()&NQ_COMPUTE_FMA)!=0 ||
            (std::getenv("NOQERI_ASSUME_ISA")&&std::string(std::getenv("NOQERI_ASSUME_ISA"))=="1"))
            args.emplace_back("-mfma");
    }
    else if (options.isa==Isa::AVX512) args.emplace_back("-mavx512f");
    else if (options.isa==Isa::AVX10) args.emplace_back("-mavx10.1-512");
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
    else if (options.isa==Isa::SVE) {
#if defined(__aarch64__) || defined(_M_ARM64)
        args.emplace_back("-march=armv8.2-a+sve");
#else
        std::error_code ec;std::filesystem::remove(c,ec);
        d.error("NQR-K5203",{},"ARM SVE requires an AArch64 host in the current AOT driver","choose a host-compatible ISA");return false;
#endif
    }
    else if (options.isa==Isa::SVE2) {
#if defined(__aarch64__) || defined(_M_ARM64)
        args.emplace_back("-march=armv9-a+sve2");
#else
        std::error_code ec;std::filesystem::remove(c,ec);
        d.error("NQR-K5203",{},"ARM SVE2 requires an AArch64 host in the current AOT driver","choose a host-compatible ISA");return false;
#endif
    }
    else if (options.isa==Isa::RVV) {
#if defined(__riscv)
        args.emplace_back("-march=rv64gcv");
#else
        std::error_code ec;std::filesystem::remove(c,ec);
        d.error("NQR-K5203",{},"RISC-V RVV requires a RISC-V host in the current AOT driver","choose a host-compatible ISA");return false;
#endif
    }
    const auto compiler=cuda?configuredTool("NOQERI_CUDA","nvcc"):configuredTool("NOQERI_LLVM","clang");
    if (options.thinLto) args.emplace_back(clangLike(compiler)?"-flto=thin":"-flto");
    // Loom's linker removes unreachable sections; give clang one section per
    // function/data object so unused .stash helpers disappear as well.
    if(!cuda){
        args.emplace_back("-ffunction-sections");args.emplace_back("-fdata-sections");
        args.emplace_back("-fno-unwind-tables");args.emplace_back("-fno-asynchronous-unwind-tables");
        args.emplace_back("-fno-math-errno");
        if(options.optimization==OptimizationLevel::O2||options.optimization==OptimizationLevel::O3||
           options.optimization==OptimizationLevel::Os||options.optimization==OptimizationLevel::Oz)
            args.emplace_back("-fomit-frame-pointer");
        if(options.optimization==OptimizationLevel::O3){
            args.emplace_back("-ftree-vectorize");
            args.emplace_back("-ffp-contract=fast");
        }
        if(options.visibilityHidden)args.emplace_back("-fvisibility=hidden");
        if(!options.thinLto)args.emplace_back("-g0");
    }
    const auto extension=output.extension().string();
    const bool isSharedLib = extension==".so" || extension==".dylib" || extension==".dll";
    const bool isStaticLib = extension==".a";
    const bool executable=extension!=".ll"&&extension!=".s"&&extension!=".o"&&!isSharedLib&&!isStaticLib;
    const auto requiredLibs=(executable||isSharedLib)?PortableCBackend::requiredLibraries(program):std::vector<std::string>{};
    const char* libcEnv=std::getenv("NOQERI_LIBC");
    const bool preferMusl=options.staticLink&&!cuda&&!options.thinLto&&requiredLibs.empty()&&
        !std::getenv("NOQERI_LINKER")&&(!libcEnv||std::string(libcEnv)!="glibc")&&executableOnPath("musl-gcc");
    const bool hasExtraLinks=!options.extraLinkInputs.empty()||!options.extraLinkFlags.empty();
    const bool singleStepLink=executable&&!cuda&&!options.thinLto&&options.embeddedAssets.empty()&&requiredLibs.empty()&&!preferMusl&&!options.freestanding&&!hasExtraLinks;
    const auto objectOutput=output.string()+".loom.o";
    if (extension==".ll") { args.emplace_back("-S");args.emplace_back("-emit-llvm"); }
    else if (extension==".s") {
        if(!options.directLlvm) args.emplace_back("-DNOQERI_NO_MAIN");
        args.emplace_back("-S");
        if (!cuda && !options.thinLto && clangLike(compiler)) args.emplace_back("-fno-addrsig");
    }
    else if (extension==".o" || isStaticLib) {
        if(!options.directLlvm) args.emplace_back("-DNOQERI_NO_MAIN");
        if(isStaticLib) args.emplace_back("-fPIC");
        args.emplace_back("-c");
    }
    else if (isSharedLib) {
        if(!options.directLlvm) args.emplace_back("-DNOQERI_NO_MAIN");
        args.emplace_back("-fPIC");
        args.emplace_back("-shared");
        for(const auto& inp:options.extraLinkInputs) args.push_back(std::filesystem::absolute(inp).string());
        for(const auto& flg:options.extraLinkFlags) args.push_back(flg);
        args.emplace_back("-lm");
        args.emplace_back("-lpthread");
    }
    else if (!singleStepLink) {
        // Emit an object first. Loom owns the final link when runtime libs,
        // ThinLTO, musl static linking, or embedded assets are attached.
        args.emplace_back("-c");
    } else {
        if (options.staticLink) args.emplace_back("-static");
#if defined(__APPLE__)
        args.emplace_back("-Wl,-dead_strip");
#elif !defined(_WIN32)
        if (clangLike(compiler)&&!options.staticLink&&executableOnPath("ld.lld")) args.emplace_back("-fuse-ld=lld");
        args.emplace_back("-Wl,--gc-sections");
        args.emplace_back("-Wl,--as-needed");
        args.emplace_back("-Wl,--strip-debug");
        args.emplace_back("-Wl,--undefined=noqeri_entry");
        if(!options.mapFile.empty()) args.emplace_back("-Wl,-Map=" + options.mapFile.string());
#endif
    }
    args.push_back(std::filesystem::absolute(c).string());
    args.emplace_back("-o");args.push_back(std::filesystem::absolute(((executable&&!singleStepLink)||isStaticLib)?std::filesystem::path(objectOutput):output).string());
    if (cuda) {
        args.insert(args.begin(),"-x");
        args.insert(args.begin()+1,"cu");
    }
    const auto compilerStart=std::chrono::steady_clock::now();
    const auto process=ProcessRunner{}.run(compiler,args,d);
    report("llvm_external_compile_link",compilerStart);
    const int rc=process.launched?process.exitCode:-1;
    std::error_code ec; std::filesystem::remove(c,ec);
    if (!process.launched) {
        d.error("NQR-K5210",{},"LLVM toolchain executable could not be launched",
                "install clang/LLVM or set NOQERI_LLVM to its executable path");
        return false;
    }
    if (rc!=0) {
        d.error("NQR-K5211",{},"LLVM rejected the generated native source",
                "inspect the preceding compiler diagnostic; this is a generated-source, ABI, or toolchain compatibility failure");
        return false;
    }
    if (isStaticLib) {
        std::filesystem::remove(output, ec);
        std::vector<std::string> arArgs{"rcs", std::filesystem::absolute(output).string(), std::filesystem::absolute(objectOutput).string()};
        for(const auto& inp:options.extraLinkInputs) arArgs.push_back(std::filesystem::absolute(inp).string());
        const auto arRes = ProcessRunner{}.run("ar", arArgs, d);
        std::filesystem::remove(objectOutput, ec);
        if (!arRes.launched || arRes.exitCode != 0) {
            d.error("NQR-L5302", {}, "failed to archive static LLVM AOT library", "verify 'ar' is installed on PATH");
            return false;
        }
        return true;
    }
    if (executable && !singleStepLink) {
        const auto cache=options.thinLto&&!cuda?thinLtoCachePath(output,options,compiler):std::filesystem::path{};
        std::vector<std::filesystem::path> linkInputs{objectOutput};
        for(const auto& inp:options.extraLinkInputs) linkInputs.push_back(inp);
        for(const auto& library:requiredLibs){
            const auto path=sdkLibrary(library);
            if(!path){
                d.error("NQR-C8211",{},"native ABI provider library '"+library+"' was not found",
                    "install the complete SDK, set NOQERI_SDK_ROOT, or set NOQERI_LIBRARY_DIR");
                std::filesystem::remove(objectOutput,ec);
                return false;
            }
            linkInputs.push_back(*path);
        }
        const bool linked=LoomLinker{}.link(linkInputs,output,options.staticLink,d,options.thinLto,cache,true,!options.embeddedAssets.empty(),options.freestanding,options.linkerScript,options.mapFile,options.extraLinkFlags);
        std::filesystem::remove(objectOutput,ec);
        if (!linked) return false;
    }
    return true;
}
bool LoomLinker::link(const std::vector<std::filesystem::path>& objects,const std::filesystem::path& output,bool staticLink,Diagnostics& d,bool thinLto,const std::filesystem::path& thinLtoCacheDir,bool preserveEntrypoint,bool preserveAssets,bool freestanding,const std::filesystem::path& linkerScript,const std::filesystem::path& mapFile,const std::vector<std::string>& extraFlags) const {
#if defined(__APPLE__) || defined(_WIN32)
    // GNU linker scripts and map switches are not emitted on these hosts.
    (void)linkerScript;
    (void)mapFile;
#endif
    if (objects.empty()) { d.error("NQR-L5301",{},"Loom requires at least one object file"); return false; }
    if(output.empty()) { d.error("NQR-L5300",{},"Loom output path is empty"); return false; }
    std::error_code mkdirError;
    if(!output.parent_path().empty()) std::filesystem::create_directories(output.parent_path(),mkdirError);
    if(mkdirError) { d.error("NQR-L5300",{},"cannot create Loom output directory: "+mkdirError.message()); return false; }
    std::vector<std::string> args;
    if(freestanding) {
        args.emplace_back("-nostdlib");
        args.emplace_back("-static");
#if !defined(__APPLE__) && !defined(_WIN32)
#if defined(__linux__) && (defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__) || (defined(__riscv) && __riscv_xlen == 64))
        args.emplace_back("-Wl,-e,_start");
#else
        args.emplace_back("-Wl,-e,noqeri_entry");
#endif
        if(!linkerScript.empty()) args.emplace_back("-Wl,-T," + linkerScript.string());
#endif
    } else if(staticLink) args.emplace_back("-static");
#if defined(__APPLE__)
    args.emplace_back("-Wl,-dead_strip");
#elif defined(_WIN32)
    // The MSVC/link.exe path does not understand GNU section-garbage flags.
    // Link-time dead-code elimination is selected by the platform linker.
#else
    args.emplace_back("-Wl,--gc-sections");
    args.emplace_back("-Wl,--as-needed");
    args.emplace_back("-Wl,--strip-debug");
    if(!mapFile.empty()) args.emplace_back("-Wl,-Map=" + mapFile.string());
#endif
    const bool hasStaticArchive=std::any_of(objects.begin(),objects.end(),[](const auto& p){return p.extension()==".a";});
    const char* libcEnv=std::getenv("NOQERI_LIBC");
    const bool useMusl=staticLink&&!thinLto&&!hasStaticArchive&&!std::getenv("NOQERI_LINKER")&&
        (!libcEnv||std::string(libcEnv)!="glibc")&&executableOnPath("musl-gcc");
    const auto fallback=useMusl?std::string("musl-gcc"):(thinLto?configuredTool("NOQERI_LLVM","clang"):configuredTool("CXX","c++"));
    const auto linker=configuredTool("NOQERI_LINKER",fallback.c_str());
    if(thinLto) {
        args.emplace_back(clangLike(linker)?"-flto=thin":"-flto");
        if(clangLike(linker)&&executableOnPath("ld.lld")) {
            args.emplace_back("-fuse-ld=lld");
            args.emplace_back("-Wl,--thinlto-jobs=0");
        }
        if(clangLike(linker)&&executableOnPath("ld.lld")&&!thinLtoCacheDir.empty()) {
            std::error_code cacheError;
            std::filesystem::create_directories(thinLtoCacheDir,cacheError);
            if(cacheError){d.error("NQR-L5304",{},"cannot create ThinLTO cache directory: "+cacheError.message(),"set NOQERI_THINLTO_CACHE_DIR to a writable directory");return false;}
            args.emplace_back("-Wl,--thinlto-cache-dir="+std::filesystem::absolute(thinLtoCacheDir).string());
        }
    }
    // Keep the generated entry ABI alive even when all useful work is hidden
    // behind package/helper sections. Runtime hooks remain reachable through
    // this entry, while ordinary unreferenced .stash helpers stay collectible.
    if(preserveAssets){
#if defined(__APPLE__)
        args.emplace_back("-Wl,-u,_nq_embedded_asset_lookup");
#elif !defined(_WIN32)
        args.emplace_back("-Wl,--undefined=nq_embedded_asset_lookup");
#endif
    }
    if(preserveEntrypoint) {
#if !defined(_WIN32) && !defined(__APPLE__)
        args.emplace_back("-Wl,--undefined=noqeri_entry");
#endif
    }
    for(const auto& o:objects){
        if(!std::filesystem::is_regular_file(o)){d.error("NQR-L5303",{},"Loom object input not found: "+o.string());return false;}
        args.push_back(std::filesystem::absolute(o).string());
    }
    for(const auto& f:extraFlags) args.push_back(f);
    args.emplace_back("-o");args.push_back(std::filesystem::absolute(output).string());
    const auto process=ProcessRunner{}.run(linker,args,d);
    if(!process.launched||process.exitCode!=0){d.error("NQR-L5302",{},"Loom linker failed","check the platform C++ linker, libc availability and object files");return false;}
    return true;
}

std::vector<std::string> PortableCBackend::requiredLibraries(const NirProgram& program) {
    bool needsAbi = false;
    auto scanFn = [&](const NirFunction& fn) {
        for (const auto& ins : fn.code) {
            if (ins.op == NirOp::Call || ins.op == NirOp::EffectCall) {
                if (ins.text.rfind("httpServer", 0) == 0 || ins.text.rfind("webSocket", 0) == 0 ||
                    ins.text.rfind("websocket", 0) == 0 || ins.text.rfind("nq_", 0) == 0) {
                    needsAbi = true;
                }
            }
        }
    };
    scanFn(program.entry);
    for (const auto& fn : program.functions) scanFn(fn);
    if (needsAbi) return {"noqeri_abi"};
    return {};
}

bool PortableCBackend::emitSource(const NirProgram& program, const std::filesystem::path& output,
                                  Diagnostics& diagnostics, bool freestanding,
                                  bool allowStringEquality) const {
    (void)program;
    (void)output;
    (void)freestanding;
    (void)allowStringEquality;
    diagnostics.error("NQR-C8201", {}, "portable C11 backend retired from C++; use selfhost `noqeri emit-c <file.noqeri> <out.c>`");
    return false;
}
} // namespace noe

