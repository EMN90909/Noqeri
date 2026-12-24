#include "noe.hpp"
#include "stash_archive.hpp"
#include <algorithm>
#include <filesystem>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <chrono>
#include <thread>
#include <atomic>
#include <sstream>
#include <system_error>
#include <unordered_map>
#include <unordered_set>

namespace noe {
namespace {
Span remapSpan(Span span, SourceId sourceId) {
    span.source = sourceId;
    return span;
}
ExprPtr cloneAstExpr(const ExprPtr& expr, SourceId sourceId) {
    if (!expr) return nullptr;
    if (auto lit = std::dynamic_pointer_cast<LiteralExpr>(expr)) {
        auto out = std::make_shared<LiteralExpr>(*lit);
        out->span = remapSpan(out->span, sourceId);
        return out;
    }
    if (auto name = std::dynamic_pointer_cast<NameExpr>(expr)) {
        auto out = std::make_shared<NameExpr>(*name);
        out->span = remapSpan(out->span, sourceId);
        return out;
    }
    if (auto unary = std::dynamic_pointer_cast<UnaryExpr>(expr)) {
        auto out = std::make_shared<UnaryExpr>(*unary);
        out->span = remapSpan(out->span, sourceId);
        out->operand = cloneAstExpr(unary->operand, sourceId);
        return out;
    }
    if (auto binary = std::dynamic_pointer_cast<BinaryExpr>(expr)) {
        auto out = std::make_shared<BinaryExpr>(*binary);
        out->span = remapSpan(out->span, sourceId);
        out->left = cloneAstExpr(binary->left, sourceId);
        out->right = cloneAstExpr(binary->right, sourceId);
        return out;
    }
    if (auto call = std::dynamic_pointer_cast<CallExpr>(expr)) {
        auto out = std::make_shared<CallExpr>(*call);
        out->span = remapSpan(out->span, sourceId);
        out->callee = cloneAstExpr(call->callee, sourceId);
        out->closureBody = cloneAstExpr(call->closureBody, sourceId);
        out->args.clear();
        out->args.reserve(call->args.size());
        for (const auto& arg : call->args) out->args.push_back(cloneAstExpr(arg, sourceId));
        return out;
    }
    if (auto cast = std::dynamic_pointer_cast<CastExpr>(expr)) {
        auto out = std::make_shared<CastExpr>(*cast);
        out->span = remapSpan(out->span, sourceId);
        out->value = cloneAstExpr(cast->value, sourceId);
        return out;
    }
    if (auto index = std::dynamic_pointer_cast<IndexExpr>(expr)) {
        auto out = std::make_shared<IndexExpr>(*index);
        out->span = remapSpan(out->span, sourceId);
        out->object = cloneAstExpr(index->object, sourceId);
        out->index = cloneAstExpr(index->index, sourceId);
        return out;
    }
    if (auto member = std::dynamic_pointer_cast<MemberExpr>(expr)) {
        auto out = std::make_shared<MemberExpr>(*member);
        out->span = remapSpan(out->span, sourceId);
        out->object = cloneAstExpr(member->object, sourceId);
        return out;
    }
    if (auto array = std::dynamic_pointer_cast<ArrayExpr>(expr)) {
        auto out = std::make_shared<ArrayExpr>(*array);
        out->span = remapSpan(out->span, sourceId);
        out->elements.clear();
        out->elements.reserve(array->elements.size());
        for (const auto& item : array->elements) out->elements.push_back(cloneAstExpr(item, sourceId));
        return out;
    }
    if (auto interp = std::dynamic_pointer_cast<InterpolatedStringExpr>(expr)) {
        auto out = std::make_shared<InterpolatedStringExpr>(*interp);
        out->span = remapSpan(out->span, sourceId);
        out->parts.clear();
        out->parts.reserve(interp->parts.size());
        for (const auto& part : interp->parts) out->parts.push_back(cloneAstExpr(part, sourceId));
        return out;
    }
    if (auto lambda = std::dynamic_pointer_cast<LambdaExpr>(expr)) {
        auto out = std::make_shared<LambdaExpr>(*lambda);
        out->span = remapSpan(out->span, sourceId);
        out->body = cloneAstExpr(lambda->body, sourceId);
        return out;
    }
    if (auto anon = std::dynamic_pointer_cast<AnonymousRecordExpr>(expr)) {
        auto out = std::make_shared<AnonymousRecordExpr>(*anon);
        out->span = remapSpan(out->span, sourceId);
        for (auto& field : out->fields) {
            field.span = remapSpan(field.span, sourceId);
            field.initializer = cloneAstExpr(field.initializer, sourceId);
        }
        return out;
    }
    if (auto cond=std::dynamic_pointer_cast<ConditionalExpr>(expr)) {
        auto out=std::make_shared<ConditionalExpr>(*cond);out->span=remapSpan(out->span,sourceId);
        out->condition=cloneAstExpr(cond->condition,sourceId);out->thenExpr=cloneAstExpr(cond->thenExpr,sourceId);out->elseExpr=cloneAstExpr(cond->elseExpr,sourceId);return out;
    }
    if (auto comp=std::dynamic_pointer_cast<ComprehensionExpr>(expr)) {
        auto out=std::make_shared<ComprehensionExpr>(*comp);out->span=remapSpan(out->span,sourceId);
        out->source=cloneAstExpr(comp->source,sourceId);out->filter=cloneAstExpr(comp->filter,sourceId);out->body=cloneAstExpr(comp->body,sourceId);return out;
    }
    throw std::logic_error("module cache: unhandled expression node");
}
StmtPtr cloneAstStmt(const StmtPtr& stmt, SourceId sourceId);
std::shared_ptr<BlockStmt> cloneAstBlock(const std::shared_ptr<BlockStmt>& block, SourceId sourceId) {
    if (!block) return nullptr;
    auto out = std::make_shared<BlockStmt>(*block);
    out->span = remapSpan(out->span, sourceId);
    out->statements.clear();
    out->statements.reserve(block->statements.size());
    for (const auto& child : block->statements) out->statements.push_back(cloneAstStmt(child, sourceId));
    return out;
}
StmtPtr cloneAstStmt(const StmtPtr& stmt, SourceId sourceId) {
    if (!stmt) return nullptr;
    if (auto expr = std::dynamic_pointer_cast<ExprStmt>(stmt)) {
        auto out = std::make_shared<ExprStmt>(*expr);
        out->span = remapSpan(out->span, sourceId);
        out->expr = cloneAstExpr(expr->expr, sourceId);
        return out;
    }
    if (auto let = std::dynamic_pointer_cast<LetStmt>(stmt)) {
        auto out = std::make_shared<LetStmt>(*let);
        out->span = remapSpan(out->span, sourceId);
        out->initializer = cloneAstExpr(let->initializer, sourceId);
        return out;
    }
    if (auto block = std::dynamic_pointer_cast<BlockStmt>(stmt)) {
        return cloneAstBlock(block, sourceId);
    }
    if (auto branch = std::dynamic_pointer_cast<IfStmt>(stmt)) {
        auto out = std::make_shared<IfStmt>(*branch);
        out->span = remapSpan(out->span, sourceId);
        out->condition = cloneAstExpr(branch->condition, sourceId);
        out->thenBranch = cloneAstStmt(branch->thenBranch, sourceId);
        out->elseBranch = cloneAstStmt(branch->elseBranch, sourceId);
        return out;
    }
    if (auto loop = std::dynamic_pointer_cast<WhileStmt>(stmt)) {
        auto out = std::make_shared<WhileStmt>(*loop);
        out->span = remapSpan(out->span, sourceId);
        out->condition = cloneAstExpr(loop->condition, sourceId);
        out->body = cloneAstStmt(loop->body, sourceId);
        return out;
    }
    if (auto brk = std::dynamic_pointer_cast<BreakStmt>(stmt)) {
        auto out = std::make_shared<BreakStmt>(*brk);
        out->span = remapSpan(out->span, sourceId);
        return out;
    }
    if (auto cont = std::dynamic_pointer_cast<ContinueStmt>(stmt)) {
        auto out = std::make_shared<ContinueStmt>(*cont);
        out->span = remapSpan(out->span, sourceId);
        return out;
    }
    if (auto ret = std::dynamic_pointer_cast<ReturnStmt>(stmt)) {
        auto out = std::make_shared<ReturnStmt>(*ret);
        out->span = remapSpan(out->span, sourceId);
        out->value = cloneAstExpr(ret->value, sourceId);
        return out;
    }
    if (auto thr = std::dynamic_pointer_cast<ThrowStmt>(stmt)) {
        auto out = std::make_shared<ThrowStmt>(*thr);
        out->span = remapSpan(out->span, sourceId);
        out->value = cloneAstExpr(thr->value, sourceId);
        return out;
    }
    if (auto fn = std::dynamic_pointer_cast<FunctionStmt>(stmt)) {
        auto out = std::make_shared<FunctionStmt>(*fn);
        out->span = remapSpan(out->span, sourceId);
        for (auto& param : out->params) param.span = remapSpan(param.span, sourceId);
        out->body = cloneAstBlock(fn->body, sourceId);
        return out;
    }
    if (auto rec = std::dynamic_pointer_cast<RecordStmt>(stmt)) {
        auto out = std::make_shared<RecordStmt>(*rec);
        out->span = remapSpan(out->span, sourceId);
        for (auto& field : out->fields) field.span = remapSpan(field.span, sourceId);
        return out;
    }
    if (auto eff = std::dynamic_pointer_cast<EffectStmt>(stmt)) {
        auto out = std::make_shared<EffectStmt>(*eff);
        out->span = remapSpan(out->span, sourceId);
        for (auto& op : out->operations) op.span = remapSpan(op.span, sourceId);
        return out;
    }
    if (auto imp = std::dynamic_pointer_cast<ImportStmt>(stmt)) {
        auto out = std::make_shared<ImportStmt>(*imp);
        out->span = remapSpan(out->span, sourceId);
        return out;
    }
    if (auto mod = std::dynamic_pointer_cast<ModuleStmt>(stmt)) {
        auto out = std::make_shared<ModuleStmt>(*mod);
        out->span = remapSpan(out->span, sourceId);
        return out;
    }
    if(auto defer=std::dynamic_pointer_cast<DeferStmt>(stmt)) {
        auto out=std::make_shared<DeferStmt>(*defer);out->span=remapSpan(out->span,sourceId);
        out->action=cloneAstStmt(defer->action,sourceId);return out;
    }
    if(auto assertion=std::dynamic_pointer_cast<ComptimeAssertStmt>(stmt)) {
        auto out=std::make_shared<ComptimeAssertStmt>(*assertion);out->span=remapSpan(out->span,sourceId);
        out->condition=cloneAstExpr(assertion->condition,sourceId);return out;
    }
    throw std::logic_error("module cache: unhandled statement node");
}
Program cloneAstProgram(const Program& program, SourceId sourceId) {
    Program out;
    out.statements.reserve(program.statements.size());
    for (const auto& stmt : program.statements) out.statements.push_back(cloneAstStmt(stmt, sourceId));
    return out;
}
struct CachedModuleEntry {
    std::string text;
    Program ast;
    std::uint64_t lastUse=0;
};
std::mutex& moduleCacheMutex(){static std::mutex mu;return mu;}
struct ParseCache {
    std::unordered_map<std::string,std::shared_ptr<CachedModuleEntry>> entries;
    std::size_t bytes=0;
    std::uint64_t clock=0;
};
ParseCache& moduleCache(){static ParseCache cache;return cache;}
std::shared_ptr<const CachedModuleEntry> lookupParsed(const std::string& key,const std::string& text){
    std::lock_guard<std::mutex> lock(moduleCacheMutex());
    auto& cache=moduleCache();auto it=cache.entries.find(key);
    if(it==cache.entries.end()||it->second->text!=text)return {};
    it->second->lastUse=++cache.clock;return it->second;
}
bool hasParsedKey(const std::string& key){
    std::lock_guard<std::mutex> lock(moduleCacheMutex());return moduleCache().entries.count(key)!=0;
}
void rememberParsed(const std::string& key,const std::string& text,const Program& ast){
    constexpr std::size_t maxBytes=16u*1024u*1024u,maxEntries=512;
    if(text.size()>maxBytes)return;
    auto entry=std::make_shared<CachedModuleEntry>();entry->text=text;entry->ast=cloneAstProgram(ast,0);
    std::lock_guard<std::mutex> lock(moduleCacheMutex());auto& cache=moduleCache();
    if(auto it=cache.entries.find(key);it!=cache.entries.end()){
        cache.bytes-=it->second->text.size();cache.entries.erase(it);
    }
    while(!cache.entries.empty()&&(cache.entries.size()>=maxEntries||cache.bytes>maxBytes-text.size())){
        auto victim=std::min_element(cache.entries.begin(),cache.entries.end(),[](const auto& a,const auto& b){return a.second->lastUse<b.second->lastUse;});
        cache.bytes-=victim->second->text.size();cache.entries.erase(victim);
    }
    entry->lastUse=++cache.clock;cache.bytes+=text.size();cache.entries.emplace(key,std::move(entry));
}
} // namespace

void ModuleGraph::resetGraphState(const std::filesystem::path& rootHint){
    modules_.clear();
    canonicalPathCache_.clear();
    standardPathCache_.clear();
    parseHits_=parseMisses_=parallelParsed_=0;
    sources_.clear();
    byCanonicalPath_.clear();
    overlays_.clear();
    stashLoadedArchives_.clear();
    stashPackageEntries_.clear();
    lockPins_.clear();
    loadedStashVersions_.clear();
    loadedStashDigests_.clear();
    loadingStashArchives_.clear();
    loadingModules_.clear();
    stashSearchRoots_.clear();

    std::error_code ec;
    auto startDir=rootHint.has_parent_path()?rootHint.parent_path():rootHint;
    if(startDir.empty())startDir=".";
    auto canon=std::filesystem::weakly_canonical(startDir,ec);
    if(ec)canon=std::filesystem::absolute(startDir,ec);
    canon=canon.lexically_normal();

    std::filesystem::path lockFilePath;
    for(auto dir=canon;!dir.empty();){
        stashSearchRoots_.push_back(dir);
        stashSearchRoots_.push_back(dir/"stashes");
        stashSearchRoots_.push_back(dir/".noqeri"/"cache");
        stashSearchRoots_.push_back(dir/".noqeri"/"cache"/"registry-v1");
        stashSearchRoots_.push_back(dir/"distribution");
        if(lockFilePath.empty()){
            const auto cand=dir/"noqeri.lock";
            if(std::filesystem::is_regular_file(cand,ec))lockFilePath=cand;
        }
        const auto up=dir.parent_path();
        if(up==dir)break;
        dir=up;
    }
    if(const char* envCache=std::getenv("NOQERI_STASH_CACHE");envCache&&*envCache)
        stashSearchRoots_.emplace_back(envCache);
    if(const char* home=std::getenv("NOQERI_HOME");home&&*home)
        stashSearchRoots_.push_back(std::filesystem::path(home)/"cache"/"registry-v1");

    if(!lockFilePath.empty()){
        std::ifstream lf(lockFilePath,std::ios::binary);
        if(lf){
            std::string line;
            while(std::getline(lf,line)){
                if(!line.empty()&&line.back()=='\r')line.pop_back();
                if(line.empty()||line[0]=='#')continue;
                std::istringstream iss(line);
                std::string tok;
                iss>>tok;
                if(tok=="package"){
                    std::string alias,coord,ver,integrity,entry;
                    if(iss>>alias>>coord>>ver>>integrity){
                        std::string hex=integrity;
                        if(hex.rfind("sha256:",0)==0)hex=hex.substr(7);
                        StashLockPin pin{ver,hex};
                        lockPins_[coord]=pin;
                        const auto slash=coord.find('/');
                        if(slash!=std::string::npos){
                            const std::string shortName=coord.substr(slash+1);
                            if(!lockPins_.count(shortName))lockPins_[shortName]=pin;
                        }
                    }
                }
            }
        }
    }
}

std::filesystem::path ModuleGraph::resolveStashArchiveCandidate(const std::string& spec,const std::string& requiredVersion,const std::filesystem::path& fromDir) const{
    if(spec.empty()||spec[0]=='/'||spec.find("..")!=std::string::npos||spec.find('\\')!=std::string::npos)
        return {};
    std::string effectiveVer=requiredVersion;
    if(effectiveVer.empty()){
        if(auto it=lockPins_.find(spec);it!=lockPins_.end())effectiveVer=it->second.version;
    }
    std::string dashed=spec;
    std::replace(dashed.begin(),dashed.end(),'/','-');
    const auto slashPos=spec.find('/');
    const std::string shortName=(slashPos!=std::string::npos)?spec.substr(slashPos+1):spec;

    std::vector<std::string> relCandidates;
    if(!effectiveVer.empty()){
        relCandidates.push_back(dashed+"-"+effectiveVer+".stash");
        relCandidates.push_back(shortName+"-"+effectiveVer+".stash");
        relCandidates.push_back(spec+"-"+effectiveVer+".stash");
        if(slashPos!=std::string::npos){
            const std::string ns=spec.substr(0,slashPos);
            relCandidates.push_back(ns+"/"+shortName+"/"+effectiveVer+"/"+shortName+".stash");
            relCandidates.push_back(ns+"/"+shortName+"/"+effectiveVer+"/archive.stash");
        }
    }
    const std::string directStash=(std::filesystem::path(spec).extension()==".stash")?spec:(spec+".stash");
    relCandidates.push_back(directStash);
    if(dashed!=spec)relCandidates.push_back(dashed+".stash");
    if(shortName!=spec)relCandidates.push_back(shortName+".stash");

    auto canonicalStr=[](const std::filesystem::path& p){
        std::error_code kek;
        auto w=std::filesystem::weakly_canonical(p,kek);
        if(kek)w=std::filesystem::absolute(p,kek);
        return w.lexically_normal().generic_string();
    };

    // 1. Check in-memory stashBuffers_ deterministically
    std::vector<std::string> bufKeys;
    bufKeys.reserve(stashBuffers_.size());
    for(const auto& kv:stashBuffers_)bufKeys.push_back(kv.first);
    std::sort(bufKeys.begin(),bufKeys.end());
    for(const auto& rel:relCandidates){
        const std::string directKey=canonicalStr(fromDir/rel);
        if(stashBuffers_.count(directKey))return fromDir/rel;
        const std::string suffix="/"+rel;
        for(const auto& k:bufKeys){
            if(k==rel||(k.size()>=suffix.size()&&k.compare(k.size()-suffix.size(),suffix.size(),suffix)==0))
                return std::filesystem::path(k);
        }
    }

    // 2. Check fromDir local paths, then ancestor search roots
    std::vector<std::filesystem::path> dirs;
    if(!fromDir.empty()){
        dirs.push_back(fromDir);
        dirs.push_back(fromDir/"stashes");
        dirs.push_back(fromDir/"stashes");
        dirs.push_back(fromDir/".noqeri"/"cache");
    }
    dirs.insert(dirs.end(),stashSearchRoots_.begin(),stashSearchRoots_.end());

    std::error_code ec;
    for(const auto& dir:dirs){
        for(const auto& rel:relCandidates){
            const auto cand=dir/rel;
            const auto st=std::filesystem::symlink_status(cand,ec);
            if(!ec&&std::filesystem::exists(st)&&!std::filesystem::is_symlink(st)&&std::filesystem::is_regular_file(st))
                return cand;
        }
    }
    return {};
}

bool ModuleGraph::load(const std::filesystem::path&root,Diagnostics&diagnostics){resetGraphState(root);ModuleId rootId=0;return loadOne(root,diagnostics,&rootId)&&!diagnostics.hasErrors();}
bool ModuleGraph::loadWithOverlay(const std::filesystem::path&root,const std::filesystem::path&overlayPath,std::string overlayText,Diagnostics&diagnostics){resetGraphState(root);std::error_code ec;auto canonical=std::filesystem::weakly_canonical(overlayPath,ec);if(ec)canonical=std::filesystem::absolute(overlayPath,ec);overlays_[canonical.lexically_normal().generic_string()]=std::move(overlayText);ModuleId rootId=0;return loadOne(root,diagnostics,&rootId)&&!diagnostics.hasErrors();}
void ModuleGraph::addStashOverlayBuffer(const std::filesystem::path& logicalArchivePath,std::string archiveBytes){
    std::error_code ec;
    auto canonical=std::filesystem::weakly_canonical(logicalArchivePath,ec);
    if(ec)canonical=std::filesystem::absolute(logicalArchivePath,ec);
    stashBuffers_[canonical.lexically_normal().generic_string()]=std::move(archiveBytes);
}
void ModuleGraph::clearStashOverlays(){stashBuffers_.clear();}
bool ModuleGraph::loadStashBuffer(const std::string& logicalName,const std::string& archiveBytes,Diagnostics& diagnostics){
    std::filesystem::path logical=logicalName;
    if(logical.extension()!=".stash")logical+=".stash";
    resetGraphState(logical);
    std::error_code ec;
    auto canonical=std::filesystem::weakly_canonical(logical,ec);
    if(ec)canonical=std::filesystem::absolute(logical,ec);
    canonical=canonical.lexically_normal();
    const std::string prevBuf=[&](){
        auto it=stashBuffers_.find(canonical.generic_string());
        return it!=stashBuffers_.end()?it->second:std::string{};
    }();
    const bool hadPrev=stashBuffers_.count(canonical.generic_string())>0;
    stashBuffers_[canonical.generic_string()]=archiveBytes;
    ModuleId rootId=0;
    const bool ok=loadOne(canonical,diagnostics,&rootId)&&!diagnostics.hasErrors();
    if(hadPrev)stashBuffers_[canonical.generic_string()]=prevBuf;
    else stashBuffers_.erase(canonical.generic_string());
    return ok;
}
// Parse independent, previously unseen local siblings concurrently. Graph
// resolution and source-ID assignment remain serial and deterministic.
// Workers publish only successful syntax trees; failures are diagnosed by
// the normal loader with the original source ID. No semantic state is shared.
void ModuleGraph::prefetchLocalImports(const std::filesystem::path& parent,const Program& ast){
    std::size_t workers=parseJobs_;
    if(workers==1)return;
    if(!workers)workers=std::min<std::size_t>(8,std::max(1u,std::thread::hardware_concurrency()));
    if(workers<=1)return;
    std::vector<std::pair<std::string,std::filesystem::path>> candidates;
    std::unordered_set<std::string> seen;
    for(const auto& stmt:ast.statements){
        const auto imp=std::dynamic_pointer_cast<ImportStmt>(stmt);if(!imp)continue;
        if(imp->path.rfind("std/",0)==0||imp->path.rfind("ai/",0)==0)continue;
        auto file=std::filesystem::path(imp->path);
        if(file.extension().empty())file+=".noqeri";
        if(file.extension()!=".noqeri")continue;
        if(file.is_relative())file=parent/file;
        std::error_code ec;
        if(!std::filesystem::is_regular_file(file,ec)||ec)continue;
        const auto canonical=std::filesystem::weakly_canonical(file,ec);
        if(ec)continue;
        const auto key=canonical.lexically_normal().generic_string();
        if(byCanonicalPath_.count(key)||overlays_.count(key)||hasParsedKey(key)||!seen.insert(key).second)continue;
        candidates.emplace_back(key,canonical);
    }
    if(candidates.size()<4)return;
    if(candidates.size()>128)candidates.resize(128);
    workers=std::min<std::size_t>(std::min(workers,candidates.size()),32);
    std::atomic<std::size_t> next{0},completed{0};
    const auto worker=[&](){
        for(;;){
            const auto i=next.fetch_add(1,std::memory_order_relaxed);if(i>=candidates.size())break;
            try{
                const auto& [key,file]=candidates[i];
                std::error_code ec;
                const auto size=std::filesystem::file_size(file,ec);
                if(ec||size>1024u*1024u)continue;
                const auto text=readTextFile(file);
                if(text.size()>1024u*1024u)continue;
                Diagnostics diagnostics;
                auto syntax=preprocessGenericSyntax(text);Lexer lexer(syntax.source,diagnostics,0,false);auto tokens=lexer.lex();
                if(diagnostics.hasErrors())continue;
                Parser parser(std::move(tokens),diagnostics);auto parsed=parser.parse();applyGenericSyntax(parsed,syntax);
                if(diagnostics.hasErrors())continue;
                rememberParsed(key,text,parsed);completed.fetch_add(1,std::memory_order_relaxed);
            }catch(...){/* ordinary loading retries and reports the error */}
        }
    };
    std::vector<std::thread> threads;
    threads.reserve(workers-1);
    try{for(std::size_t i=1;i<workers;++i)threads.emplace_back(worker);}
    catch(...){/* continue with fewer workers */}
    worker();for(auto& thread:threads)thread.join();
    parallelParsed_+=completed.load(std::memory_order_relaxed);
}
bool ModuleGraph::loadOne(const std::filesystem::path&input,Diagnostics&diagnostics,ModuleId*out){std::error_code ec;auto canonical=std::filesystem::weakly_canonical(input,ec);if(ec){canonical=std::filesystem::absolute(input,ec);if(ec){diagnostics.error("NQR-M6000",{},"module source not found: "+input.string(),"check import paths relative to the importing file");return false;}}canonical=canonical.lexically_normal();const auto key=canonical.generic_string();if(auto found=byCanonicalPath_.find(key);found!=byCanonicalPath_.end()){if(out)*out=found->second;return true;}
if(canonical.extension()==".stash"||stashBuffers_.count(key)){
    if(loadingStashArchives_.count(key)){
        diagnostics.error("NQR-M6012",{},"circular .stash dependency detected involving '"+input.string()+"'");
        return false;
    }
    auto loadedIt=stashLoadedArchives_.find(key);
    std::filesystem::path entryVirtualPath;
    if(loadedIt!=stashLoadedArchives_.end()){
        entryVirtualPath=loadedIt->second;
    }else{
        diagnostics.error("NQR-M6010",{},"legacy .stash archives are removed: '"+input.string()+"'","use stashes packages instead");
        return false;
    }
    ModuleId entryId=0;
    if(!loadOne(entryVirtualPath,diagnostics,&entryId))return false;
    byCanonicalPath_[key]=entryId;
    if(out)*out=entryId;
    return true;
}
if(loadingModules_.count(key)){
    diagnostics.error("NQR-M6012",{},"circular module import detected involving '"+input.string()+"'");
    return false;
}
const auto overlay=overlays_.find(key);if(overlay==overlays_.end()&&!std::filesystem::exists(canonical)){diagnostics.error("NQR-M6000",{},"module source not found: "+input.string(),"check import paths relative to the importing file");return false;}loadingModules_.insert(key);const ModuleId id=static_cast<ModuleId>(modules_.size());const SourceId sourceId=static_cast<SourceId>(sources_.size()+1);byCanonicalPath_[key]=id;std::string text;Program ast;
if(overlay!=overlays_.end())text=overlay->second;
else {try{text=readTextFile(canonical);}catch(const std::exception& error){loadingModules_.erase(key);diagnostics.error("NQR-M6001",{},error.what());return false;}}
diagnostics.registerSource(sourceId,canonical.string(),text);
sources_.push_back(SourceFile{sourceId,canonical,text});
const auto cached=overlay==overlays_.end()?lookupParsed(key,text):nullptr;
if(cached){
    ast=cloneAstProgram(cached->ast,sourceId);++parseHits_;
}else{
    ++parseMisses_;
    auto syntax=preprocessGenericSyntax(text);Lexer lexer(syntax.source,diagnostics,sourceId,false);auto tokens=lexer.lex();
    if(diagnostics.hasErrors()){loadingModules_.erase(key);return false;}
    Parser parser(std::move(tokens),diagnostics);ast=parser.parse();applyGenericSyntax(ast,syntax);
    if(diagnostics.hasErrors()){loadingModules_.erase(key);return false;}
    if(overlay==overlays_.end())rememberParsed(key,text,ast);
}
ModuleUnit unit;unit.id=id;unit.source=sourceId;unit.path=canonical;unit.ast=ast;for(const auto&statement:ast.statements)if(auto module=std::dynamic_pointer_cast<ModuleStmt>(statement)){unit.declaredName=module->name;break;}modules_.push_back(std::move(unit));prefetchLocalImports(canonical.parent_path(),ast);for(const auto&statement:ast.statements){auto imported=std::dynamic_pointer_cast<ImportStmt>(statement);if(!imported)continue;std::filesystem::path child=imported->path;
        if(child.extension().empty())child+=".noqeri";
        const bool standard=imported->path.rfind("std/",0)==0 ||
                            imported->path.rfind("ai/",0)==0;
        if(standard) {
            const auto relative=child.lexically_normal();
            if(relative.is_absolute()||relative.generic_string().find("..")!=std::string::npos) {
                loadingModules_.erase(key);
                diagnostics.error("NQR-M6002",imported->span,
                    "unsafe standard import '"+imported->path+"'",
                    "use a module path such as import \"std/list\"");
                return false;
            }
            const auto lookup=canonical.parent_path().generic_string()+"\n"+relative.generic_string();
            if(auto found=standardPathCache_.find(lookup);found!=standardPathCache_.end())child=found->second;
            else {
            std::vector<std::filesystem::path> roots;
            if(const char* root=std::getenv("NOQERI_STDLIB_ROOT");root&&*root)
                roots.emplace_back(root);
            for(auto dir=canonical.parent_path();!dir.empty();) {
                roots.push_back(dir/"Lib");
                const auto up=dir.parent_path();
                if(up==dir)break;
                dir=up;
            }
            bool resolved=false;
            for(const auto& root:roots) {
                const auto candidate=root/relative;
                if(std::filesystem::is_regular_file(candidate)) {
                    child=candidate;resolved=true;break;
                }
            }
            if(!resolved) {
                loadingModules_.erase(key);
                diagnostics.error("NQR-M6002",imported->span,
                    "standard module '"+imported->path+"' was not found",
                    "install the Noqeri Lib tree or set NOQERI_STDLIB_ROOT to its absolute directory");
                return false;
            }
            standardPathCache_.emplace(lookup,child);
            }
        } else if(child.is_relative()) child=canonical.parent_path()/child;
        const auto childKey=[&](const std::filesystem::path& p){
            const std::string raw=p.generic_string();
            if(auto cached=canonicalPathCache_.find(raw);cached!=canonicalPathCache_.end()) return cached->second;
            std::error_code kek;
            auto w=std::filesystem::weakly_canonical(p,kek);
            if(kek)w=std::filesystem::absolute(p,kek);
            auto norm=w.lexically_normal().generic_string();
            canonicalPathCache_.emplace(raw,norm);
            return norm;
        };
        const bool existsNormal=std::filesystem::exists(child)||
            overlays_.count(childKey(child))>0||
            stashBuffers_.count(childKey(child))>0;
        if(!existsNormal && !standard) {
            if(auto pkgIt=stashPackageEntries_.find(imported->path);pkgIt!=stashPackageEntries_.end()){
                child=pkgIt->second;
            }else{
                const auto cand=resolveStashArchiveCandidate(imported->path,"",canonical.parent_path());
                if(!cand.empty())child=cand;
            }
        }
        const auto resolvedKey=childKey(child);
        if(!std::filesystem::exists(child) &&
           overlays_.find(resolvedKey)==overlays_.end() &&
           stashBuffers_.find(resolvedKey)==stashBuffers_.end()) {
            loadingModules_.erase(key);
            diagnostics.error("NQR-M6002",imported->span,
                "cannot find imported module '"+imported->path+"'",
                "check the spelling; local files use import \"./helpers.noqeri\" and standard modules use import \"std/list\"");
            return false;
        }
        ModuleId childId=0;if(!loadOne(child,diagnostics,&childId)){loadingModules_.erase(key);return false;}modules_[id].imports.push_back(childId);}loadingModules_.erase(key);if(out)*out=id;return true;}
Program ModuleGraph::mergedProgram()const{Program merged;if(modules_.empty())return merged;std::unordered_set<ModuleId>visited;std::function<void(ModuleId)>append=[&](ModuleId id){if(visited.count(id)||id>=modules_.size())return;visited.insert(id);for(const auto dep:modules_[id].imports)append(dep);for(const auto&statement:modules_[id].ast.statements){if(std::dynamic_pointer_cast<ImportStmt>(statement))continue;merged.statements.push_back(statement);}};append(0);return merged;}
} // namespace noe
