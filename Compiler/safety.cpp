#include "noe.hpp"
#include <memory>
#include <string>
#include <unordered_set>

namespace noe {
namespace {
std::string calleeName(const ExprPtr& e) {
    if(auto n=std::dynamic_pointer_cast<NameExpr>(e))return n->name;
    if(auto m=std::dynamic_pointer_cast<MemberExpr>(e))
        if(auto n=std::dynamic_pointer_cast<NameExpr>(m->object))return n->name+"."+m->member;
    return {};
}
bool rawThreadBoundary(const std::string& name) {
    return name=="threadSpawn"||name=="thread_spawn"||name=="threadDetach"||name=="thread_detach";
}
bool atomicPrimitive(const std::string& name) {
    return name.rfind("atomic.",0)==0||name=="atomicLoad"||name=="atomicStore"||
           name=="atomicExchange"||name=="atomicCompareExchange"||name=="atomicFence";
}
class Annotator {
public:
    Annotator(Diagnostics& diagnostics,bool allowUnsafe,bool threadsOnly=false)
        :diagnostics_(diagnostics),allowUnsafe_(allowUnsafe),threadsOnly_(threadsOnly){}
    void program(const Program& program) {
        for(const auto& s:program.statements)
            if(auto fn=std::dynamic_pointer_cast<FunctionStmt>(s);fn&&fn->isExtern)externs_.insert(fn->name);
        for(const auto& s:program.statements) {
            if(auto fn=std::dynamic_pointer_cast<FunctionStmt>(s)) {
                if(!fn->isExtern&&!fn->isForward)statement(fn->body);
            }else statement(s);
        }
    }
private:
    void requireUnsafe(Span span,const std::string& operation,bool thread=false) {
        if(allowUnsafe_||unsafeDepth_>0||(threadsOnly_&&!thread))return;
        diagnostics_.error(thread?"NQR-R4301":"NQR-S3100",span,operation+" requires an explicit unsafe block",
            thread?"raw thread entry/context addresses cannot establish Send/Sync; use a trusted unsafe boundary":"wrap only the smallest raw-memory or foreign operation in unsafe { ... }");
    }
    void expression(const ExprPtr& e) {
        if(!e)return;
        if(auto index=std::dynamic_pointer_cast<IndexExpr>(e)) {
            expression(index->object);expression(index->index);
            if(index->baseIsPointer&&!index->baseIsReference&&!index->cursor.enabled)requireUnsafe(index->span,"raw pointer indexing");
        } else if(auto unary=std::dynamic_pointer_cast<UnaryExpr>(e)) {
            expression(unary->operand);
            if(unary->op==TokenKind::Star&&!unary->baseIsReference)requireUnsafe(unary->span,"raw pointer dereference");
        } else if(auto binary=std::dynamic_pointer_cast<BinaryExpr>(e)) {
            expression(binary->left);expression(binary->right);
        } else if(auto cond=std::dynamic_pointer_cast<ConditionalExpr>(e)) {
            expression(cond->condition);expression(cond->thenExpr);expression(cond->elseExpr);
        } else if(auto comp=std::dynamic_pointer_cast<ComprehensionExpr>(e)) {
            expression(comp->source);expression(comp->filter);expression(comp->body);
        } else if(auto call=std::dynamic_pointer_cast<CallExpr>(e)) {
            expression(call->callee);for(const auto& arg:call->args)expression(arg);
            const auto name=calleeName(call->callee);
            // SendSyncChecker performs the type-aware thread-boundary proof.
            // Do not reject a safe value transfer before that pass runs.
            if(rawThreadBoundary(name)){}
            else if(call->rawSliceSource)requireUnsafe(call->span,"slice constructed from a raw pointer");
            else if(name=="asm"||name=="intrinsic")requireUnsafe(call->span,"machine intrinsic or inline assembly");
            else if(atomicPrimitive(name))requireUnsafe(call->span,"raw atomic memory access");
            else if(name=="host"||name=="abi"){
                bool thread=false;
                if(!call->args.empty())
                    if(auto literal=std::dynamic_pointer_cast<LiteralExpr>(call->args.front()))
                        if(auto service=std::get_if<std::string>(&literal->value))thread=rawThreadBoundary(*service);
                requireUnsafe(call->span,thread?"raw thread transfer":"untyped host/ABI call",thread);
            }else if(externs_.count(name))requireUnsafe(call->span,"foreign function call '"+name+"'");
        } else if(auto cast=std::dynamic_pointer_cast<CastExpr>(e)) {
            expression(cast->value);
            if(cast->rawPointerConversion)requireUnsafe(cast->span,"raw pointer conversion");
        } else if(auto member=std::dynamic_pointer_cast<MemberExpr>(e)) {
            expression(member->object);
            if(member->baseIsPointer&&!member->baseIsReference)requireUnsafe(member->span,"raw pointer member access");
        } else if(auto array=std::dynamic_pointer_cast<ArrayExpr>(e))for(const auto& item:array->elements)expression(item);
        else if(auto record=std::dynamic_pointer_cast<AnonymousRecordExpr>(e))for(const auto& field:record->fields)expression(field.initializer);
        else if(auto interpolation=std::dynamic_pointer_cast<InterpolatedStringExpr>(e))for(const auto& part:interpolation->parts)expression(part);
        else if(auto lambda=std::dynamic_pointer_cast<LambdaExpr>(e))expression(lambda->body);
    }
    void statement(const StmtPtr& s) {
        if(!s)return;
        if(auto let=std::dynamic_pointer_cast<LetStmt>(s))expression(let->initializer);
        else if(auto expr=std::dynamic_pointer_cast<ExprStmt>(s))expression(expr->expr);
        else if(auto ret=std::dynamic_pointer_cast<ReturnStmt>(s))expression(ret->value);
        else if(auto thrown=std::dynamic_pointer_cast<ThrowStmt>(s))expression(thrown->value);
        else if(auto def=std::dynamic_pointer_cast<DeferStmt>(s))statement(def->action);
        else if(auto block=std::dynamic_pointer_cast<BlockStmt>(s)) {
            if(block->isUnsafe)++unsafeDepth_;
            for(const auto& child:block->statements)statement(child);
            if(block->isUnsafe)--unsafeDepth_;
        } else if(auto branch=std::dynamic_pointer_cast<IfStmt>(s)) {
            expression(branch->condition);statement(branch->thenBranch);statement(branch->elseBranch);
        } else if(auto loop=std::dynamic_pointer_cast<WhileStmt>(s)) {
            expression(loop->condition);statement(loop->body);
        }
    }
    Diagnostics& diagnostics_;
    bool allowUnsafe_,threadsOnly_;
    std::size_t unsafeDepth_=0;
    std::unordered_set<std::string> externs_;
};
} // namespace

bool SafetyAnnotator::check(const Program& program,Diagnostics& diagnostics,bool allowUnsafe)const {
    const auto before=diagnostics.items().size();
    Annotator(diagnostics,allowUnsafe).program(program);
    return diagnostics.items().size()==before;
}

bool SecurityContractChecker::check(const Program& program,Diagnostics& diagnostics)const {
    const auto before=diagnostics.items().size();
    for(const auto& statement:program.statements) {
        const auto fn=std::dynamic_pointer_cast<FunctionStmt>(statement);
        if(!fn)continue;
        if(fn->abiName&&*fn->abiName!="C") {
            diagnostics.error("NQR-TIB1004",fn->span,
                "secure mode permits only the stable C foreign ABI, found '"+*fn->abiName+"'",
                "use @abi(\"C\") and keep the call inside an explicit unsafe block");
        }
        if(fn->isExtern&&(!fn->abiName||*fn->abiName!="C")) {
            diagnostics.error("NQR-TIB1004",fn->span,
                "secure mode requires every foreign declaration to specify @abi(\"C\")",
                "add @abi(\"C\") immediately before the extern declaration and isolate calls in unsafe { ... }");
        }
    }
    return diagnostics.items().size()==before;
}
} // namespace noe
