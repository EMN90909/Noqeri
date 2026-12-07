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
    void collectExpression(const ExprPtr& expr) {
        if(!expr)return;
        if(auto name=std::dynamic_pointer_cast<NameExpr>(expr)) {
            const auto id=collectLookup(name->name);
            if(id){
                const auto position=usePosition(name->span);
                if(position>=lastUse_[id]){lastUse_[id]=position;lastUseSpan_[id]=name->span;}
            }
        }
        if(auto binary=std::dynamic_pointer_cast<BinaryExpr>(expr)) {
            collectExpression(binary->left);collectExpression(binary->right);
        } else if(auto call=std::dynamic_pointer_cast<CallExpr>(expr)) {
            collectExpression(call->callee);for(const auto& arg:call->args)collectExpression(arg);
        } else if(auto index=std::dynamic_pointer_cast<IndexExpr>(expr)) {
            collectExpression(index->object);collectExpression(index->index);
        } else if(auto member=std::dynamic_pointer_cast<MemberExpr>(expr)) collectExpression(member->object);
        else if(auto unary=std::dynamic_pointer_cast<UnaryExpr>(expr)) collectExpression(unary->operand);
        else if(auto cast=std::dynamic_pointer_cast<CastExpr>(expr)) collectExpression(cast->value);
        else if(auto cond=std::dynamic_pointer_cast<ConditionalExpr>(expr)){collectExpression(cond->condition);collectExpression(cond->thenExpr);collectExpression(cond->elseExpr);}
        else if(auto comp=std::dynamic_pointer_cast<ComprehensionExpr>(expr)){collectExpression(comp->source);collectExpression(comp->filter);collectExpression(comp->body);}
        else if(auto array=std::dynamic_pointer_cast<ArrayExpr>(expr))for(const auto& value:array->elements)collectExpression(value);
        else if(auto record=std::dynamic_pointer_cast<AnonymousRecordExpr>(expr))for(const auto& field:record->fields)collectExpression(field.initializer);
        else if(auto interpolation=std::dynamic_pointer_cast<InterpolatedStringExpr>(expr))for(const auto& part:interpolation->parts)collectExpression(part);
        else if(auto lambda=std::dynamic_pointer_cast<LambdaExpr>(expr))collectExpression(lambda->body);
    }
    void collectStatement(const StmtPtr& stmt) {
        if(!stmt)return;
        if(auto let=std::dynamic_pointer_cast<LetStmt>(stmt)) {
            collectExpression(let->initializer);
            const auto id=identity(let.get());collectNames_[let->name]=id;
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
                   member->member=="borrow"||member->member=="mut_borrow"||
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
    static bool isMoveOrReleaseCall(const CallExpr& call) {
        if(auto n=std::dynamic_pointer_cast<NameExpr>(call.callee)) {
            return n->name=="move"||n->name=="free"||n->name=="destroy"||n->name=="close";
        }
        if(auto m=std::dynamic_pointer_cast<MemberExpr>(call.callee)) {
            return m->member=="destroy"||m->member=="close"||m->member=="free";
        }
        return false;
    }
    static bool isExclusiveBorrowExpr(const ExprPtr& expr) {
        if(auto call=std::dynamic_pointer_cast<CallExpr>(expr)) {
            if(call->builtinText=="mut_borrow")return true;
            if(auto m=std::dynamic_pointer_cast<MemberExpr>(call->callee);m&&m->member=="mut_borrow")return true;
        }
        return false;
    }
    void checkReadable(const NameExpr& nameExpr) {
        const auto id=lookup(nameExpr.name);
        if(!id)return;
        if(report_&&flow_.isMoved(id)) {
            diagnostics_.error("NQR-L4109",nameExpr.span,
                "use of moved or released value '"+nameExpr.name+"'",
                "clone/copy before moving, or rebind '"+nameExpr.name+"' before reading it again");
        }
    }
    void expression(const ExprPtr& expr) {
        if(!expr)return;
        if(auto name=std::dynamic_pointer_cast<NameExpr>(expr)) {
            checkReadable(*name);
            return;
        }
        if(auto binary=std::dynamic_pointer_cast<BinaryExpr>(expr)) {
            if(binary->op==TokenKind::Equal) {
                expression(binary->right);
                const auto id=root(binary->left);
                auto origins=source(binary->right);
                const bool exclusive=isExclusiveBorrowExpr(binary->right);
                const bool directBinding=std::dynamic_pointer_cast<NameExpr>(binary->left)!=nullptr||
                    std::dynamic_pointer_cast<MemberExpr>(binary->left)!=nullptr;
                const bool rebind=id&&directBinding&&
                    (slices_.count(id)||flow_.isView(id)||!origins.empty());
                write(binary->left,rebind);
                if(directBinding&&id) flow_.markOwned(id);
                if(rebind) {
                    if(report_&&!origins.empty()) {
                        if(exclusive&&flow_.conflictsWithExclusiveBorrow(origins,id)) {
                            diagnostics_.error("NQR-A4206",binary->span,
                                "cannot mutably borrow storage while another borrow is live",
                                "finish the active borrow before taking an exclusive mutable borrow");
                        } else if(!exclusive&&flow_.conflictsWithSharedBorrow(origins,id)) {
                            diagnostics_.error("NQR-A4205",binary->span,
                                "cannot immutably borrow storage while it is mutably borrowed",
                                "finish the active mutable borrow before taking a shared borrow");
                        }
                    }
                    flow_.bind(id,std::move(origins),exclusive);
                }
                if(!directBinding) expression(binary->left);
            } else {
                expression(binary->left);
                auto before=flow_;expression(binary->right);
                if(binary->op==TokenKind::AndAnd||binary->op==TokenKind::OrOr||binary->op==TokenKind::QuestionQuestion)flow_.merge(before);
            }
        } else if(auto call=std::dynamic_pointer_cast<CallExpr>(expr)) {
            if(isMoveOrReleaseCall(*call)) {
                ExprPtr targetExpr;
                if(!call->args.empty()) targetExpr=call->args.front();
                else if(auto m=std::dynamic_pointer_cast<MemberExpr>(call->callee)) targetExpr=m->object;
                const auto tid=root(targetExpr);
                if(tid) {
                    expireNonLexicalLoans(call);
                    if(report_&&flow_.isMoved(tid)) {
                        diagnostics_.error("NQR-L4110",call->span,
                            "value was already moved or released (double-move/double-free)",
                            "remove the duplicate move/release or re-initialize the binding");
                    } else if(report_&&flow_.conflicts(tid,false)) {
                        diagnostics_.error("NQR-A4207",call->span,
                            "cannot move or release storage while a borrow is still live",
                            "ensure all borrowed views finish their last read before moving or releasing");
                    }
                    flow_.markMoved(tid);
                }
                return;
            }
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
            if(call->inlineLambdaCollection&&call->args.size()>1)write(call->args[1]);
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
            auto saved=names_;const auto id=identity(lambda.get());names_[lambda->parameter]=id;
            auto before=flow_;expression(lambda->body);flow_.merge(before);flow_.leave(id);names_=std::move(saved);
        }
    }
    void scoped(const StmtPtr& stmt) {
        auto saved=names_;locals_.emplace_back();statement(stmt);
        for(auto id:locals_.back())flow_.leave(id);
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
            const bool exclusive=isExclusiveBorrowExpr(let->initializer);
            auto id=identity(let.get());names_[let->name]=id;
            if(functionScope_)functionLocals_.insert(id);
            if(!locals_.empty())locals_.back().push_back(id);
            if(sliceType(let->annotation)||!origins.empty())slices_.insert(id);
            if(report_&&!origins.empty()) {
                if(exclusive&&flow_.conflictsWithExclusiveBorrow(origins,id)) {
                    diagnostics_.error("NQR-A4206",let->span,
                        "cannot mutably borrow storage while another borrow is live",
                        "finish the active borrow before taking an exclusive mutable borrow");
                } else if(!exclusive&&flow_.conflictsWithSharedBorrow(origins,id)) {
                    diagnostics_.error("NQR-A4205",let->span,
                        "cannot immutably borrow storage while it is mutably borrowed",
                        "finish the active mutable borrow before taking a shared borrow");
                }
            }
            flow_.bind(id,std::move(origins),exclusive);
        } else if(auto block=std::dynamic_pointer_cast<BlockStmt>(stmt)) {
            auto saved=names_;locals_.emplace_back();
            for(const auto& child:block->statements)statement(child);
            for(auto id:locals_.back())flow_.leave(id);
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
    struct LoopState { std::size_t boundary;LoanFlow abrupt; };
    std::vector<LoopState> loops_;
    BindingId nextIdentity_=1;
    bool functionScope_=false;
};
} // namespace noe::detail
