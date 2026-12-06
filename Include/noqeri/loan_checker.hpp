#pragma once
#include "ast.hpp"
#include "loan_flow.hpp"
#include <unordered_map>
#include <unordered_set>
#include <algorithm>

namespace noe::detail {
class LexicalLoanChecker {
public:
    explicit LexicalLoanChecker(Diagnostics& diagnostics):diagnostics_(diagnostics){}
    void function(const FunctionStmt& fn) {
        // Build a source-order last-use table before running the flow pass.
        // Loans are non-lexical: a view remains active until its final read,
        // not until the closing brace of the surrounding block.
        collectNames_.clear();
        collectLocals_.clear();
        lastUse_.clear();
        lastUseSpan_.clear();
        for(const auto& param:fn.params) collectNames_[param.name]=identity(&param);
        if(fn.body) collectStatement(fn.body);
        names_.clear();
        locals_.clear();
        functionLocals_.clear();
        functionScope_=true;
        for(const auto& param:fn.params) {
            auto id=identity(&param);names_[param.name]=id;
            if(sliceType(param.annotation))slices_.insert(id);
        }
        statement(fn.body);
        functionScope_=false;
    }
    void entry(const Program& program) {
        collectNames_.clear();
        collectLocals_.clear();
        lastUse_.clear();
        lastUseSpan_.clear();
        for(const auto& s:program.statements)
            if(!std::dynamic_pointer_cast<FunctionStmt>(s)) collectStatement(s);
        names_.clear();
        locals_.clear();
        for(const auto& s:program.statements)
            if(!std::dynamic_pointer_cast<FunctionStmt>(s))statement(s);
    }
private:
    static bool sliceType(const std::optional<std::string>& type) {
        return type&&type->rfind("[]",0)==0;
    }
    BindingId identity(const void* node) {
        auto result=identities_.emplace(node,nextIdentity_++);
        return result.first->second;
    }
    BindingId lookup(const std::string& name)const {
        auto it=names_.find(name);return it==names_.end()?0:it->second;
    }
    std::string path(const ExprPtr& expr)const {
        if(auto name=std::dynamic_pointer_cast<NameExpr>(expr))return name->name;
        if(auto member=std::dynamic_pointer_cast<MemberExpr>(expr))return path(member->object)+"."+member->member;
        if(auto index=std::dynamic_pointer_cast<IndexExpr>(expr))return path(index->object)+"[]";
        return {};
    }
    BindingId root(const ExprPtr& expr) {
        if(auto name=std::dynamic_pointer_cast<NameExpr>(expr))return lookup(name->name);
        if(auto index=std::dynamic_pointer_cast<IndexExpr>(expr))return root(index->object);
        if(auto member=std::dynamic_pointer_cast<MemberExpr>(expr)) {
            const auto owner=root(member->object);
            if(!owner)return 0;
            // A field identity is anchored to the lexical identity of its
            // owner. Source spelling alone would alias shadowed aggregates.
            const auto key=std::to_string(owner)+"."+member->member;
            auto result=fieldIdentities_.emplace(key,nextIdentity_++);
            return result.first->second;
        }
        return 0;
    }
    std::size_t usePosition(const Span& span) const {
        // Parser-produced spans are source ordered. Synthetic ASTs may have
        // no offsets; those retain the conservative lexical behaviour.
        return span.end?span.end:span.start;
    }
    BindingId collectLookup(const std::string& name) const {
        auto it=collectNames_.find(name);
        return it==collectNames_.end()?0:it->second;
    }
    void recordRead(BindingId id,Span span) {
        if(!id)return;
        const auto position=usePosition(span);
        if(position>=lastUse_[id]){lastUse_[id]=position;lastUseSpan_[id]=span;}
    }
    void collectExpression(const ExprPtr& expr,bool referenceRead=false) {
        if(!expr)return;
        if(auto name=std::dynamic_pointer_cast<NameExpr>(expr)) {
            const auto id=collectLookup(name->name);
            recordRead(id,name->span);
            if(id&&!referenceRead)referenceValueUses_.insert(id);
        }
        if(auto binary=std::dynamic_pointer_cast<BinaryExpr>(expr)) {
            collectExpression(binary->left);collectExpression(binary->right);
        } else if(auto call=std::dynamic_pointer_cast<CallExpr>(expr)) {
            collectExpression(call->callee);for(const auto& arg:call->args)collectExpression(arg);
        } else if(auto index=std::dynamic_pointer_cast<IndexExpr>(expr)) {
            collectExpression(index->object);collectExpression(index->index);
        } else if(auto member=std::dynamic_pointer_cast<MemberExpr>(expr)) collectExpression(member->object);
        else if(auto unary=std::dynamic_pointer_cast<UnaryExpr>(expr)) {
            if(unary->op==TokenKind::Ampersand){
                if(auto name=std::dynamic_pointer_cast<NameExpr>(unary->operand)){
                    const auto id=collectLookup(name->name);if(id)++addressExposures_[id];
                }else if(auto dereference=std::dynamic_pointer_cast<UnaryExpr>(unary->operand);
                         dereference&&dereference->op==TokenKind::Star){
                    if(auto name=std::dynamic_pointer_cast<NameExpr>(dereference->operand))
                        referenceValueUses_.insert(collectLookup(name->name));
                }
            }
            collectExpression(unary->operand,unary->op==TokenKind::Star&&
                std::dynamic_pointer_cast<NameExpr>(unary->operand)!=nullptr);
        }
        else if(auto cast=std::dynamic_pointer_cast<CastExpr>(expr)) collectExpression(cast->value);
        else if(auto cond=std::dynamic_pointer_cast<ConditionalExpr>(expr)){collectExpression(cond->condition);collectExpression(cond->thenExpr);collectExpression(cond->elseExpr);}
        else if(auto comp=std::dynamic_pointer_cast<ComprehensionExpr>(expr)){collectExpression(comp->source);collectExpression(comp->filter);collectExpression(comp->body);}
        else if(auto array=std::dynamic_pointer_cast<ArrayExpr>(expr))for(const auto& value:array->elements)collectExpression(value);
        else if(auto record=std::dynamic_pointer_cast<AnonymousRecordExpr>(expr))for(const auto& field:record->fields)collectExpression(field.initializer);
        else if(auto interpolation=std::dynamic_pointer_cast<InterpolatedStringExpr>(expr))for(const auto& part:interpolation->parts)collectExpression(part);
        else if(auto lambda=std::dynamic_pointer_cast<LambdaExpr>(expr)){
            for(const auto& [original,slot]:lambda->captures)recordRead(collectLookup(original),lambda->span);
            for(const auto& name:lambda->borrowedCaptureSources)
                if(auto id=collectLookup(name))capturedReferences_.insert(id);
            collectExpression(lambda->body);
        }
    }
    void collectStatement(const StmtPtr& stmt) {
        if(!stmt)return;
        if(auto let=std::dynamic_pointer_cast<LetStmt>(stmt)) {
            collectExpression(let->initializer);
            const auto id=identity(let.get());
            if(let->isClosureSharedBorrowSource){
                auto address=std::dynamic_pointer_cast<UnaryExpr>(let->initializer);
                auto owner=address?std::dynamic_pointer_cast<NameExpr>(address->operand):nullptr;
                if(owner)if(auto origin=collectLookup(owner->name))referenceOrigins_[id]=origin;
            }
            collectNames_[let->name]=id;
            if(!collectLocals_.empty())collectLocals_.back().push_back(id);
        } else if(auto block=std::dynamic_pointer_cast<BlockStmt>(stmt)) {
            const auto saved=collectNames_;collectLocals_.emplace_back();
            for(const auto& child:block->statements)collectStatement(child);
            collectLocals_.pop_back();collectNames_=saved;
        } else if(auto branch=std::dynamic_pointer_cast<IfStmt>(stmt)) {
            collectExpression(branch->condition);collectStatement(branch->thenBranch);collectStatement(branch->elseBranch);
        } else if(auto loop=std::dynamic_pointer_cast<WhileStmt>(stmt)) {
            collectExpression(loop->condition);collectStatement(loop->body);
        } else if(auto def=std::dynamic_pointer_cast<DeferStmt>(stmt)) collectStatement(def->action);
        else if(auto expr=std::dynamic_pointer_cast<ExprStmt>(stmt)) collectExpression(expr->expr);
        else if(auto ret=std::dynamic_pointer_cast<ReturnStmt>(stmt)) collectExpression(ret->value);
        else if(auto thrown=std::dynamic_pointer_cast<ThrowStmt>(stmt)) collectExpression(thrown->value);
    }
    void expireNonLexicalLoans(const ExprPtr& target) {
        const auto at=usePosition(target?target->span:Span{});
        if(!at)return;
        for(const auto id:flow_.borrowers()) {
            // The closure's lexical environment owns this shared loan. A
            // textual last use of the original reference cannot release it.
            if(closureLoans_.count(id))continue;
            const auto it=lastUse_.find(id);
            if(it==lastUse_.end()||it->second<=at)flow_.leave(id);
        }
    }
    LoanRoots source(const ExprPtr& expr) {
        const bool borrowBinding=std::dynamic_pointer_cast<NameExpr>(expr)!=nullptr||
            std::dynamic_pointer_cast<MemberExpr>(expr)!=nullptr;
        const auto aggregate=borrowBinding?root(expr):0;
        if(aggregate&&(slices_.count(aggregate)||flow_.isView(aggregate)))
            return flow_.roots(aggregate);
        if(auto call=std::dynamic_pointer_cast<CallExpr>(expr);call) {
            if(auto name=std::dynamic_pointer_cast<NameExpr>(call->callee);name&&name->name=="slice")
                if(!call->args.empty())return flow_.roots(root(call->args.front()));
            if(auto member=std::dynamic_pointer_cast<MemberExpr>(call->callee)) {
                // Views allocated from an arena inherit the arena root. This
                // lets reset/rewind participate in the same alias proof as a
                // slice mutation, including at branch and loop joins.
                if(call->builtinText=="borrow"||call->builtinText=="mut_borrow"||
                   member->member=="alloc"||member->member=="allocate")
                    return flow_.roots(root(member->object));
            }
            for(std::size_t index=0;index<call->implicitSharedBorrowArgs.size()&&index<call->args.size();++index)
                if(call->implicitSharedBorrowArgs[index])return flow_.roots(root(call->args[index]));
        }
        return {};
    }
    void write(const ExprPtr& target,bool rebind=false) {
        std::optional<Span> conflictSpan;
        if(!rebind&&root(target)){
            const auto roots=flow_.roots(root(target));
            for(const auto borrower:flow_.borrowers()){
                if(borrower==root(target))continue;
                const auto borrowedRoots=flow_.roots(borrower);
                bool overlaps=false;
                for(const auto rootId:roots)if(borrowedRoots.count(rootId)){overlaps=true;break;}
                if(overlaps){auto it=lastUseSpan_.find(borrower);if(it!=lastUseSpan_.end())conflictSpan=it->second;break;}
            }
        }
        expireNonLexicalLoans(target);
        if(report_&&flow_.conflicts(root(target),rebind)){
            std::string message="cannot mutate storage while a conflicting shared borrow/view is live";
            std::string help="finish the last read before mutating; otherwise use .clone()/.copy(), move the data into a Leash arena, or pass owned data by value";
            if(conflictSpan&&conflictSpan->line>0){
                message+="; the borrow was last read at line "+std::to_string(conflictSpan->line)+":"+std::to_string(conflictSpan->column);
                help+=" (the last-use location is highlighted by the diagnostic)";
            }
            diagnostics_.error("NQR-A4201",target->span,std::move(message),std::move(help));
        }
    }
    void expression(const ExprPtr& expr) {
        if(!expr)return;
        if(auto binary=std::dynamic_pointer_cast<BinaryExpr>(expr)) {
            if(binary->op==TokenKind::Equal) {
                expression(binary->right);
                const auto id=root(binary->left);
                auto origins=source(binary->right);
                const bool directBinding=std::dynamic_pointer_cast<NameExpr>(binary->left)!=nullptr||
                    std::dynamic_pointer_cast<MemberExpr>(binary->left)!=nullptr;
                const bool rebind=id&&directBinding&&
                    (slices_.count(id)||flow_.isView(id)||!origins.empty());
                write(binary->left,rebind);
                if(rebind)flow_.bind(id,std::move(origins));
                expression(binary->left);
            } else {
                expression(binary->left);
                auto before=flow_;expression(binary->right);
                if(binary->op==TokenKind::AndAnd||binary->op==TokenKind::OrOr||binary->op==TokenKind::QuestionQuestion)flow_.merge(before);
            }
        } else if(auto call=std::dynamic_pointer_cast<CallExpr>(expr)) {
            expression(call->callee);for(const auto& arg:call->args)expression(arg);
            if(call->growableListMethod)
                if(auto method=std::dynamic_pointer_cast<MemberExpr>(call->callee);method&&(method->member=="append"||method->member=="pop"||method->member=="clear"||method->member=="set"))write(method->object);
            if(call->builtinText=="mut_borrow")
                if(auto method=std::dynamic_pointer_cast<MemberExpr>(call->callee))write(method->object);
            // Arena reset/rewind invalidates every view rooted in that arena.
            // Treat it as a write so the normal last-use, branch-merge and
            // loop-carried loan rules reject reset while a view can still be
            // read. Lambda bodies execute against the captured flow, so a
            // captured reset is checked by the same rule as a direct reset.
            if(auto method=std::dynamic_pointer_cast<MemberExpr>(call->callee);
               method&&(method->member=="reset"||method->member=="rewind"))
                write(method->object);
            if(call->inlineLambdaCollection&&call->args.size()>1){
                auto rootsFor=[&](const ExprPtr& argument){
                    auto roots=source(argument);
                    if(roots.empty())roots=flow_.roots(root(argument));
                    return roots;
                };
                const auto input=rootsFor(call->args[0]),output=rootsFor(call->args[1]);
                if(report_)for(auto id:output)if(constBindings_.count(id)){
                    diagnostics_.error("NQR-A4207",call->span,"collection callback cannot write constant backing storage");
                    break;
                }
                bool overlap=false;
                for(auto id:input)if(output.count(id)){overlap=true;break;}
                if(overlap&&report_)diagnostics_.error("NQR-A4205",call->span,
                    "collection lambda source and destination borrow the same storage",
                    "use separate backing buffers; map_into and filter_into do not permit overlapping loans");
                ExprPtr target=call->args[1];
                if(auto view=std::dynamic_pointer_cast<CallExpr>(target)){
                    if(auto name=std::dynamic_pointer_cast<NameExpr>(view->callee);
                       name&&name->name=="slice"&&!view->args.empty())target=view->args.front();
                    else if(auto member=std::dynamic_pointer_cast<MemberExpr>(view->callee);
                            member&&(view->builtinText=="borrow"||view->builtinText=="mut_borrow"))target=member->object;
                }
                write(target);
            }
        } else if(auto index=std::dynamic_pointer_cast<IndexExpr>(expr)) {expression(index->object);expression(index->index);}
        else if(auto member=std::dynamic_pointer_cast<MemberExpr>(expr))expression(member->object);
        else if(auto unary=std::dynamic_pointer_cast<UnaryExpr>(expr))expression(unary->operand);
        else if(auto cast=std::dynamic_pointer_cast<CastExpr>(expr))expression(cast->value);
        else if(auto cond=std::dynamic_pointer_cast<ConditionalExpr>(expr)){expression(cond->condition);auto before=flow_;expression(cond->thenExpr);auto thenFlow=flow_;flow_=before;expression(cond->elseExpr);flow_.merge(thenFlow);}
        else if(auto comp=std::dynamic_pointer_cast<ComprehensionExpr>(expr)){expression(comp->source);auto saved=names_;const auto id=identity(comp.get());names_[comp->varName]=id;auto before=flow_;expression(comp->filter);expression(comp->body);flow_.merge(before);flow_.leave(id);names_=std::move(saved);}
        else if(auto array=std::dynamic_pointer_cast<ArrayExpr>(expr))for(const auto& value:array->elements)expression(value);
        else if(auto record=std::dynamic_pointer_cast<AnonymousRecordExpr>(expr))for(const auto& field:record->fields)expression(field.initializer);
        else if(auto interpolation=std::dynamic_pointer_cast<InterpolatedStringExpr>(expr))for(const auto& part:interpolation->parts)expression(part);
        else if(auto lambda=std::dynamic_pointer_cast<LambdaExpr>(expr)) {
            auto saved=names_;const auto id=identity(lambda.get());for(const auto& parameter:lambda->parameters)names_[parameter]=id;
            auto before=flow_;expression(lambda->body);flow_.merge(before);flow_.leave(id);names_=std::move(saved);
        }
    }
    void scoped(const StmtPtr& stmt) {
        auto saved=names_;locals_.emplace_back();statement(stmt);
        for(auto id:locals_.back()){flow_.leave(id);closureLoans_.erase(id);}
        locals_.pop_back();names_=std::move(saved);
    }
    void loopPass(const WhileStmt& loop) {
        loops_.push_back({locals_.size(),flow_});
        scoped(loop.body);
        auto abrupt=std::move(loops_.back().abrupt);loops_.pop_back();
        flow_.merge(abrupt);
    }
    void abruptExit() {
        if(loops_.empty())return;
        auto state=flow_;
        for(auto i=loops_.back().boundary;i<locals_.size();++i)
            for(auto id:locals_[i])state.leave(id);
        loops_.back().abrupt.merge(state);
    }
    void statement(const StmtPtr& stmt) {
        if(!stmt)return;
        if(auto let=std::dynamic_pointer_cast<LetStmt>(stmt)) {
            expression(let->initializer);auto origins=source(let->initializer);
            const auto id=identity(let.get());
            if(auto lambda=std::dynamic_pointer_cast<LambdaExpr>(let->initializer)){
                // Bounded shared capture: require one direct const &scalar
                // origin, no other address exposure of the owner anywhere
                // in this function, and no first-class use of the reference.
                // This deliberately conservative proof excludes hidden raw
                // aliases, reference rebinding, argument/aggregate escape.
                for(const auto& original:lambda->borrowedCaptureSources){
                    const auto reference=lookup(original);
                    auto origin=referenceOrigins_.find(reference);
                    if(origin==referenceOrigins_.end()||addressExposures_[origin->second]!=1||
                       referenceValueUses_.count(reference)){
                        if(report_)diagnostics_.error("NQR-A4206",lambda->span,
                            "borrowed closure capture lacks a unique local shared scalar origin",
                            "declare const view: &int = &local; use view only through read-only dereference and do not expose another address of local");
                        continue;
                    }
                    origins.insert(origin->second);
                }
                if(!origins.empty())closureLoans_.insert(id);
            }else if(let->isClosureSharedBorrowSource&&capturedReferences_.count(id)){
                if(auto origin=referenceOrigins_.find(id);origin!=referenceOrigins_.end())
                    origins.insert(origin->second);
            }
            names_[let->name]=id;
            if(let->isConst)constBindings_.insert(id);
            if(functionScope_)functionLocals_.insert(id);
            if(!locals_.empty())locals_.back().push_back(id);
            if(sliceType(let->annotation)||!origins.empty())slices_.insert(id);
            flow_.bind(id,std::move(origins));
        } else if(auto block=std::dynamic_pointer_cast<BlockStmt>(stmt)) {
            auto saved=names_;locals_.emplace_back();
            for(const auto& child:block->statements)statement(child);
            for(auto id:locals_.back()){flow_.leave(id);closureLoans_.erase(id);}
            locals_.pop_back();names_=std::move(saved);
        } else if(auto branch=std::dynamic_pointer_cast<IfStmt>(stmt)) {
            expression(branch->condition);const auto before=flow_;
            scoped(branch->thenBranch);auto thenFlow=flow_;flow_=before;
            scoped(branch->elseBranch);flow_.merge(thenFlow);
        } else if(auto loop=std::dynamic_pointer_cast<WhileStmt>(stmt)) {
            const auto before=flow_;auto head=before;
            const bool reporting=report_;report_=false;
            bool converged=false;
            for(unsigned iteration=0;iteration<128;++iteration) {
                flow_=head;expression(loop->condition);loopPass(*loop);
                flow_.merge(before);flow_.merge(head);
                if(flow_==head){converged=true;break;}head=flow_;
            }
            report_=reporting;
            if(!converged&&report_)diagnostics_.error("NQR-A4203",loop->span,"borrow analysis exceeded its loop convergence limit","simplify view rebindings in this loop");
            flow_=head;expression(loop->condition);auto exit=flow_;loopPass(*loop);flow_.merge(exit);flow_.merge(head);
        } else if(auto def=std::dynamic_pointer_cast<DeferStmt>(stmt))scoped(def->action);
        else if(std::dynamic_pointer_cast<BreakStmt>(stmt)||std::dynamic_pointer_cast<ContinueStmt>(stmt))abruptExit();
        else if(auto expr=std::dynamic_pointer_cast<ExprStmt>(stmt))expression(expr->expr);
        else if(auto ret=std::dynamic_pointer_cast<ReturnStmt>(stmt)){
            expression(ret->value);
            if(functionScope_){
                const auto origins=source(ret->value);
                for(const auto origin:origins)if(functionLocals_.count(origin)){
                    diagnostics_.error("NQR-A4204",ret->span,
                        "borrowed view escapes storage owned by this function",
                        "return owned data or borrow storage supplied by the caller");
                    break;
                }
            }
        }
        else if(auto thrown=std::dynamic_pointer_cast<ThrowStmt>(stmt))expression(thrown->value);
    }
    Diagnostics& diagnostics_;LoanFlow flow_;bool report_=true;
    std::unordered_map<const void*,BindingId> identities_;
    std::unordered_map<std::string,BindingId> fieldIdentities_;
    std::unordered_map<std::string,BindingId> names_;
    std::unordered_map<std::string,BindingId> collectNames_;
    std::unordered_set<BindingId> slices_;
    std::unordered_set<BindingId> functionLocals_;
    std::vector<std::vector<BindingId>> locals_;
    std::vector<std::vector<BindingId>> collectLocals_;
    std::unordered_map<BindingId,std::size_t> lastUse_;
    std::unordered_map<BindingId,Span> lastUseSpan_;
    std::unordered_map<BindingId,BindingId> referenceOrigins_;
    std::unordered_map<BindingId,std::size_t> addressExposures_;
    std::unordered_set<BindingId> referenceValueUses_,capturedReferences_,closureLoans_,constBindings_;
    struct LoopState { std::size_t boundary;LoanFlow abrupt; };
    std::vector<LoopState> loops_;
    BindingId nextIdentity_=1;
    bool functionScope_=false;
};
} // namespace noe::detail
