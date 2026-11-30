#pragma once
#include "ast.hpp"
#include "loan_flow.hpp"
#include <unordered_map>
#include <unordered_set>

namespace noe::detail {
class LexicalLoanChecker {
public:
    explicit LexicalLoanChecker(Diagnostics& diagnostics):diagnostics_(diagnostics){}
    void function(const FunctionStmt& fn) {
        for(const auto& param:fn.params) {
            auto id=identity(&param);names_[param.name]=id;
            if(sliceType(param.annotation))slices_.insert(id);
        }
        statement(fn.body);
    }
    void entry(const Program& program) {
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
            const auto key=path(expr);
            if(key.empty())return root(member->object);
            auto result=fieldIdentities_.emplace(key,nextIdentity_++);
            return result.first->second;
        }
        return 0;
    }
    LoanRoots source(const ExprPtr& expr) {
        if(auto name=std::dynamic_pointer_cast<NameExpr>(expr)) {
            auto id=lookup(name->name);
            if(slices_.count(id)||flow_.isView(id))return flow_.roots(id);
        }
        if(auto call=std::dynamic_pointer_cast<CallExpr>(expr);call&&!call->args.empty()) {
            if(auto name=std::dynamic_pointer_cast<NameExpr>(call->callee);name&&name->name=="slice")
                return flow_.roots(root(call->args.front()));
        }
        return {};
    }
    void write(const ExprPtr& target,bool rebind=false) {
        if(report_&&flow_.conflicts(root(target),rebind))
            diagnostics_.error("NQR-A4201",target->span,"cannot mutate storage while a conflicting borrow/view is live","end the view's scope before mutating the owner, or use a single writable view");
    }
    void expression(const ExprPtr& expr) {
        if(!expr)return;
        if(auto binary=std::dynamic_pointer_cast<BinaryExpr>(expr)) {
            if(binary->op==TokenKind::Equal) {
                expression(binary->right);
                auto name=std::dynamic_pointer_cast<NameExpr>(binary->left);
                const auto id=name?lookup(name->name):0;
                const bool rebind=id&&(slices_.count(id)||flow_.isView(id));
                write(binary->left,rebind);
                if(rebind)flow_.bind(id,source(binary->right));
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
            if(call->inlineLambdaCollection&&call->args.size()>1)write(call->args[1]);
        } else if(auto index=std::dynamic_pointer_cast<IndexExpr>(expr)) {expression(index->object);expression(index->index);}
        else if(auto member=std::dynamic_pointer_cast<MemberExpr>(expr))expression(member->object);
        else if(auto unary=std::dynamic_pointer_cast<UnaryExpr>(expr))expression(unary->operand);
        else if(auto cast=std::dynamic_pointer_cast<CastExpr>(expr))expression(cast->value);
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
            auto id=identity(let.get());names_[let->name]=id;
            if(!locals_.empty())locals_.back().push_back(id);
            if(sliceType(let->annotation)||!origins.empty())slices_.insert(id);
            flow_.bind(id,std::move(origins));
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
        } else if(std::dynamic_pointer_cast<BreakStmt>(stmt)||std::dynamic_pointer_cast<ContinueStmt>(stmt))abruptExit();
        else if(auto expr=std::dynamic_pointer_cast<ExprStmt>(stmt))expression(expr->expr);
        else if(auto ret=std::dynamic_pointer_cast<ReturnStmt>(stmt))expression(ret->value);
        else if(auto thrown=std::dynamic_pointer_cast<ThrowStmt>(stmt))expression(thrown->value);
    }
    Diagnostics& diagnostics_;LoanFlow flow_;bool report_=true;
    std::unordered_map<const void*,BindingId> identities_;
    std::unordered_map<std::string,BindingId> fieldIdentities_;
    std::unordered_map<std::string,BindingId> names_;
    std::unordered_set<BindingId> slices_;
    std::vector<std::vector<BindingId>> locals_;
    struct LoopState { std::size_t boundary;LoanFlow abrupt; };
    std::vector<LoopState> loops_;
    BindingId nextIdentity_=1;
};
} // namespace noe::detail
