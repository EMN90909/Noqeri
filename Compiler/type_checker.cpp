#include "noe.hpp"
#include <algorithm>
#include <functional>
#include <limits>
#include <memory>

namespace noe {
namespace {
Type simple(TypeKind kind){Type t;t.kind=kind;return t;}
std::string calleeName(const ExprPtr& expr){
    if(auto n=std::dynamic_pointer_cast<NameExpr>(expr))return n->name;
    if(auto m=std::dynamic_pointer_cast<MemberExpr>(expr)){
        if(auto n=std::dynamic_pointer_cast<NameExpr>(m->object))return n->name+"."+m->member;
    }
    return {};
}
std::optional<std::string> literalString(const ExprPtr& expr){
    auto l=std::dynamic_pointer_cast<LiteralExpr>(expr);
    if(!l)return std::nullopt;
    if(auto s=std::get_if<std::string>(&l->value))return *s;
    return std::nullopt;
}
std::optional<std::int64_t> literalInteger(const ExprPtr& expr){
    if(auto l=std::dynamic_pointer_cast<LiteralExpr>(expr)){
        if(auto n=std::get_if<std::int64_t>(&l->value))return *n;
    }
    if(auto u=std::dynamic_pointer_cast<UnaryExpr>(expr)){
        auto value=literalInteger(u->operand);
        if(!value)return std::nullopt;
        if(u->op==TokenKind::Plus)return *value;
        if(u->op==TokenKind::Minus){
            if(*value==std::numeric_limits<std::int64_t>::min())return std::nullopt;
            return -*value;
        }
    }
    return std::nullopt;
}
bool literalFitsInteger(const Type& target,std::int64_t value){
    if(target.bitWidth>0&&target.bitWidth<64){
        const bool isSigned=(target.kind==TypeKind::I8||target.kind==TypeKind::I16||target.kind==TypeKind::I32||target.kind==TypeKind::I64);
        if(isSigned){
            const std::int64_t minVal=-(1LL<<(target.bitWidth-1));
            const std::int64_t maxVal=(1LL<<(target.bitWidth-1))-1;
            return value>=minVal&&value<=maxVal;
        }
        return value>=0&&static_cast<std::uint64_t>(value)<(1ULL<<target.bitWidth);
    }
    switch(target.kind){
        case TypeKind::U8:return value>=0&&value<=std::numeric_limits<std::uint8_t>::max();
        case TypeKind::U16:return value>=0&&value<=std::numeric_limits<std::uint16_t>::max();
        case TypeKind::U32:return value>=0&&static_cast<std::uint64_t>(value)<=std::numeric_limits<std::uint32_t>::max();
        case TypeKind::U64:case TypeKind::Usize:return value>=0;
        case TypeKind::I8:return value>=std::numeric_limits<std::int8_t>::min()&&value<=std::numeric_limits<std::int8_t>::max();
        case TypeKind::I16:return value>=std::numeric_limits<std::int16_t>::min()&&value<=std::numeric_limits<std::int16_t>::max();
        case TypeKind::I32:return value>=std::numeric_limits<std::int32_t>::min()&&value<=std::numeric_limits<std::int32_t>::max();
        case TypeKind::I64:case TypeKind::Isize:case TypeKind::Int:return true;
        default:return false;
    }
}
bool canAssignValue(const Type& target,const Type& value,const ExprPtr& expr){
    if(canAssign(target,value))return true;
    if(target.kind==TypeKind::Pointer&&target.isReference&&!target.isMutableReference&&
       value.kind==TypeKind::Pointer&&target.pointee&&value.pointee&&*target.pointee==*value.pointee){
        if(auto u=std::dynamic_pointer_cast<UnaryExpr>(expr);u&&u->op==TokenKind::Ampersand)return true;
    }
    if(target.isInteger()&&value.isInteger()){
        if(auto literal=literalInteger(expr))return literalFitsInteger(target,*literal);
    }
    return false;
}
}


// Deliberately bounded callsite inference: direct scalar literals only.
// No guessed dataflow, inferred recursion, promoted mixed numeric types,
// dynamic typing, or hidden runtime specialization.
static std::optional<Type> privateLiteralParameterType(const ExprPtr& expression) {
    if(auto literal=std::dynamic_pointer_cast<LiteralExpr>(expression)){
        if(std::holds_alternative<std::int64_t>(literal->value))return simple(TypeKind::Int);
        if(std::holds_alternative<double>(literal->value))return simple(TypeKind::Float);
        if(std::holds_alternative<bool>(literal->value))return simple(TypeKind::Bool);
        if(std::holds_alternative<std::string>(literal->value))return simple(TypeKind::String);
    }
    if(auto unary=std::dynamic_pointer_cast<UnaryExpr>(expression)){
        if(unary->op==TokenKind::Minus||unary->op==TokenKind::Plus){
            auto value=privateLiteralParameterType(unary->operand);
            if(value&&value->isNumeric())return value;
        }
    }
    return std::nullopt;
}


// Inspect later statements in lexical order. An append in a nested if/loop
// is sufficient evidence, but an append to a shadowing local is not.
// Keeping the fixed-array default avoids silently changing existing APIs.
struct GrowableAppendEvidence {
    bool found=false;
    std::optional<Type> literalElement;
};

void collectGrowableAppendEvidence(const std::vector<StmtPtr>& statements,
                                   std::size_t first,
                                   const std::string& name,
                                   GrowableAppendEvidence& evidence) {
    for(std::size_t i=first;i<statements.size();++i) {
        const StmtPtr& stmt=statements[i];
        // A declaration in this lexical block hides the outer binding from
        // that point onward. A nested declaration only shadows its own block.
        if(auto binding=std::dynamic_pointer_cast<LetStmt>(stmt);
           binding && binding->name==name)break;

        if(auto expression=std::dynamic_pointer_cast<ExprStmt>(stmt)) {
            const auto call=std::dynamic_pointer_cast<CallExpr>(expression->expr);
            const auto member=call?std::dynamic_pointer_cast<MemberExpr>(call->callee):nullptr;
            const auto receiver=member?std::dynamic_pointer_cast<NameExpr>(member->object):nullptr;
            if(receiver && receiver->name==name && (member->member=="append" || member->member=="push")) {
                evidence.found=true;
                if(call->args.size()==1 && !evidence.literalElement) {
                    const auto candidate=privateLiteralParameterType(call->args.front());
                    if(candidate && (candidate->kind==TypeKind::Int ||
                                     candidate->kind==TypeKind::Float ||
                                     candidate->kind==TypeKind::Bool))
                        evidence.literalElement=*candidate;
                }
            }
        }

        auto visitNested=[&](const StmtPtr& nested) {
            if(!nested)return;
            if(auto block=std::dynamic_pointer_cast<BlockStmt>(nested))
                collectGrowableAppendEvidence(block->statements,0,name,evidence);
            else
                collectGrowableAppendEvidence(std::vector<StmtPtr>{nested},0,name,evidence);
        };
        if(auto block=std::dynamic_pointer_cast<BlockStmt>(stmt))
            collectGrowableAppendEvidence(block->statements,0,name,evidence);
        else if(auto condition=std::dynamic_pointer_cast<IfStmt>(stmt)) {
            visitNested(condition->thenBranch);
            visitNested(condition->elseBranch);
        }else if(auto loop=std::dynamic_pointer_cast<WhileStmt>(stmt))
            visitNested(loop->body);
        // Function declarations are not closures over local list handles.
    }
}

void markGrowableIntLists(const std::vector<StmtPtr>& statements) {
    for(std::size_t i=0;i<statements.size();++i) {
        const StmtPtr& stmt=statements[i];
    if(auto binding=std::dynamic_pointer_cast<LetStmt>(stmt)) {
            if(!binding->annotation && !binding->isConst &&
               std::dynamic_pointer_cast<ArrayExpr>(binding->initializer)) {
                GrowableAppendEvidence evidence;
                collectGrowableAppendEvidence(statements,i+1,binding->name,evidence);
                if(evidence.found) {
                    binding->inferredGrowableIntList=true;
                    binding->inferredGrowableList=true;
                    if(evidence.literalElement)
                        binding->inferredGrowableElementType=*evidence.literalElement;
                }
            }
        }
        if(auto block=std::dynamic_pointer_cast<BlockStmt>(stmt))
            markGrowableIntLists(block->statements);
        else if(auto fn=std::dynamic_pointer_cast<FunctionStmt>(stmt)) {
            if(fn->body)markGrowableIntLists(fn->body->statements);
        }else if(auto loop=std::dynamic_pointer_cast<WhileStmt>(stmt)) {
            if(auto block=std::dynamic_pointer_cast<BlockStmt>(loop->body))
                markGrowableIntLists(block->statements);
        }else if(auto condition=std::dynamic_pointer_cast<IfStmt>(stmt)) {
            if(auto yes=std::dynamic_pointer_cast<BlockStmt>(condition->thenBranch))
                markGrowableIntLists(yes->statements);
            if(auto no=std::dynamic_pointer_cast<BlockStmt>(condition->elseBranch))
                markGrowableIntLists(no->statements);
        }
    }
}

TypeChecker::TypeChecker(Diagnostics& diagnostics):diagnostics_(diagnostics){pushScope();currentReturn_=simple(TypeKind::Void);}
void TypeChecker::pushScope(){scopes_.push_back({});constScopes_.push_back({});movedScopes_.push_back({});lambdaScopes_.push_back({});}
void TypeChecker::popScope(){scopes_.pop_back();constScopes_.pop_back();movedScopes_.pop_back();lambdaScopes_.pop_back();}
void TypeChecker::define(const std::string&name,Type type,bool isConst,Span span){auto&scope=scopes_.back();auto&cs=constScopes_.back();if(scope.count(name))diagnostics_.error("NOE-T3003",span,"symbol '"+name+"' is already defined in this scope");else{scope[name]=std::move(type);cs[name]=isConst;}}
std::optional<Type> TypeChecker::resolve(const std::string&name)const{for(auto it=scopes_.rbegin();it!=scopes_.rend();++it){auto f=it->find(name);if(f!=it->end())return f->second;}return std::nullopt;}
std::shared_ptr<LambdaExpr> TypeChecker::resolveLambda(const std::string&name)const{for(std::size_t i=scopes_.size();i>0;--i){if(!scopes_[i-1].count(name))continue;auto f=lambdaScopes_[i-1].find(name);return f==lambdaScopes_[i-1].end()?nullptr:f->second;}return {};}
bool TypeChecker::isConstSymbol(const std::string&name)const{for(auto it=constScopes_.rbegin();it!=constScopes_.rend();++it){auto f=it->find(name);if(f!=it->end())return f->second;}return false;}
bool TypeChecker::isMovedSymbol(const std::string&name)const{for(std::size_t i=scopes_.size();i>0;--i)if(scopes_[i-1].count(name))return movedScopes_[i-1].count(name)!=0;return false;}
void TypeChecker::markMovedSymbol(const std::string&name){for(std::size_t i=scopes_.size();i>0;--i)if(scopes_[i-1].count(name)){movedScopes_[i-1].insert(name);return;}}

Type TypeChecker::resolveType(const std::string& name,Span span){
    if(activeGenericParams_.count(name)){Type t;t.kind=TypeKind::Generic;t.genericName=name;return t;}
    if(name.rfind("&mut ",0)==0){Type t;t.kind=TypeKind::Pointer;t.isReference=true;t.isMutableReference=true;t.pointee=std::make_shared<Type>(resolveType(name.substr(5),span));return t;}
    if(name.rfind("&",0)==0){Type t;t.kind=TypeKind::Pointer;t.isReference=true;t.isMutableReference=false;t.pointee=std::make_shared<Type>(resolveType(name.substr(1),span));return t;}
    if(name.rfind("*",0)==0){std::string rest=name.substr(1);bool vol=false;if(rest.rfind("volatile ",0)==0){vol=true;rest=rest.substr(9);}Type t;t.kind=TypeKind::Pointer;t.isVolatile=vol;t.pointee=std::make_shared<Type>(resolveType(rest,span));return t;}
    if(name.rfind("[]mut ",0)==0){Type t;t.kind=TypeKind::Slice;t.isMutableSlice=true;t.element=std::make_shared<Type>(resolveType(name.substr(6),span));return t;}
    if(name.rfind("[]",0)==0){Type t;t.kind=TypeKind::Slice;t.element=std::make_shared<Type>(resolveType(name.substr(2),span));return t;}
    if(name.size()>3&&name.front()=='['&&name.back()==']'){
        auto semi=name.rfind(';');
        if(semi!=std::string::npos){Type t;t.kind=TypeKind::Array;t.element=std::make_shared<Type>(resolveType(name.substr(1,semi-1),span));try{t.count=static_cast<std::size_t>(std::stoull(name.substr(semi+1,name.size()-semi-2),nullptr,0));}catch(...){t.count=0;}return t;}
    }
    Type t=typeFromName(name);
    if(t.kind==TypeKind::Record){
        auto record=records_.find(t.recordName);
        if(record==records_.end())diagnostics_.error("NOE-T3000",span,"unknown type '"+name+"'");
        else{t.recordSize=record->second.size;t.recordAlignment=record->second.alignment;}
    }
    return t;
}

std::optional<RecordField> TypeChecker::resolveField(const Type&base,const std::string&member)const{
    Type t=base;if(t.kind==TypeKind::Pointer&&t.pointee)t=*t.pointee;if(t.kind!=TypeKind::Record)return std::nullopt;
    auto r=records_.find(t.recordName);if(r==records_.end())return std::nullopt;for(const auto&f:r->second.fields)if(f.name==member)return f;return std::nullopt;
}

// Generic contiguous borrow protocol, not hardcoded to Iterator<T> names.
// Implementers supply exactly typed data/length/front/back fields; their
// struct may add other fields without changing the shared cursor contract.
std::optional<CursorLayout> TypeChecker::cursorLayout(const Type&base,Type* valueType)const{
    if(base.kind!=TypeKind::Pointer||!base.pointee||
       base.pointee->kind!=TypeKind::Record)return std::nullopt;
    const auto data=resolveField(base,"data");
    const auto length=resolveField(base,"length");
    const auto front=resolveField(base,"front");
    const auto back=resolveField(base,"back");
    if(!data||!length||!front||!back)return std::nullopt;
    const Type t=typeFromName(data->typeName);
    if(t.kind!=TypeKind::Pointer||!t.pointee||
       !(t.pointee->isInteger()||t.pointee->kind==TypeKind::Bool||
         t.pointee->kind==TypeKind::Float||t.pointee->kind==TypeKind::Pointer)||
       t.pointee->size()==0||t.pointee->size()>8 ||
       typeFromName(length->typeName).kind!=TypeKind::Usize||
       typeFromName(front->typeName).kind!=TypeKind::Usize||
       typeFromName(back->typeName).kind!=TypeKind::Usize||
       data->size!=8||length->size!=8||front->size!=8||back->size!=8)
        return std::nullopt;
    if(valueType)*valueType=*t.pointee;
    CursorLayout result;result.enabled=true;
    result.data=data->offset;result.length=length->offset;
    result.front=front->offset;result.back=back->offset;
    return result;
}

bool TypeChecker::bindGeneric(const Type& pattern,const Type& actual,std::unordered_map<std::string,Type>& bindings) const{
    if(pattern.kind==TypeKind::Generic){auto it=bindings.find(pattern.genericName);if(it==bindings.end()){bindings[pattern.genericName]=actual;return true;}return canAssign(it->second,actual)&&canAssign(actual,it->second);}
    if(pattern.kind!=actual.kind){if(pattern.kind==TypeKind::Unknown||actual.kind==TypeKind::Unknown)return true;return false;}
    if(pattern.kind==TypeKind::Pointer&&pattern.pointee&&actual.pointee)return bindGeneric(*pattern.pointee,*actual.pointee,bindings);
    if((pattern.kind==TypeKind::Slice||pattern.kind==TypeKind::Array)&&pattern.element&&actual.element){if(pattern.kind==TypeKind::Array&&pattern.count!=actual.count)return false;return bindGeneric(*pattern.element,*actual.element,bindings);}
    return canAssign(pattern,actual);
}
Type TypeChecker::substituteGeneric(const Type& type,const std::unordered_map<std::string,Type>& bindings) const{
    if(type.kind==TypeKind::Generic){auto it=bindings.find(type.genericName);return it==bindings.end()?type:it->second;}
    Type out=type;
    if(type.pointee)out.pointee=std::make_shared<Type>(substituteGeneric(*type.pointee,bindings));
    if(type.element)out.element=std::make_shared<Type>(substituteGeneric(*type.element,bindings));
    return out;
}

bool TypeChecker::check(const Program&program){
    markGrowableIntLists(program.statements);
    functions_.clear();records_.clear();
    functions_["print"]={std::vector<Type>{simple(TypeKind::Unknown)},simple(TypeKind::Void),{}};
    functions_["clockMillis"]={{},simple(TypeKind::I64),{}};
    functions_["platform"]={{},simple(TypeKind::String),{}};
    functions_["textLength"]={std::vector<Type>{simple(TypeKind::String)},simple(TypeKind::Usize),{}};

    for(const auto&stmt:program.statements)if(auto r=std::dynamic_pointer_cast<RecordStmt>(stmt))records_[r->name]=RecordType{};
    for(const auto&stmt:program.statements)if(auto r=std::dynamic_pointer_cast<RecordStmt>(stmt)){
        std::size_t offset=0,maxAlign=1;auto&rt=records_[r->name];
        rt.explicitAlignment=r->explicitAlignment;rt.isPacked=r->isPacked;rt.bitOrder=r->bitOrder;
        if(r->bitOrder){
            std::size_t totalBits=0;
            for(auto&field:r->fields){
                Type ft=resolveType(field.typeName,field.span);
                std::size_t bits=ft.bitWidth?ft.bitWidth:(ft.kind==TypeKind::Bool?1:ft.size()*8);
                if(bits==0){diagnostics_.error("NOE-T3020",field.span,"bitfield '"+field.name+"' has zero bit width");bits=8;}
                field.bitWidth=bits;
                totalBits+=bits;
            }
            std::size_t unitBytes=(totalBits+7)/8;
            if(unitBytes==0)unitBytes=1;
            else if(unitBytes==3)unitBytes=4;
            else if(unitBytes>4&&unitBytes<=8)unitBytes=8;
            const bool msb=(*r->bitOrder=="msb0"||*r->bitOrder=="msb");
            std::size_t bitCursor=0;
            for(auto&field:r->fields){
                field.bitUnitBytes=unitBytes;
                field.offset=0;
                field.size=unitBytes;
                field.bitOffset=msb?(unitBytes*8-bitCursor-field.bitWidth):bitCursor;
                bitCursor+=field.bitWidth;
                rt.fields.push_back(field);
            }
            rt.alignment=r->isPacked?1:std::min<std::size_t>(8,std::max<std::size_t>(1,unitBytes));
            if(r->explicitAlignment>0)rt.alignment=std::max(rt.alignment,r->explicitAlignment);
            rt.size=(unitBytes+rt.alignment-1)/rt.alignment*rt.alignment;
            r->size=rt.size;r->alignment=rt.alignment;
        }else{
            for(auto&field:r->fields){Type ft=resolveType(field.typeName,field.span);std::size_t size=ft.size(),align=r->isPacked?1:ft.alignment();if(ft.kind==TypeKind::Record){auto nested=records_.find(ft.recordName);if(nested!=records_.end()){size=nested->second.size;align=r->isPacked?1:nested->second.alignment;}}if(size==0){diagnostics_.error("NOE-T3020",field.span,"record field '"+field.name+"' has incomplete or zero-sized type '"+field.typeName+"'","use a pointer for recursive/forward record references");size=1;}offset=(offset+align-1)/align*align;field.offset=offset;field.size=size;offset+=size;maxAlign=std::max(maxAlign,align);rt.fields.push_back(field);}
            if(r->explicitAlignment>0)maxAlign=std::max(maxAlign,r->explicitAlignment);
            rt.alignment=r->isPacked?1:maxAlign;
            if(r->explicitAlignment>0)rt.alignment=std::max(rt.alignment,r->explicitAlignment);
            rt.size=(offset+rt.alignment-1)/rt.alignment*rt.alignment;r->size=rt.size;r->alignment=rt.alignment;
        }
    }

    for(const auto&stmt:program.statements)if(auto fn=std::dynamic_pointer_cast<FunctionStmt>(stmt)){
        activeGenericParams_.clear();for(const auto&g:fn->genericParams)activeGenericParams_.insert(g);
        std::vector<Type>params;for(const auto&p:fn->params)params.push_back(p.annotation?resolveType(*p.annotation,p.span):simple(TypeKind::Unknown));
        // Unknown is a temporary placeholder for a private inferred return.
        // Functions without return values resolve to void in checkStmt.
        Type ret=fn->returnType?resolveType(*fn->returnType,fn->span):
            (fn->isExport||fn->isExtern||fn->isForward||!fn->genericParams.empty()?
             simple(TypeKind::Void):simple(TypeKind::Unknown));
        FunctionType next{params,ret,fn->genericParams,fn->isExtern,fn->isExport,{},fn->isForward,fn->isNoAlloc,fn->isNoBlock};
        auto existing=functions_.find(fn->name);
        if(existing==functions_.end())functions_[fn->name]=next;
        else{
            const bool sameSignature=existing->second.params==next.params&&existing->second.result==next.result&&existing->second.genericParams==next.genericParams;
            if(!sameSignature)diagnostics_.error("NOE-T3021",fn->span,"function '"+fn->name+"' conflicts with an earlier declaration");
            else if(existing->second.isForward&&!next.isForward)functions_[fn->name]=next;
            else if(!existing->second.isForward&&next.isForward){}
            else if(existing->second.isForward&&next.isForward){}
            else if(existing->second.isExtern&&next.isExtern){}
            else diagnostics_.error("NOE-T3021",fn->span,"function '"+fn->name+"' is already declared");
        }
        activeGenericParams_.clear();
    }

    // Collect all callsites before checking bodies. Missing annotations on
    // private functions are accepted only with consistent literal evidence.
    std::vector<std::shared_ptr<CallExpr>> calls;
    std::function<void(const ExprPtr&)> gatherExpr;
    std::function<void(const StmtPtr&)> gatherStmt;
    gatherExpr=[&](const ExprPtr& expr) {
        if(!expr)return;
        if(auto call=std::dynamic_pointer_cast<CallExpr>(expr)){
            calls.push_back(call);gatherExpr(call->callee);
            for(const auto& arg:call->args)gatherExpr(arg);
        } else if(auto binary=std::dynamic_pointer_cast<BinaryExpr>(expr)){
            gatherExpr(binary->left);gatherExpr(binary->right);
        } else if(auto unary=std::dynamic_pointer_cast<UnaryExpr>(expr)){
            gatherExpr(unary->operand);
        } else if(auto cond=std::dynamic_pointer_cast<ConditionalExpr>(expr)){
            gatherExpr(cond->condition);gatherExpr(cond->thenExpr);gatherExpr(cond->elseExpr);
        } else if(auto comp=std::dynamic_pointer_cast<ComprehensionExpr>(expr)){
            gatherExpr(comp->source);gatherExpr(comp->filter);gatherExpr(comp->body);
        } else if(auto cast=std::dynamic_pointer_cast<CastExpr>(expr)){
            gatherExpr(cast->value);
        } else if(auto index=std::dynamic_pointer_cast<IndexExpr>(expr)){
            gatherExpr(index->object);gatherExpr(index->index);
        } else if(auto member=std::dynamic_pointer_cast<MemberExpr>(expr)){
            gatherExpr(member->object);
        } else if(auto array=std::dynamic_pointer_cast<ArrayExpr>(expr)){
            for(const auto& element:array->elements)gatherExpr(element);
        } else if(auto record=std::dynamic_pointer_cast<AnonymousRecordExpr>(expr)){
            for(const auto& field:record->fields)gatherExpr(field.initializer);
        } else if(auto interpolation=std::dynamic_pointer_cast<InterpolatedStringExpr>(expr)){
            for(const auto& part:interpolation->parts)gatherExpr(part);
        } else if(auto lambda=std::dynamic_pointer_cast<LambdaExpr>(expr)){
            gatherExpr(lambda->body);
        }
    };
    gatherStmt=[&](const StmtPtr& stmt){
        if(!stmt)return;
        if(auto block=std::dynamic_pointer_cast<BlockStmt>(stmt)){
            for(const auto& item:block->statements)gatherStmt(item);
        }else if(auto fn=std::dynamic_pointer_cast<FunctionStmt>(stmt)){
            gatherStmt(fn->body);
        }else if(auto binding=std::dynamic_pointer_cast<LetStmt>(stmt)){
            gatherExpr(binding->initializer);
        }else if(auto expression=std::dynamic_pointer_cast<ExprStmt>(stmt)){
            gatherExpr(expression->expr);
        }else if(auto ret=std::dynamic_pointer_cast<ReturnStmt>(stmt)){
            gatherExpr(ret->value);
        }else if(auto thrown=std::dynamic_pointer_cast<ThrowStmt>(stmt)){
            gatherExpr(thrown->value);
        }else if(auto def=std::dynamic_pointer_cast<DeferStmt>(stmt)){
            gatherStmt(def->action);
        }else if(auto branch=std::dynamic_pointer_cast<IfStmt>(stmt)){
            gatherExpr(branch->condition);gatherStmt(branch->thenBranch);gatherStmt(branch->elseBranch);
        }else if(auto loop=std::dynamic_pointer_cast<WhileStmt>(stmt)){
            gatherExpr(loop->condition);gatherStmt(loop->body);
        }
    };
    for(const auto& stmt:program.statements)gatherStmt(stmt);
    for(const auto& stmt:program.statements){
        auto fn=std::dynamic_pointer_cast<FunctionStmt>(stmt);
        if(!fn)continue;
        auto existing=functions_.find(fn->name);
        if(existing==functions_.end())continue;
        for(std::size_t i=0;i<fn->params.size();++i){
            if(fn->params[i].annotation)continue;
            auto& type=existing->second.params[i];
            if(fn->isExport||fn->isExtern||fn->isForward||!fn->genericParams.empty()){
                diagnostics_.error("NQR-T3063",fn->params[i].span,
                    "public, external, generic or forward parameter '"+fn->params[i].name+"' needs an explicit type",
                    "write '"+fn->params[i].name+": Type' in the declaration");
                continue;
            }
            std::optional<Type> inferred;
            bool conflict=false;
            for(const auto& call:calls){
                auto name=std::dynamic_pointer_cast<NameExpr>(call->callee);
                if(!name||name->name!=fn->name||i>=call->args.size())continue;
                auto evidence=privateLiteralParameterType(call->args[i]);
                if(!evidence)continue;
                if(inferred&&*inferred!=*evidence){conflict=true;break;}
                inferred=evidence;
            }
            if(conflict){
                diagnostics_.error("NQR-T3064",fn->params[i].span,
                    "conflicting literal call-site types for private parameter '"+fn->params[i].name+"'",
                    "add an explicit ': Type' annotation and cast incompatible arguments");
            }else if(!inferred){
                diagnostics_.error("NQR-T3065",fn->params[i].span,
                    "cannot infer private parameter '"+fn->params[i].name+"' from literal call sites",
                    "annotate this parameter explicitly, e.g. '"+fn->params[i].name+": int'");
            }else{
                type=*inferred;
                fn->params[i].annotation=type.name();
            }
        }
    }
    for(const auto&stmt:program.statements)checkStmt(stmt);

    // Enforce @noalloc and @noblock contracts transitively across the call graph.
    std::unordered_map<std::string,std::vector<std::string>> callGraph;
    std::unordered_set<std::string> allocatesDirect,blocksDirect;
    for(const auto&stmt:program.statements){
        auto fn=std::dynamic_pointer_cast<FunctionStmt>(stmt);
        if(!fn||fn->isExtern||fn->isForward||!fn->body)continue;
        std::function<void(const ExprPtr&)> scanExpr;
        std::function<void(const StmtPtr&)> scanStmt;
        scanExpr=[&](const ExprPtr& e){
            if(!e)return;
            if(auto c=std::dynamic_pointer_cast<ComprehensionExpr>(e)){allocatesDirect.insert(fn->name);scanExpr(c->source);scanExpr(c->filter);scanExpr(c->body);}
            else if(auto c=std::dynamic_pointer_cast<ConditionalExpr>(e)){scanExpr(c->condition);scanExpr(c->thenExpr);scanExpr(c->elseExpr);}
            else if(auto c=std::dynamic_pointer_cast<CallExpr>(e)){
                const auto cname=calleeName(c->callee);
                if(!cname.empty())callGraph[fn->name].push_back(cname);
                if(c->growableListMethod&&(c->builtinText=="append"||c->builtinText=="push"||c->builtinText=="clone"))allocatesDirect.insert(fn->name);
                if(c->builtinText=="clone_owned_list"||cname=="alloc"||cname=="allocate"||cname=="malloc"||cname=="realloc"||cname=="calloc")allocatesDirect.insert(fn->name);
                if(cname=="sleep"||cname=="threadJoin"||cname=="thread_join"||cname=="mutexLock"||cname=="mutex_lock"||cname=="wait"||cname=="await")blocksDirect.insert(fn->name);
                scanExpr(c->callee);for(const auto&a:c->args)scanExpr(a);
                if(c->closureBody)scanExpr(c->closureBody);
            }
            else if(auto u=std::dynamic_pointer_cast<UnaryExpr>(e))scanExpr(u->operand);
            else if(auto b=std::dynamic_pointer_cast<BinaryExpr>(e)){scanExpr(b->left);scanExpr(b->right);}
            else if(auto k=std::dynamic_pointer_cast<CastExpr>(e))scanExpr(k->value);
            else if(auto i=std::dynamic_pointer_cast<IndexExpr>(e)){scanExpr(i->object);scanExpr(i->index);}
            else if(auto m=std::dynamic_pointer_cast<MemberExpr>(e))scanExpr(m->object);
            else if(auto a=std::dynamic_pointer_cast<ArrayExpr>(e)){for(const auto&x:a->elements)scanExpr(x);}
            else if(auto r=std::dynamic_pointer_cast<AnonymousRecordExpr>(e)){for(const auto&f:r->fields)scanExpr(f.initializer);}
            else if(auto s=std::dynamic_pointer_cast<InterpolatedStringExpr>(e)){for(const auto&p:s->parts)scanExpr(p);}
            else if(auto l=std::dynamic_pointer_cast<LambdaExpr>(e))scanExpr(l->body);
        };
        scanStmt=[&](const StmtPtr& st){
            if(!st)return;
            if(auto l=std::dynamic_pointer_cast<LetStmt>(st)){
                if(l->inferredGrowableList||l->ownsListResult||(l->annotation&&l->annotation->rfind("list",0)==0))allocatesDirect.insert(fn->name);
                scanExpr(l->initializer);
            }else if(auto es=std::dynamic_pointer_cast<ExprStmt>(st))scanExpr(es->expr);
            else if(auto rt=std::dynamic_pointer_cast<ReturnStmt>(st))scanExpr(rt->value);
            else if(auto th=std::dynamic_pointer_cast<ThrowStmt>(st))scanExpr(th->value);
            else if(auto df=std::dynamic_pointer_cast<DeferStmt>(st))scanStmt(df->action);
            else if(auto bl=std::dynamic_pointer_cast<BlockStmt>(st)){for(const auto&c:bl->statements)scanStmt(c);}
            else if(auto br=std::dynamic_pointer_cast<IfStmt>(st)){scanExpr(br->condition);scanStmt(br->thenBranch);scanStmt(br->elseBranch);}
            else if(auto lp=std::dynamic_pointer_cast<WhileStmt>(st)){scanExpr(lp->condition);scanStmt(lp->body);}
        };
        scanStmt(fn->body);
    }
    bool prop=true;
    while(prop){
        prop=false;
        for(const auto&[caller,callees]:callGraph){
            for(const auto&callee:callees){
                if(allocatesDirect.count(callee)&&allocatesDirect.insert(caller).second)prop=true;
                if(blocksDirect.count(callee)&&blocksDirect.insert(caller).second)prop=true;
            }
        }
    }
    for(const auto&stmt:program.statements){
        auto fn=std::dynamic_pointer_cast<FunctionStmt>(stmt);
        if(!fn||fn->isExtern||fn->isForward)continue;
        if(fn->isNoAlloc&&allocatesDirect.count(fn->name))
            diagnostics_.error("NQR-S6101",fn->span,"@noalloc function '"+fn->name+"' cannot allocate or call allocating functions");
        if(fn->isNoBlock&&blocksDirect.count(fn->name))
            diagnostics_.error("NQR-S6102",fn->span,"@noblock function '"+fn->name+"' cannot block or call blocking functions");
    }

    return!diagnostics_.hasErrors();
}

void TypeChecker::checkStmt(const StmtPtr&stmt){
    if(std::dynamic_pointer_cast<RecordStmt>(stmt)||std::dynamic_pointer_cast<ImportStmt>(stmt)||std::dynamic_pointer_cast<ModuleStmt>(stmt))return;
    if(auto s=std::dynamic_pointer_cast<LetStmt>(stmt)){
        // Static aliases preserve the closure identity; no runtime function
        // pointer or environment is fabricated. Like the original closure,
        // the alias is immutable and cannot escape its lexical scope.
        if(auto name=std::dynamic_pointer_cast<NameExpr>(s->initializer)){
            if(auto closure=resolveLambda(name->name)){
                if(!insideFunction_||s->annotation){
                    diagnostics_.error("NQR-T3118",s->span,"closure aliases must be unannotated local bindings");
                    return;
                }
                define(s->name,simple(TypeKind::Unknown),true,s->span);
                lambdaScopes_.back()[s->name]=closure;
                s->isClosureAlias=true;
                return;
            }
        }
        if(auto lambda=std::dynamic_pointer_cast<LambdaExpr>(s->initializer)){
            if(!insideFunction_){
                diagnostics_.error("NQR-T3096",lambda->span,
                    "a lambda must be inside a function or used as map_into/filter_into's callback",
                    "first-class escaping closures and indirect calls are not implemented");
                return;
            }
            if(s->annotation)
                diagnostics_.error("NQR-T3114",s->span,
                    "local expression closures infer their call signature and cannot use a value annotation",
                    "write let transform = |value| expression, then call transform(argument)");
            // Resolve free variables where the closure is declared, not where
            // it is invoked. Copy scalars and bounded shared scalar references
            // have private immutable slots; Leash independently proves the loan.
            std::unordered_map<std::string,std::string> snapshots,callableSnapshots;
            std::function<void(const ExprPtr&)> capture;
            capture=[&](const ExprPtr& expr){
                if(!expr)return;
                if(auto n=std::dynamic_pointer_cast<NameExpr>(expr)){
                    if(std::find(lambda->parameters.begin(),lambda->parameters.end(),n->name)!=lambda->parameters.end())return;
                    if(auto it=snapshots.find(n->name);it!=snapshots.end()){n->name=it->second;return;}
                    const auto t=resolve(n->name);
                    const bool scalar=t&&(t->isNumeric()||t->kind==TypeKind::Bool)&&t->size()>0&&t->size()<=8;
                    const bool borrowed=t&&n->closureBorrowRead&&isConstSymbol(n->name)&&
                        t->kind==TypeKind::Pointer&&t->isReference&&!t->isMutableReference&&
                        !t->isVolatile&&t->pointee&&(t->pointee->isNumeric()||t->pointee->kind==TypeKind::Bool)&&
                        t->pointee->size()>0&&t->pointee->size()<=8;
                    if(!t||resolveLambda(n->name)||isMovedSymbol(n->name)||(!scalar&&!borrowed)){
                        diagnostics_.error("NQR-T3118",n->span,"capture requires a live Copy scalar or a const shared scalar reference used only by dereference");
                        return;
                    }
                    const std::string old=n->name;
                    const std::string slot="$nq_capture_"+std::to_string(lambda->span.source)+"_"+
                        std::to_string(lambda->span.start)+"_"+std::to_string(snapshots.size());
                    snapshots.emplace(old,slot);lambda->captures.push_back({old,slot});
                    if(borrowed)lambda->borrowedCaptureSources.push_back(old);
                    define(slot,*t,true,n->span);n->name=slot;
                }else if(auto b=std::dynamic_pointer_cast<BinaryExpr>(expr)){
                    if(b->op==TokenKind::Equal)diagnostics_.error("NQR-T3118",b->span,"assignment inside a scalar closure is unsupported");
                    capture(b->left);capture(b->right);
                }else if(auto u=std::dynamic_pointer_cast<UnaryExpr>(expr)){
                    if(u->op==TokenKind::Star){
                        auto name=std::dynamic_pointer_cast<NameExpr>(u->operand);
                        if(!name||std::find(lambda->parameters.begin(),lambda->parameters.end(),name->name)!=lambda->parameters.end()){
                            diagnostics_.error("NQR-T3118",u->span,"borrowed capture reads require a named const shared scalar reference");
                            return;
                        }
                        name->closureBorrowRead=true;
                    }else if(u->op==TokenKind::Ampersand||u->op==TokenKind::Try||u->op==TokenKind::Question)
                        diagnostics_.error("NQR-T3118",u->span,"address creation and error propagation inside scalar closures are unsupported");
                    capture(u->operand);
                }else if(auto c=std::dynamic_pointer_cast<CallExpr>(expr)){
                    const auto name=calleeName(c->callee);
                    // Compose earlier local closures by their declaration-time
                    // identity, not the caller's potentially shadowed name.
                    if(auto prior=resolveLambda(name)){
                        auto callee=std::dynamic_pointer_cast<NameExpr>(c->callee);
                        if(!callee){
                            diagnostics_.error("NQR-T3118",c->span,"closure composition requires a simple local callable name");
                            return;
                        }
                        auto found=callableSnapshots.find(name);
                        if(found==callableSnapshots.end()){
                            const std::string slot="$nq_callable_"+std::to_string(lambda->span.source)+"_"+
                                std::to_string(lambda->span.start)+"_"+std::to_string(callableSnapshots.size());
                            found=callableSnapshots.emplace(name,slot).first;
                            define(slot,simple(TypeKind::Unknown),true,c->span);
                            lambdaScopes_.back()[slot]=prior;
                        }
                        callee->name=found->second;
                    }else if(name.empty()||resolve(name)||
                       (!functions_.count(name)&&name.rfind("wrapping.",0)!=0&&name.rfind("saturating.",0)!=0)){
                        diagnostics_.error("NQR-T3118",c->span,"closure calls require a previously declared local closure, named function or scalar arithmetic builtin");
                    }
                    for(const auto& arg:c->args)capture(arg);
                }else if(auto c=std::dynamic_pointer_cast<ConditionalExpr>(expr)){
                    capture(c->condition);capture(c->thenExpr);capture(c->elseExpr);
                }else if(auto c=std::dynamic_pointer_cast<CastExpr>(expr))capture(c->value);
                else if(!std::dynamic_pointer_cast<LiteralExpr>(expr))
                    diagnostics_.error("NQR-T3118",expr->span,"unsupported expression in a scalar local closure");
            };
            capture(lambda->body);
            // Typed lambdas are checked even if no invocation is reachable.
            bool allTyped=true;
            std::vector<Type> declared;
            for(const auto& annotation:lambda->parameterAnnotations){
                if(!annotation){allTyped=false;break;}
                const Type t=resolveType(*annotation,lambda->span);
                if(!(t.isNumeric()||t.kind==TypeKind::Bool)||!t.size()||t.size()>8)
                    diagnostics_.error("NQR-T3116",lambda->span,"lambda parameter annotation must be a numeric or bool scalar");
                declared.push_back(t);
            }
            if(allTyped&&!diagnostics_.hasErrors()){
                pushScope();
                for(std::size_t i=0;i<declared.size();++i)define(lambda->parameters[i],declared[i],true,lambda->span);
                const Type result=checkLambdaBody(lambda->body);
                popScope();
                if(!(result.isNumeric()||result.kind==TypeKind::Bool)||!result.size()||result.size()>8)
                    diagnostics_.error("NQR-T3117",lambda->span,"lambda result must be a numeric or bool scalar");
                lambda->inputTypes=declared;lambda->outputType=result;
                if(declared.size()==1)lambda->inputType=declared.front();
            }
            define(s->name,simple(TypeKind::Unknown),true,s->span);
            lambdaScopes_.back()[s->name]=lambda;
            return;
        }
        if(s->partition){
            if(!s->annotation||!s->zeroInitialized){
                diagnostics_.error("NQR-PGAS201",s->span,"partition declarations require uninitialized typed storage: let name: [i64; N]");
                return;
            }
            Type p=resolveType(*s->annotation,s->span);
            if(p.kind!=TypeKind::Array||!p.element||
               p.element->kind!=TypeKind::I64||p.count==0||
               p.count>1000000){
                diagnostics_.error("NQR-PGAS202",s->span,"PGAS partitions require fixed [i64; N] arrays with 1..1000000 elements");
                return;
            }
            s->partition->elements=p.count;
            define(s->name,p,false,s->span);
            return;
        }
        if(s->zeroInitialized){
            if(!s->annotation){diagnostics_.error("NOE-T3055",s->span,"zero-initialized local requires a type annotation");define(s->name,simple(TypeKind::Unknown),s->isConst,s->span);return;}
            Type declared=resolveType(*s->annotation,s->span);
            if(declared.kind==TypeKind::Void)diagnostics_.error("NOE-T3056",s->span,"void cannot be used as a local variable type");
            s->zeroRequiresStorage=declared.kind==TypeKind::Array||declared.kind==TypeKind::Record;
            s->zeroStorageBytes=s->zeroRequiresStorage?std::max<std::size_t>(1,declared.size()):0;
            define(s->name,declared,s->isConst,s->span);return;
        }
        if(s->annotation){
            Type declared=resolveType(*s->annotation,s->span);
            if(declared.kind==TypeKind::List){
                auto literal=std::dynamic_pointer_cast<ArrayExpr>(s->initializer);
                if(!literal){
                    diagnostics_.error("NQR-T3110",s->span,
                        "owned list values must be initialized from a list literal",
                        "write let values: list<int> = [1, 2], then use values.push(value)");
                    define(s->name,declared,s->isConst,s->span);return;
                }
                if(!declared.element||!(declared.element->isNumeric()||
                    declared.element->kind==TypeKind::Bool)){
                    diagnostics_.error("NQR-T3111",s->span,
                        "owned list<T> currently supports scalar numeric and bool elements",
                        "use list<int>, list<float> or list<bool>; use std/List<T> for caller-owned descriptors");
                    define(s->name,declared,s->isConst,s->span);return;
                }
                if(literal->elements.size()>1000000)
                    diagnostics_.error("NQR-T3071",s->span,"owned list literal exceeds the one-million-element limit");
                literal->elementSize=std::max<std::size_t>(1,declared.element->size());
                for(const auto&item:literal->elements){
                    const Type actual=checkExpr(item);
                    if(actual!=*declared.element)
                        diagnostics_.error("NQR-T3112",item->span,
                            "list literal element is "+actual.name()+", expected "+declared.element->name(),
                            "make every element match the declared list<T> type or use an explicit cast");
                }
                s->inferredGrowableList=true;
                s->inferredGrowableIntList=true;
                s->inferredGrowableElementType=*declared.element;
                define(s->name,declared,s->isConst,s->span);return;
            }
            if(auto array=std::dynamic_pointer_cast<ArrayExpr>(s->initializer);array&&array->elements.empty()&&declared.kind==TypeKind::Array&&declared.element){
                if(declared.count!=0)diagnostics_.error("NOE-T3034",array->span,"empty array literal can initialize only a zero-length fixed array");
                array->elementSize=std::max<std::size_t>(1,declared.element->size());
                define(s->name,declared,s->isConst,s->span);return;
            }
            Type init=checkExpr(s->initializer);
            if(!canAssignValue(declared,init,s->initializer))diagnostics_.error("NOE-T3001",s->span,"cannot assign "+init.name()+" to "+declared.name(),"use an explicit 'as' cast for narrowing or signedness-changing integer conversions");
            if(s->isConst&&declared.kind==TypeKind::Pointer&&declared.isReference&&
               !declared.isMutableReference&&!declared.isVolatile&&declared.pointee&&
               (declared.pointee->isNumeric()||declared.pointee->kind==TypeKind::Bool)&&
               declared.pointee->size()>0&&declared.pointee->size()<=8){
                if(auto address=std::dynamic_pointer_cast<UnaryExpr>(s->initializer);
                   address&&address->op==TokenKind::Ampersand&&!address->isMutableAddress&&
                   std::dynamic_pointer_cast<NameExpr>(address->operand))
                    s->isClosureSharedBorrowSource=true;
            }
            define(s->name,declared,s->isConst,s->span);return;
        }
        if(s->inferredGrowableIntList){
            if(auto literal=std::dynamic_pointer_cast<ArrayExpr>(s->initializer);
               literal && literal->elements.empty()){
                // Infer empty-list scalar type from a later literal append
                // (including a nested lexical block); otherwise retain int.
                Type list=simple(TypeKind::List);
                Type element=s->inferredGrowableElementType.kind==TypeKind::Unknown?
                    simple(TypeKind::Int):s->inferredGrowableElementType;
                list.element=std::make_shared<Type>(element);
                s->inferredGrowableList=true;
                define(s->name,list,false,s->span);
                return;
            }
        }
        Type init=checkExpr(s->initializer);
        if(s->inferredGrowableIntList){
            if(init.kind!=TypeKind::Array||!init.element||
               (init.element->kind!=TypeKind::Int &&
                init.element->kind!=TypeKind::Float &&
                init.element->kind!=TypeKind::Bool)){
                diagnostics_.error("NQR-T3070",s->span,
                    "growable list literals require int, float or bool elements",
                    "use homogeneous scalar values; strings and records require owned clone/drop lowering");
            }
            if(auto literal=std::dynamic_pointer_cast<ArrayExpr>(s->initializer);
               literal && init.element) {
                // Owned scalar storage does not perform implicit element casts.
                // Reject mixtures such as [1.5, 2] instead of reinterpreting
                // an integer's bits as a floating-point element at runtime.
                for(const auto& item:literal->elements) {
                    const Type actual=checkExpr(item);
                    if(actual!=*init.element)
                        diagnostics_.error("NQR-T3082",item->span,
                            "growable "+init.element->name()+" list contains a "+actual.name()+" element",
                            "make every list literal element the same type; explicitly write 2.0 rather than 2");
                }
            }
            if(auto literal=std::dynamic_pointer_cast<ArrayExpr>(s->initializer);
               literal && literal->elements.size()>1000000) {
                diagnostics_.error("NQR-T3071",s->span,"growable list literal exceeds the one-million-element limit");
            }
            Type list=simple(TypeKind::List);
            list.element=init.element?init.element:
                std::make_shared<Type>(simple(TypeKind::Int));
            s->inferredGrowableList=true;
            define(s->name,list,false,s->span);
        }else{
            const auto call=std::dynamic_pointer_cast<CallExpr>(s->initializer);
            const auto comp=std::dynamic_pointer_cast<ComprehensionExpr>(s->initializer);
            const bool ownedResult=(call&&(call->builtinText=="move_owned_list"||
                call->builtinText=="clone_owned_list"))||comp!=nullptr;
            if(init.kind==TypeKind::List && !s->borrowedListLoopCapture&&!ownedResult)
                diagnostics_.error("NQR-T3072",s->span,
                    "growable lists cannot be copied or aliased",
                    "use source.move() to transfer ownership or source.clone() for an explicit deep copy");
            if(comp&&init.kind==TypeKind::List&&init.element){
                s->inferredGrowableList=true;
                s->inferredGrowableIntList=true;
                s->inferredGrowableElementType=*init.element;
            }
            s->ownsListResult=ownedResult;
            define(s->name,init,s->isConst,s->span);
        }
        return;
    }
    if(auto s=std::dynamic_pointer_cast<ExprStmt>(stmt)){checkExpr(s->expr);return;}
    if(auto s=std::dynamic_pointer_cast<BlockStmt>(stmt)){pushScope();for(const auto&x:s->statements)checkStmt(x);popScope();return;}
    if(auto s=std::dynamic_pointer_cast<DeferStmt>(stmt)){checkStmt(s->action);return;}
    if(auto s=std::dynamic_pointer_cast<ComptimeAssertStmt>(stmt)){
        Type condType=checkExpr(s->condition);
        if(condType.kind!=TypeKind::Bool&&condType.kind!=TypeKind::Unknown){
            diagnostics_.error("NQR-T3135",s->span,"comptime assert condition must evaluate to bool, found "+condType.name());
            return;
        }
        std::function<std::optional<std::int64_t>(const ExprPtr&)> evalInt;
        std::function<std::optional<bool>(const ExprPtr&)> evalBool;
        evalInt=[&](const ExprPtr& ex)->std::optional<std::int64_t>{
            if(!ex)return std::nullopt;
            if(auto l=std::dynamic_pointer_cast<LiteralExpr>(ex)){if(auto n=std::get_if<std::int64_t>(&l->value))return *n;return std::nullopt;}
            if(auto c=std::dynamic_pointer_cast<CastExpr>(ex))return evalInt(c->value);
            if(auto u=std::dynamic_pointer_cast<UnaryExpr>(ex)){
                auto v=evalInt(u->operand);if(!v)return std::nullopt;
                if(u->op==TokenKind::Minus)return -*v;
                if(u->op==TokenKind::Plus)return *v;
                if(u->op==TokenKind::Tilde)return ~*v;
                return std::nullopt;
            }
            if(auto call=std::dynamic_pointer_cast<CallExpr>(ex)){
                const auto cname=calleeName(call->callee);
                if(cname=="sizeof"||cname=="sizeOf"||cname=="alignof"||cname=="alignOf")return static_cast<std::int64_t>(call->builtinCount);
                return std::nullopt;
            }
            if(auto b=std::dynamic_pointer_cast<BinaryExpr>(ex)){
                auto l=evalInt(b->left),r=evalInt(b->right);if(!l||!r)return std::nullopt;
                switch(b->op){
                    case TokenKind::Plus:return *l+*r;case TokenKind::Minus:return *l-*r;
                    case TokenKind::Star:return *l**r;
                    case TokenKind::Slash:return *r!=0?std::optional<std::int64_t>(*l/ *r):std::nullopt;
                    case TokenKind::Percent:return *r!=0?std::optional<std::int64_t>(*l%*r):std::nullopt;
                    case TokenKind::Ampersand:return *l&*r;case TokenKind::Pipe:return *l|*r;case TokenKind::Caret:return *l^*r;
                    case TokenKind::ShiftLeft:return (*r>=0&&*r<64)?std::optional<std::int64_t>(*l<<*r):std::nullopt;
                    case TokenKind::ShiftRight:return (*r>=0&&*r<64)?std::optional<std::int64_t>(*l>>*r):std::nullopt;
                    default:return std::nullopt;
                }
            }
            return std::nullopt;
        };
        evalBool=[&](const ExprPtr& ex)->std::optional<bool>{
            if(!ex)return std::nullopt;
            if(auto l=std::dynamic_pointer_cast<LiteralExpr>(ex)){if(auto bv=std::get_if<bool>(&l->value))return *bv;return std::nullopt;}
            if(auto u=std::dynamic_pointer_cast<UnaryExpr>(ex)){if(u->op==TokenKind::Bang){auto v=evalBool(u->operand);return v?std::optional<bool>(!*v):std::nullopt;}return std::nullopt;}
            if(auto b=std::dynamic_pointer_cast<BinaryExpr>(ex)){
                if(b->op==TokenKind::AndAnd){auto l=evalBool(b->left),r=evalBool(b->right);return (l&&r)?std::optional<bool>(*l&&*r):std::nullopt;}
                if(b->op==TokenKind::OrOr){auto l=evalBool(b->left),r=evalBool(b->right);return (l&&r)?std::optional<bool>(*l||*r):std::nullopt;}
                auto li=evalInt(b->left),ri=evalInt(b->right);
                if(li&&ri){
                    switch(b->op){
                        case TokenKind::EqualEqual:return *li==*ri;case TokenKind::BangEqual:return *li!=*ri;
                        case TokenKind::Less:return *li<*ri;case TokenKind::LessEqual:return *li<=*ri;
                        case TokenKind::Greater:return *li>*ri;case TokenKind::GreaterEqual:return *li>=*ri;
                        default:return std::nullopt;
                    }
                }
                auto lb=evalBool(b->left),rb=evalBool(b->right);
                if(lb&&rb){
                    if(b->op==TokenKind::EqualEqual)return *lb==*rb;
                    if(b->op==TokenKind::BangEqual)return *lb!=*rb;
                }
            }
            return std::nullopt;
        };
        auto val=evalBool(s->condition);
        if(!val) diagnostics_.error("NQR-T3135",s->span,"comptime assert condition must be a compile-time constant expression");
        else if(!*val) diagnostics_.error("NQR-T3135",s->span,s->message.empty()?"compile-time assertion failed":("compile-time assertion failed: "+s->message));
        return;
    }
    if(auto s=std::dynamic_pointer_cast<IfStmt>(stmt)){Type c=checkExpr(s->condition);if(c.kind!=TypeKind::Bool&&c.kind!=TypeKind::Unknown)diagnostics_.error("NOE-T3004",s->condition->span,"if condition must be bool, found "+c.name());checkStmt(s->thenBranch);if(s->elseBranch)checkStmt(s->elseBranch);return;}
    if(auto s=std::dynamic_pointer_cast<WhileStmt>(stmt)){Type c=checkExpr(s->condition);if(c.kind!=TypeKind::Bool&&c.kind!=TypeKind::Unknown)diagnostics_.error("NOE-T3004",s->condition->span,"while condition must be bool, found "+c.name());++loopDepth_;checkStmt(s->body);--loopDepth_;return;}
    if(auto s=std::dynamic_pointer_cast<BreakStmt>(stmt)){if(loopDepth_==0)diagnostics_.error("NOE-T3057",s->span,"break is only valid inside a loop");return;}
    if(auto s=std::dynamic_pointer_cast<ContinueStmt>(stmt)){if(loopDepth_==0)diagnostics_.error("NOE-T3058",s->span,"continue is only valid inside a loop");return;}
    if(auto s=std::dynamic_pointer_cast<ReturnStmt>(stmt)){
        if(auto name=std::dynamic_pointer_cast<NameExpr>(s->value);name&&resolveLambda(name->name)){
            diagnostics_.error("NQR-T3118",s->span,
                "local expression closure '"+name->name+"' cannot escape its lexical scope",
                "invoke the closure locally or declare a named function; a stable closure ABI is not yet available");
            return;
        }
        Type v=s->value?checkExpr(s->value):simple(TypeKind::Void);
        if(v.kind==TypeKind::List)
            diagnostics_.error("NQR-T3076",s->span,"owned growable lists cannot escape their defining scope",
                "return a copied fixed array or implement an explicit owned move");
        if(v.kind==TypeKind::Record&&v.recordName.rfind("__nq_anonymous_",0)==0)
            diagnostics_.error("NQR-T3093",s->span,
                "anonymous records cannot escape their stack storage by value",
                "return a declared record through a supported ownership/ABI path");
        if(!canAssignValue(currentReturn_,v,s->value))
            diagnostics_.error("NOE-T3005",s->span,"return type mismatch: expected "+currentReturn_.name()+", found "+v.name());
        return;}
    if(auto s=std::dynamic_pointer_cast<ThrowStmt>(stmt)){Type code=checkExpr(s->value);if(!insideFunction_)diagnostics_.error("NOE-T3031",s->span,"throw is only valid inside a function");if(!code.isInteger()&&code.kind!=TypeKind::Unknown)diagnostics_.error("NOE-T3032",s->span,"throw requires an integer error code");if(!currentReturn_.isInteger()&&currentReturn_.kind!=TypeKind::Unknown)diagnostics_.error("NOE-T3033",s->span,"throw requires an integer-returning function","use an integer status return such as isize when using lightweight try/throw");return;}
    if(auto s=std::dynamic_pointer_cast<FunctionStmt>(stmt)){
        auto sig=functions_[s->name];if(s->isExtern||s->isForward)return;
        Type saved=currentReturn_;bool savedInside=insideFunction_;auto savedGenerics=activeGenericParams_;const auto savedLoopDepth=loopDepth_;
        currentReturn_=sig.result;insideFunction_=true;loopDepth_=0;activeGenericParams_.clear();for(const auto&g:s->genericParams)activeGenericParams_.insert(g);
        pushScope();for(std::size_t i=0;i<s->params.size();++i)define(s->params[i].name,sig.params[i],false,s->params[i].span);
        // Only a single unconditional return is inferred. This is deliberately
        // stricter than flow-sensitive inference; it avoids hidden recursive
        // type cycles, ambiguous branches and unstable exported signatures.
        if(!s->returnType) {
            auto only=s->body->statements.size()==1?
                std::dynamic_pointer_cast<ReturnStmt>(s->body->statements.front()):nullptr;
            if(only && only->value) {
                if(s->isExport || !s->genericParams.empty()) {
                    diagnostics_.error("NQR-T3061",s->span,
                        "public or generic function '"+s->name+"' needs an explicit return type",
                        "add ': Type' after the parameter list to document the API contract");
                } else if(std::any_of(s->params.begin(),s->params.end(),
                                  [](const Parameter& p){return !p.annotation;})) {
                    diagnostics_.error("NQR-T3060",s->span,
                        "cannot infer the return type of '"+s->name+"' with untyped parameters",
                        "annotate parameters, for example function add(a: int, b: int) = a + b");
                } else {
                    const Type inferred=checkExpr(only->value);
                    if(inferred.kind==TypeKind::Unknown || inferred.kind==TypeKind::Null ||
                       inferred.kind==TypeKind::Generic || inferred.kind==TypeKind::Void) {
                        diagnostics_.error("NQR-T3060",s->span,
                            "return type of '"+s->name+"' is not unambiguous",
                            "add ': Type' after the parameter list (required for recursion or unresolved calls)");
                    } else {
                        sig.result=inferred;
                        functions_[s->name].result=inferred;
                        s->returnType=inferred.name();
                    }
                }
            } else if(sig.result.kind==TypeKind::Unknown) {
                // The absence of a return expression means a void function.
                // More complex control flow with value returns must be typed.
                sig.result=simple(TypeKind::Void);
                functions_[s->name].result=sig.result;
            }
        }
        currentReturn_=sig.result;
        for(const auto&x:s->body->statements)checkStmt(x);
        popScope();
        currentReturn_=saved;insideFunction_=savedInside;loopDepth_=savedLoopDepth;activeGenericParams_=std::move(savedGenerics);return;
    }
}

Type TypeChecker::checkLambdaBody(const ExprPtr& expr){
    ++lambdaDepth_;
    const Type result=checkExpr(expr);
    --lambdaDepth_;
    return result;
}
Type TypeChecker::checkExpr(const ExprPtr&expr){
    if(lambdaDepth_){
        if(auto u=std::dynamic_pointer_cast<UnaryExpr>(expr)){
            const auto read=std::dynamic_pointer_cast<NameExpr>(u->operand);
            if(u->op==TokenKind::Try||u->op==TokenKind::Question||u->op==TokenKind::Ampersand||
               (u->op==TokenKind::Star&&(!read||!read->closureBorrowRead))){
                diagnostics_.error("NQR-T3118",expr->span,
                    "scalar lambda bodies cannot create references, dereference raw pointers or propagate a caller return");
                return simple(TypeKind::Unknown);
            }
        }
        if(auto b=std::dynamic_pointer_cast<BinaryExpr>(expr);b&&b->op==TokenKind::Equal){
            diagnostics_.error("NQR-T3118",expr->span,"assignment inside scalar lambda expressions is unsupported");
            return simple(TypeKind::Unknown);
        }
        if(std::dynamic_pointer_cast<AnonymousRecordExpr>(expr)||
           std::dynamic_pointer_cast<ArrayExpr>(expr)||
           std::dynamic_pointer_cast<ComprehensionExpr>(expr)){
            diagnostics_.error("NQR-T3118",expr->span,"aggregate materialization inside scalar lambdas is unsupported");
            return simple(TypeKind::Unknown);
        }
    }
    if(auto e=std::dynamic_pointer_cast<LambdaExpr>(expr)){
        diagnostics_.error("NQR-T3096",e->span,
            "a lambda must be used as map_into/filter_into's callback",
            "first-class escaping closures and indirect calls are not implemented");
        return simple(TypeKind::Unknown);
    }
    if(auto e=std::dynamic_pointer_cast<ConditionalExpr>(expr)){
        const Type c=checkExpr(e->condition);
        if(c.kind!=TypeKind::Bool&&c.kind!=TypeKind::Unknown)
            diagnostics_.error("NOE-T3004",e->condition->span,"conditional 'if' requires bool, found "+c.name());
        const Type a=checkExpr(e->thenExpr);
        const Type b=checkExpr(e->elseExpr);
        if(a==b)return a;
        if(canAssignValue(a,b,e->elseExpr))return a;
        if(canAssignValue(b,a,e->thenExpr))return b;
        diagnostics_.error("NQR-T3130",e->span,"conditional branches have incompatible types: "+a.name()+" and "+b.name());
        return simple(TypeKind::Unknown);
    }
    if(auto e=std::dynamic_pointer_cast<ComprehensionExpr>(expr)){
        const Type src=checkExpr(e->source);
        Type elem=simple(TypeKind::Unknown);
        if((src.kind==TypeKind::Array||src.kind==TypeKind::Slice||src.kind==TypeKind::List)&&src.element){
            elem=*src.element;
            e->elementType=elem;
            e->sourceIsArray=(src.kind==TypeKind::Array);
            e->sourceFixedCount=src.count;
            e->sourceIsSlice=(src.kind==TypeKind::Slice);
            e->sourceIsList=(src.kind==TypeKind::List);
        }else if(src.kind!=TypeKind::Unknown){
            diagnostics_.error("NQR-T3131",e->source->span,"comprehension source must be an array, slice, or list, found "+src.name());
        }
        pushScope();
        define(e->varName,elem,true,e->span);
        if(e->filter){
            const Type ft=checkExpr(e->filter);
            if(ft.kind!=TypeKind::Bool&&ft.kind!=TypeKind::Unknown)
                diagnostics_.error("NOE-T3004",e->filter->span,"comprehension 'if' filter must be bool, found "+ft.name());
        }
        Type outElem=e->body?checkExpr(e->body):elem;
        popScope();
        Type list=simple(TypeKind::List);
        list.element=std::make_shared<Type>(outElem);
        return list;
    }
    if(auto e=std::dynamic_pointer_cast<InterpolatedStringExpr>(expr)){
        e->partTypes.clear();
        for(const auto&part:e->parts){
            const Type value=checkExpr(part);
            if(!(value.isInteger()||value.kind==TypeKind::Float||
                 value.kind==TypeKind::Bool||value.kind==TypeKind::String))
                diagnostics_.error("NQR-T3094",part->span,
                    "interpolation supports only int, float, bool or string values",
                    "convert composite or pointer values explicitly before interpolation");
            if(auto literal=std::dynamic_pointer_cast<LiteralExpr>(part)){
                if(auto text=std::get_if<std::string>(&literal->value);
                   text&&text->find('\0')!=std::string::npos)
                    diagnostics_.error("NQR-T3095",literal->span,
                        "interpolated strings cannot contain embedded NULs");
            }
            e->partTypes.push_back(value);
        }
        return simple(TypeKind::String);
    }
    if(auto e=std::dynamic_pointer_cast<AnonymousRecordExpr>(expr)){
        RecordType layout;
        std::size_t offset=0,alignment=1;
        std::unordered_set<std::string> seen;
        for(auto& field:e->fields){
            const bool unique=seen.insert(field.name).second;
            if(!unique)
                diagnostics_.error("NQR-T3090",field.span,
                    "duplicate anonymous record field '"+field.name+"'");
            const Type value=checkExpr(field.initializer);
            field.type=value;
            // Structural record copying, owning handles and composite
            // records require dedicated move/clone/drop lowering. Reject
            // them until those semantics can be proved across runtimes.
            if(!(value.isInteger()||value.kind==TypeKind::Float||
                 value.kind==TypeKind::Bool||value.kind==TypeKind::String||
                 value.kind==TypeKind::Pointer)){
                diagnostics_.error("NQR-T3091",field.span,
                    "anonymous record field '"+field.name+"' requires a scalar value",
                    "use int, float, bool, string or a typed pointer; nested records and arrays are not supported");
                continue;
            }
            const std::size_t bytes=value.size(),align=value.alignment();
            if(bytes==0||align==0||offset>4096||bytes>4096-offset){
                diagnostics_.error("NQR-T3092",field.span,
                    "anonymous record layout exceeds safe storage limits");
                continue;
            }
            offset=(offset+align-1)/align*align;
            field.offset=offset;field.size=bytes;
            RecordField out;out.name=field.name;out.typeName=value.name();
            out.span=field.span;out.offset=offset;out.size=bytes;
            layout.fields.push_back(std::move(out));
            offset+=bytes;alignment=std::max(alignment,align);
        }
        if(layout.fields.size()!=e->fields.size() || layout.fields.empty())
            return simple(TypeKind::Unknown);
        layout.alignment=alignment;
        layout.size=(offset+alignment-1)/alignment*alignment;
        e->size=layout.size;e->alignment=layout.alignment;
        e->typeName="__nq_anonymous_"+std::to_string(e->span.source)+
            "_"+std::to_string(e->span.start);
        records_[e->typeName]=std::move(layout);
        Type result;result.kind=TypeKind::Record;
        result.recordName=e->typeName;result.recordSize=e->size;
        result.recordAlignment=e->alignment;
        return result;
    }
    if(auto e=std::dynamic_pointer_cast<LiteralExpr>(expr)){if(std::holds_alternative<std::monostate>(e->value))return simple(TypeKind::Null);if(std::holds_alternative<std::int64_t>(e->value))return simple(TypeKind::Int);if(std::holds_alternative<double>(e->value))return simple(TypeKind::Float);if(std::holds_alternative<bool>(e->value))return simple(TypeKind::Bool);return simple(TypeKind::String);}
    if(auto e=std::dynamic_pointer_cast<ArrayExpr>(expr)){
        if(e->elements.empty()){diagnostics_.error("NOE-T3034",e->span,"cannot infer the element type of an empty array literal","add a typed non-empty initializer");return simple(TypeKind::Unknown);}
        Type element=checkExpr(e->elements.front());
        if(element.kind==TypeKind::List)diagnostics_.error("NQR-T3078",e->span,
            "nested owned list literals are not supported","keep a separate named list or use fixed arrays");
        for(std::size_t i=1;i<e->elements.size();++i){Type t=checkExpr(e->elements[i]);if(!canAssignValue(element,t,e->elements[i]))diagnostics_.error("NOE-T3035",e->elements[i]->span,"array literal elements must have one compatible type");}
        e->elementSize=std::max<std::size_t>(1,element.size());Type out;out.kind=TypeKind::Array;out.element=std::make_shared<Type>(element);out.count=e->elements.size();return out;
    }
    if(auto e=std::dynamic_pointer_cast<NameExpr>(expr)){if(resolveLambda(e->name)){diagnostics_.error("NQR-T3118",e->span,"closure values cannot escape or be stored as ordinary values; invoke locally or pass to map_into/filter_into");return simple(TypeKind::Unknown);}auto t=resolve(e->name);if(t){if(lambdaDepth_&&!(t->isNumeric()||t->kind==TypeKind::Bool)&&!(e->closureBorrowRead&&t->kind==TypeKind::Pointer&&t->isReference&&!t->isMutableReference&&!t->isVolatile)){diagnostics_.error("NQR-T3118",e->span,"lambda capture must be a scalar or a proven read-only reference dereference");return simple(TypeKind::Unknown);}if(isMovedSymbol(e->name))diagnostics_.error("NQR-T3119",e->span,"use of moved or dropped owned value '"+e->name+"'","bind the result of .move() to its new owner or clone before consuming the original");e->aggregateStorage=t->kind==TypeKind::Array||t->kind==TypeKind::Record||t->kind==TypeKind::Slice;return*t;}if(functions_.count(e->name)||e->name=="host"||e->name=="abi")return simple(TypeKind::Unknown);diagnostics_.error("NOE-T3002",e->span,"unknown symbol '"+e->name+"'");return simple(TypeKind::Unknown);}
    if(auto e=std::dynamic_pointer_cast<UnaryExpr>(expr)){
        Type t=checkExpr(e->operand);
        if(e->op==TokenKind::Ampersand){
            if(auto index=std::dynamic_pointer_cast<IndexExpr>(e->operand);
               index && index->growableListRead)
                diagnostics_.error("NQR-T3081",e->span,
                    "cannot borrow the address of an owned growable list element",
                    "read the value with numbers[index] instead; appending may relocate storage");
        }
        if(e->op==TokenKind::Question&&t.isInteger())e->op=TokenKind::Try;
        if(e->op==TokenKind::Question){
            const bool sameReturn=insideFunction_&&currentReturn_==t;
            const bool recordPointer=t.kind==TypeKind::Pointer&&t.pointee&&
                t.pointee->kind==TypeKind::Record;
            const bool isResult=recordPointer&&(
                t.pointee->recordName.rfind("Result__nqg__",0)==0||
                t.pointee->recordName.rfind("Outcome__nqg__",0)==0||
                t.pointee->recordName.rfind("TypedResult__nqg__",0)==0);
            if(!isResult||!sameReturn){
                diagnostics_.error("NQR-T3067",e->span,
                    "typed '?' requires *Result<T>, *Outcome<T>, or *TypedResult<T,E> with an exactly matching function return type",
                    "write function process(input: *Result<int>): *Result<int> { let value = input?; return input }");
                return simple(TypeKind::Unknown);
            }
            const auto ok=resolveField(t,"ok"), value=resolveField(t,"value");
            if(!ok||!value||ok->size!=1||value->size==0||value->size>8){
                diagnostics_.error("NQR-T3068",e->span,
                    "typed '?' requires a scalar value and a bool ok field",
                    "use a Result or Outcome with an int, bool or pointer value; aggregate values need explicit handling");
                return simple(TypeKind::Unknown);
            }
            const Type payload=resolveType(value->typeName,e->span);
            if(!(payload.isInteger()||payload.kind==TypeKind::Bool||payload.kind==TypeKind::Pointer)){
                diagnostics_.error("NQR-T3068",e->span,
                    "typed '?' does not yet lower this value type safely",
                    "use a Result containing a scalar integer, bool or pointer");
                return simple(TypeKind::Unknown);
            }
            e->tryOkOffset=ok->offset;
            e->tryValueOffset=value->offset;
            e->tryValueWidth=value->size;
            return payload;
        }
        if(e->op==TokenKind::Try){if(!insideFunction_)diagnostics_.error("NOE-T3036",e->span,"try is only valid inside a function");if(!t.isInteger()&&t.kind!=TypeKind::Unknown)diagnostics_.error("NOE-T3037",e->span,"try expects an integer status value");if(!currentReturn_.isInteger()&&currentReturn_.kind!=TypeKind::Unknown)diagnostics_.error("NOE-T3038",e->span,"try propagation requires an integer-returning function");return t;}
        if(e->op==TokenKind::Ampersand){
            bool lvalue=std::dynamic_pointer_cast<NameExpr>(e->operand)||std::dynamic_pointer_cast<MemberExpr>(e->operand)||std::dynamic_pointer_cast<IndexExpr>(e->operand);
            if(auto u=std::dynamic_pointer_cast<UnaryExpr>(e->operand))lvalue=u->op==TokenKind::Star;
            if(!lvalue)diagnostics_.error("NOE-T3022",e->span,"address-of requires an addressable value");
            if(auto mem=std::dynamic_pointer_cast<MemberExpr>(e->operand)){
                if(mem->bitWidth>0){
                    diagnostics_.error("NQR-T3133",e->span,"cannot take address or reference of sub-byte bitfield member '"+mem->member+"'","read or write the bitfield by value instead");
                }else{
                    const std::size_t align=mem->fieldType.alignment();
                    if(align>1&&(mem->offset%align)!=0){
                        diagnostics_.error("NQR-T3134",e->span,"cannot create aligned reference to unaligned @packed field '"+mem->member+"'","copy the field by value before taking a reference");
                    }
                }
            }
            if(e->isMutableAddress){
                if(auto n=std::dynamic_pointer_cast<NameExpr>(e->operand);n&&isConstSymbol(n->name))
                    diagnostics_.error("NOE-T3014",e->span,"cannot take '&mut' of const '"+n->name+"'");
            }
            Type p;p.kind=TypeKind::Pointer;p.pointee=std::make_shared<Type>(t);
            if(e->isMutableAddress){p.isReference=true;p.isMutableReference=true;}
            return p;
        }
        if(e->op==TokenKind::Star){
            if(t.kind!=TypeKind::Pointer||!t.pointee){diagnostics_.error("NOE-T3023",e->span,"dereference requires a pointer");return simple(TypeKind::Unknown);}
            e->memoryWidth=std::max<std::size_t>(1,t.pointee->size());
            e->volatileAccess=t.isVolatile;
            e->baseIsReference=t.isReference;
            e->memoryType=*t.pointee;
            return e->memoryType;
        }
        if(e->op==TokenKind::Bang){if(t.kind!=TypeKind::Bool&&t.kind!=TypeKind::Unknown)diagnostics_.error("NOE-T3006",e->span,"operator ! requires bool");return simple(TypeKind::Bool);}
        if(e->op==TokenKind::Tilde){
            if(!t.isInteger()&&t.kind!=TypeKind::Unknown&&t.kind!=TypeKind::Generic)
                diagnostics_.error("NOE-T3006",e->span,"bitwise '~' requires an integer type");
            return t;
        }
        if(!t.isNumeric()&&t.kind!=TypeKind::Unknown&&t.kind!=TypeKind::Generic)
            diagnostics_.error("NOE-T3006",e->span,"numeric unary operator requires a numeric type");
        return t;
    }
    if(auto e=std::dynamic_pointer_cast<MemberExpr>(expr)){
        Type b=checkExpr(e->object);
        auto f=resolveField(b,e->member);
        if(!f){diagnostics_.error("NOE-T3024",e->span,"type '"+b.name()+"' has no field '"+e->member+"'");return simple(TypeKind::Unknown);}
        e->offset=f->offset;e->fieldSize=f->size;
        e->bitWidth=f->bitWidth;e->bitOffset=f->bitOffset;e->bitUnitBytes=f->bitUnitBytes;
        if(b.kind==TypeKind::Pointer){e->volatileAccess=b.isVolatile;e->baseIsPointer=true;e->baseIsReference=b.isReference;}
        e->fieldType=resolveType(f->typeName,e->span);
        return e->fieldType;
    }
    if(auto e=std::dynamic_pointer_cast<IndexExpr>(expr)){
        Type container=checkExpr(e->object);Type idx=checkExpr(e->index);if(!idx.isInteger()&&idx.kind!=TypeKind::Unknown)diagnostics_.error("NOE-T3025",e->index->span,"index must be an integer");
        if(auto cursor=cursorLayout(container,&e->elementType)){
            e->cursor=*cursor;
            e->elementSize=e->elementType.size();
            return e->elementType;
        }
        if(container.kind==TypeKind::List){
            e->growableListRead=true;
            e->elementSize=8;
            e->elementType=container.element?*container.element:simple(TypeKind::Int);
            return e->elementType;
        }
        if(container.kind==TypeKind::Pointer&&container.pointee){e->baseIsPointer=true;e->baseIsReference=container.isReference;e->elementSize=std::max<std::size_t>(1,container.pointee->size());e->volatileAccess=container.isVolatile;e->elementType=*container.pointee;return e->elementType;}
        if(container.kind==TypeKind::Array&&container.element){e->elementSize=std::max<std::size_t>(1,container.element->size());e->hasFixedBound=true;e->fixedBound=container.count;e->elementType=*container.element;return e->elementType;}
        if(container.kind==TypeKind::Slice&&container.element){e->elementSize=std::max<std::size_t>(1,container.element->size());e->baseIsSlice=true;e->elementType=*container.element;return e->elementType;}
        diagnostics_.error("NOE-T3026",e->span,"indexing requires a pointer, array or slice");return simple(TypeKind::Unknown);
    }
    if(auto e=std::dynamic_pointer_cast<CastExpr>(expr)){Type from=checkExpr(e->value),to=resolveType(e->typeName,e->span);e->rawPointerConversion=(from.kind==TypeKind::Pointer&&!from.isReference)||(to.kind==TypeKind::Pointer&&!to.isReference);bool ok=(from.isNumeric()&&to.isNumeric())||(from.kind==TypeKind::Pointer&&to.kind==TypeKind::Pointer)||(from.kind==TypeKind::Pointer&&(to.kind==TypeKind::Usize||to.kind==TypeKind::Isize))||(to.kind==TypeKind::Pointer&&(from.kind==TypeKind::Usize||from.kind==TypeKind::Isize||from.kind==TypeKind::Int))||(from.kind==TypeKind::Null&&to.kind==TypeKind::Pointer);if(!ok&&from.kind!=TypeKind::Unknown&&to.kind!=TypeKind::Unknown)diagnostics_.error("NOE-T3027",e->span,"cannot cast "+from.name()+" to "+to.name());return to;}
    if(auto e=std::dynamic_pointer_cast<BinaryExpr>(expr)){
        if(e->op==TokenKind::QuestionQuestion){
            Type l=checkExpr(e->left),r=checkExpr(e->right);
            if(l.kind==TypeKind::Pointer && (r==l || r.kind==TypeKind::Null))return l;
            if(l.kind==TypeKind::Null && r.kind==TypeKind::Pointer)return r;
            diagnostics_.error("NQR-T3062",e->span,
              "the ?? operator requires a nullable pointer and a matching pointer fallback",
              "use pointers of the same type, for example: value ?? fallback; use an explicit Result match for errors");
            return simple(TypeKind::Unknown);
        }
        if(e->op==TokenKind::Equal){Type lhs=checkExpr(e->left),rhs=checkExpr(e->right);
            if(lhs.kind==TypeKind::List||rhs.kind==TypeKind::List)
                diagnostics_.error("NQR-T3077",e->span,
                    "cannot reassign or copy a live owned growable list",
                    "use .append() to mutate the list; moving ownership is not implemented");
            if(auto u=std::dynamic_pointer_cast<UnaryExpr>(e->left);u&&u->op==TokenKind::Star){
                Type base=checkExpr(u->operand);
                if(base.kind==TypeKind::Pointer&&base.isReference&&!base.isMutableReference)
                    diagnostics_.error("NQR-T3132",e->span,"cannot mutate through immutable reference '&T'; use '&mut T'");
            }
            if(auto m=std::dynamic_pointer_cast<MemberExpr>(e->left)){
                Type base=checkExpr(m->object);
                if(base.kind==TypeKind::Pointer&&base.isReference&&!base.isMutableReference)
                    diagnostics_.error("NQR-T3132",e->span,"cannot mutate field through immutable reference '&T'; use '&mut T'");
            }
            if(auto n=std::dynamic_pointer_cast<NameExpr>(e->left))if(isConstSymbol(n->name))diagnostics_.error("NOE-T3014",e->span,"cannot assign to const '"+n->name+"'");if(!canAssignValue(lhs,rhs,e->right))diagnostics_.error("NOE-T3001",e->span,"cannot assign "+rhs.name()+" to "+lhs.name(),"use an explicit 'as' cast for narrowing or signedness-changing integer conversions");return lhs;}
        Type l=checkExpr(e->left),r=checkExpr(e->right);switch(e->op){
            case TokenKind::ShiftLeft:case TokenKind::ShiftRight:
                if((!l.isInteger()||!r.isInteger())&&l.kind!=TypeKind::Unknown&&r.kind!=TypeKind::Unknown&&l.kind!=TypeKind::Generic&&r.kind!=TypeKind::Generic){diagnostics_.error("NOE-T3007",e->span,"bitwise shift requires integer operands");return simple(TypeKind::Unknown);}
                return l;
            case TokenKind::Ampersand:case TokenKind::Pipe:case TokenKind::Caret:
                if((!l.isInteger()||!r.isInteger())&&l.kind!=TypeKind::Unknown&&r.kind!=TypeKind::Unknown&&l.kind!=TypeKind::Generic&&r.kind!=TypeKind::Generic){diagnostics_.error("NOE-T3007",e->span,"bitwise operator requires integer operands");return simple(TypeKind::Unknown);}
                if(l.kind==TypeKind::Unknown||r.kind==TypeKind::Unknown||l.kind==TypeKind::Generic||r.kind==TypeKind::Generic)return l;
                if(l.kind==r.kind)return l;
                if(auto literal=literalInteger(e->right);literal&&literalFitsInteger(l,*literal))return l;
                if(auto literal=literalInteger(e->left);literal&&literalFitsInteger(r,*literal))return r;
                if(canAssign(l,r))return l;
                if(canAssign(r,l))return r;
                diagnostics_.error("NOE-T3055",e->span,"mixed integer bitwise operation requires an explicit cast");
                return simple(TypeKind::Unknown);
            case TokenKind::Plus:if(l.kind==TypeKind::String&&r.kind==TypeKind::String)return simple(TypeKind::String);if(l.kind==TypeKind::Pointer&&r.isInteger())return l;if(r.kind==TypeKind::Pointer&&l.isInteger())return r;[[fallthrough]];case TokenKind::Minus:case TokenKind::Star:case TokenKind::Slash:case TokenKind::Percent:
            if((!l.isNumeric()||!r.isNumeric())&&l.kind!=TypeKind::Unknown&&r.kind!=TypeKind::Unknown&&l.kind!=TypeKind::Generic&&r.kind!=TypeKind::Generic){diagnostics_.error("NOE-T3007",e->span,"arithmetic operator requires numeric operands");return simple(TypeKind::Unknown);}
            if(l.kind==TypeKind::Float||r.kind==TypeKind::Float)return simple(TypeKind::Float);
            if(l.kind==TypeKind::Unknown||r.kind==TypeKind::Unknown||l.kind==TypeKind::Generic||r.kind==TypeKind::Generic)return l;
            if(l.kind==r.kind)return l;
            if(l.isInteger()&&r.isInteger()){
                if(auto literal=literalInteger(e->right);literal&&literalFitsInteger(l,*literal))return l;
                if(auto literal=literalInteger(e->left);literal&&literalFitsInteger(r,*literal))return r;
                if(canAssign(l,r))return l;
                if(canAssign(r,l))return r;
                diagnostics_.error("NOE-T3055",e->span,"mixed integer arithmetic requires an explicit cast when neither operand can widen safely");
                return simple(TypeKind::Unknown);
            }
            return l;case TokenKind::Less:case TokenKind::LessEqual:case TokenKind::Greater:case TokenKind::GreaterEqual:case TokenKind::EqualEqual:case TokenKind::BangEqual:case TokenKind::AndAnd:case TokenKind::OrOr:return simple(TypeKind::Bool);default:return simple(TypeKind::Unknown);}
    }
    if(auto e=std::dynamic_pointer_cast<CallExpr>(expr)){
        std::string name=calleeName(e->callee);
        const auto localClosure=resolveLambda(name);
        const auto immediate=std::dynamic_pointer_cast<LambdaExpr>(e->callee);
        if(auto closure=localClosure?localClosure:immediate){
            if(e->args.size()!=closure->parameters.size()){
                diagnostics_.error("NQR-T3115",e->span,"lambda argument count does not match its parameter list");
                return simple(TypeKind::Unknown);
            }
            std::vector<Type> inputs;
            for(const auto& arg:e->args){
                const Type t=checkExpr(arg);
                if(!(t.isNumeric()||t.kind==TypeKind::Bool)||t.size()==0||t.size()>8)
                    diagnostics_.error("NQR-T3116",arg->span,"local lambda arguments must be numeric or bool scalars");
                inputs.push_back(t);
            }
            for(std::size_t i=0;i<inputs.size();++i){
                if(i<closure->parameterAnnotations.size()&&closure->parameterAnnotations[i]){
                    const auto declared=resolveType(*closure->parameterAnnotations[i],closure->span);
                    if(declared!=inputs[i]){
                        diagnostics_.error("NQR-T3116",e->args[i]->span,"lambda argument does not match the declared scalar parameter type");
                        return simple(TypeKind::Unknown);
                    }
                }
            }
            if(!closure->inputTypes.empty()&&closure->inputTypes!=inputs){
                diagnostics_.error("NQR-T3116",e->span,"lambda was inferred for different argument types");
                return simple(TypeKind::Unknown);
            }
            pushScope();
            for(std::size_t i=0;i<inputs.size();++i)define(closure->parameters[i],inputs[i],true,closure->span);
            const Type output=checkLambdaBody(closure->body);
            popScope();
            if(!(output.isNumeric()||output.kind==TypeKind::Bool)||output.size()==0||output.size()>8)
                diagnostics_.error("NQR-T3117",e->span,"local lambda result must be a numeric or bool scalar");
            if(closure->outputType.kind!=TypeKind::Unknown&&closure->outputType!=output)
                diagnostics_.error("NQR-T3117",e->span,"lambda has inconsistent inferred result types");
            closure->inputTypes=inputs;closure->outputType=output;
            if(inputs.size()==1)closure->inputType=inputs.front();
            e->inlineClosureCall=true;e->closureParameter=closure->parameter;
            e->closureParameters=closure->parameters;
            e->closureBody=closure->body;e->builtinResultType=output;
            return output;
        }
        if(resolve(name)){
            diagnostics_.error("NOE-T3010",e->span,"local value '"+name+"' is not callable");
            return simple(TypeKind::Unknown);
        }
        if(name.rfind("atomic.",0)!=0&&name.rfind("wrapping.",0)!=0&&name.rfind("saturating.",0)!=0&&name!="raw.borrow_slice"){
            if(auto member=std::dynamic_pointer_cast<MemberExpr>(e->callee)){
                Type receiver=checkExpr(member->object);
                if((receiver.kind==TypeKind::Slice||receiver.kind==TypeKind::Array||
                    receiver.kind==TypeKind::Pointer) &&
                   (member->member=="borrow"||member->member=="mut_borrow") &&
                   e->args.empty()) {
                    e->builtinText=member->member;
                    const bool mutableBorrow=member->member=="mut_borrow";
                    if(mutableBorrow&&(receiver.kind==TypeKind::Array||receiver.kind==TypeKind::Slice)){
                        const auto owner=std::dynamic_pointer_cast<NameExpr>(member->object);
                        if(!owner||isConstSymbol(owner->name)||
                           (receiver.kind==TypeKind::Slice&&!receiver.isMutableSlice)){
                            diagnostics_.error("NQR-A4207",e->span,
                                "mut_borrow requires a writable named array or an existing mutable slice");
                            return simple(TypeKind::Unknown);
                        }
                    }
                    if(receiver.kind==TypeKind::Array&&receiver.element) {
                        e->borrowReceiverAsSlice=true;
                        e->builtinCount=receiver.count;
                        e->builtinCountKnown=true;
                        e->builtinWidth=std::max<std::size_t>(1,receiver.element->size());
                        Type result;result.kind=TypeKind::Slice;result.element=receiver.element;
                        result.isMutableSlice=mutableBorrow;e->builtinResultType=result;
                        return result;
                    }
                    if(receiver.kind==TypeKind::Slice)receiver.isMutableSlice=mutableBorrow;
                    return receiver;
                }
                if(receiver.kind==TypeKind::List&&e->args.empty()&&
                   (member->member=="move"||member->member=="clone"||member->member=="drop")){
                    const auto owner=std::dynamic_pointer_cast<NameExpr>(member->object);
                    if(!owner){
                        diagnostics_.error("NQR-T3120",e->span,
                            "owned list transfer requires a named local owner");
                        return simple(TypeKind::Unknown);
                    }
                    if(member->member=="move"){
                        e->builtinText="move_owned_list";markMovedSymbol(owner->name);return receiver;
                    }
                    if(member->member=="clone"){
                        e->builtinText="clone_owned_list";return receiver;
                    }
                    e->builtinText="drop_owned_list";markMovedSymbol(owner->name);
                    return simple(TypeKind::Void);
                }
                // Scalar copies are already register values. Keeping copy()
                // as an explicit identity makes ownership boundaries readable
                // without introducing a hidden runtime allocation.
                if((member->member=="copy"||member->member=="clone") &&
                   e->args.empty() && (receiver.isNumeric()||receiver.kind==TypeKind::Bool||
                                       receiver.kind==TypeKind::Null)) {
                    e->builtinText="copy_identity";
                    return receiver;
                }
                if((member->member=="copy"||member->member=="clone") && e->args.empty()) {
                    // Never turn an aggregate or pointer clone into a hidden
                    // descriptor copy. Slices, records, arrays, lists and
                    // pointers can own or reference storage whose lifetime is
                    // checked by Leash; pretending this is a deep clone would
                    // create a second value pointing at freed storage.
                    diagnostics_.error("NQR-T3093",e->span,
                        "deep ."+member->member+"() is not implemented for "+receiver.name()+"",
                        "use an explicit owned copy routine, keep the borrow in its arena, or pass the value by reference; scalar values already copy at zero cost");
                    return simple(TypeKind::Unknown);
                }
                if(receiver.kind==TypeKind::List){
                    const std::string method=member->member=="push"?"append":
                        (member->member=="size"?"length":
                         (member->member=="remove_last"?"pop":member->member));
                    if(method=="append"){
                        if(e->args.size()!=1){
                            diagnostics_.error("NQR-T3073",e->span,"list.append accepts exactly one element",
                                               "write numbers.append(15)");
                        }else{
                            Type value=checkExpr(e->args.front());
                            const Type expected=receiver.element?*receiver.element:simple(TypeKind::Int);
                            if(value!=expected)
                                diagnostics_.error("NQR-T3074",e->args.front()->span,
                                    receiver.name()+".append expects "+expected.name()+", found "+value.name(),
                                    "append an exactly matching element type; no implicit ownership or numeric reinterpretation");
                        }
                        e->growableListMethod=true;
                        e->builtinText="append";
                        return simple(TypeKind::Void);
                    }
                    if(method=="length" && e->args.empty()){
                        e->growableListMethod=true;
                        e->builtinText="length";
                        return simple(TypeKind::Usize);
                    }
                    if(method=="pop" && e->args.empty()){
                        e->growableListMethod=true;e->builtinText="pop";
                        e->builtinResultType=receiver.element?*receiver.element:simple(TypeKind::Int);
                        return e->builtinResultType;
                    }
                    if(method=="clear" && e->args.empty()){
                        e->growableListMethod=true;e->builtinText="clear";
                        return simple(TypeKind::Void);
                    }
                    diagnostics_.error("NQR-T3075",e->span,
                        "unknown growable list method '"+member->member+"'",
                        "use .push(value), .size(), .remove_last() or .clear()");
                    return simple(TypeKind::Unknown);
                }
            }
        }
        if(name.empty()){diagnostics_.error("NOE-T3010",e->span,"only named functions and simple namespaces are callable");return simple(TypeKind::Unknown);}
        if(name=="map_into"||name=="filter_into"){
            auto lambda=e->args.size()==3?
                std::dynamic_pointer_cast<LambdaExpr>(e->args[2]):nullptr;
            if(!lambda&&e->args.size()==3){
                if(auto callback=std::dynamic_pointer_cast<NameExpr>(e->args[2]))
                    lambda=resolveLambda(callback->name);
            }
            if(!lambda||lambda->parameters.size()!=1){
                diagnostics_.error("NQR-T3097",e->span,
                    name+" expects input/output slices and one |item| expression lambda");
                return simple(TypeKind::Unknown);
            }
            const Type source=checkExpr(e->args[0]);
            const Type target=checkExpr(e->args[1]);
            if(source.kind!=TypeKind::Slice||target.kind!=TypeKind::Slice||
               !source.element||!target.element){
                diagnostics_.error("NQR-T3098",e->span,
                    name+" requires two typed slices, not owned or raw pointer inputs");
                return simple(TypeKind::Unknown);
            }
            // Legacy slice(array) remains a valid direct output spelling,
            // but an ordinary shared slice parameter or a stored shared
            // alias is not writable. Named views use .mut_borrow()/[]mut T.
            bool writable=target.isMutableSlice;
            if(auto direct=std::dynamic_pointer_cast<CallExpr>(e->args[1]);
               direct&&calleeName(direct->callee)=="slice"&&direct->builtinCountKnown&&
               !direct->args.empty()&&!direct->rawSliceSource){
                if(auto owner=std::dynamic_pointer_cast<NameExpr>(direct->args[0]);owner&&!isConstSymbol(owner->name))
                    writable=true;
            }
            if(!writable){
                diagnostics_.error("NQR-A4207",e->args[1]->span,
                    "collection callback destination must be a writable array view or []mut slice",
                    "pass slice(writableArray) directly, or use writableArray.mut_borrow() for a named mutable view");
                return simple(TypeKind::Unknown);
            }
            const Type input=*source.element,output=*target.element;
            const auto supported=[](const Type&t){
                return (t.isNumeric()||t.kind==TypeKind::Bool)&&
                    t.size()>0&&t.size()<=8;
            };
            if(!supported(input)||!supported(output))
                diagnostics_.error("NQR-T3098",e->span,
                    "inline map/filter currently supports numeric or bool scalar slices");
            if(!lambda->parameterAnnotations.empty()&&lambda->parameterAnnotations.front()&&
               resolveType(*lambda->parameterAnnotations.front(),lambda->span)!=input){
                diagnostics_.error("NQR-T3116",lambda->span,"collection callback input differs from the declared lambda parameter type");
                return simple(TypeKind::Unknown);
            }
            if(!lambda->inputTypes.empty()&&lambda->inputTypes!=std::vector<Type>{input}){
                diagnostics_.error("NQR-T3116",lambda->span,"collection callback input differs from the inferred lambda signature");
                return simple(TypeKind::Unknown);
            }
            pushScope();
            define(lambda->parameter,input,true,lambda->span);
            const Type result=checkLambdaBody(lambda->body);
            popScope();
            lambda->inputType=input;lambda->inputTypes={input};lambda->outputType=result;
            e->closureParameter=lambda->parameter;e->closureParameters=lambda->parameters;e->closureBody=lambda->body;
            if(name=="map_into"&&result!=output)
                diagnostics_.error("NQR-T3099",lambda->span,
                    "map_into lambda returns "+result.name()+", destination expects "+output.name(),
                    "use an explicit 'as' cast or a matching output slice");
            if(name=="filter_into"&&(result.kind!=TypeKind::Bool||input!=output))
                diagnostics_.error("NQR-T3100",lambda->span,
                    "filter_into needs a bool lambda and matching input/output element types");
            e->inlineLambdaCollection=true;e->builtinText=name;
            e->mapInputType=input;e->mapOutputType=output;
            return simple(TypeKind::Usize);
        }
        if(name=="host"||name=="abi"){
            if(e->args.empty()){
                diagnostics_.error("NOE-T3015",e->span,name+" requires a service name");
                return simple(TypeKind::Unknown);
            }
            Type service=checkExpr(e->args[0]);
            if(service.kind!=TypeKind::String&&service.kind!=TypeKind::Unknown)
                diagnostics_.error("NOE-T3016",e->args[0]->span,"service name must be a string");
            for(std::size_t i=1;i<e->args.size();++i)checkExpr(e->args[i]);
            // A dynamic ABI result has no concrete storage representation in
            // NIR.  Keep the boundary explicit and permit only the stable
            // scalar services until a tagged ABI-value lowering exists.
            const auto serviceName=literalString(e->args[0]);
            if(!serviceName){
                diagnostics_.error("NQR-T3113",e->args[0]->span,
                    "host and abi service names must be string literals with a known result type",
                    "call a typed wrapper or use one of print, clockMillis, platform or textLength directly");
                return simple(TypeKind::Unknown);
            }
            if(*serviceName=="print")e->builtinResultType=simple(TypeKind::Void);
            else if(*serviceName=="clockMillis")e->builtinResultType=simple(TypeKind::I64);
            else if(*serviceName=="platform")e->builtinResultType=simple(TypeKind::String);
            else if(*serviceName=="textLength")e->builtinResultType=simple(TypeKind::Usize);
            else {
                diagnostics_.error("NQR-T3113",e->args[0]->span,
                    "host service '"+*serviceName+"' has no declared Noqeri result type",
                    "wrap the service in a typed Noqeri function before it can cross the checked NIR boundary");
                return simple(TypeKind::Unknown);
            }
            return e->builtinResultType;
        }
        if(name=="sizeOf"||name=="sizeof"||name=="alignOf"||name=="alignof"){
            if(e->args.size()!=1){
                diagnostics_.error("NQR-T3065",e->span,name+" expects one typed value or type","write sizeof(Type) or sizeof(value)");
                return simple(TypeKind::Usize);
            }
            std::optional<Type> resolvedType;
            if(auto n=std::dynamic_pointer_cast<NameExpr>(e->args[0]);n&&!resolve(n->name)){
                Type candidate=typeFromName(n->name);
                if(candidate.kind!=TypeKind::Record||records_.count(candidate.recordName)){
                    if(candidate.kind==TypeKind::Record){
                        const auto& rt=records_.at(candidate.recordName);
                        candidate.recordSize=rt.size;
                        candidate.recordAlignment=rt.alignment;
                    }
                    resolvedType=candidate;
                }
            }
            Type t=resolvedType?*resolvedType:checkExpr(e->args[0]);
            if(t.kind==TypeKind::Unknown||t.kind==TypeKind::Void||t.kind==TypeKind::Generic||
               t.kind==TypeKind::Null||t.size()==0){
                diagnostics_.error("NQR-T3066",e->args[0]->span,
                    "cannot determine the layout of "+t.name(),
                    "supply a concrete type or initialized value (generics specialize before layout)");
            } else {
                e->builtinCount=(name=="sizeOf"||name=="sizeof")?t.size():t.alignment();
                e->builtinCountKnown=true;
            }
            return simple(TypeKind::Usize);
        }
        if(name=="wrapping.add"||name=="wrapping.sub"||name=="wrapping.mul"||
           name=="saturating.add"||name=="saturating.sub"){
            if(e->args.size()!=2){
                diagnostics_.error("NQR-T3133",e->span,name+" expects two integer arguments");
                return simple(TypeKind::Unknown);
            }
            Type l=checkExpr(e->args[0]),r=checkExpr(e->args[1]);
            if((!l.isInteger()||!r.isInteger())&&l.kind!=TypeKind::Unknown&&r.kind!=TypeKind::Unknown){
                diagnostics_.error("NQR-T3134",e->span,name+" requires integer arguments");
                return simple(TypeKind::Unknown);
            }
            Type result=l;
            if(l.kind!=r.kind&&l.isInteger()&&r.isInteger()){
                if(auto lit=literalInteger(e->args[1]);lit&&literalFitsInteger(l,*lit))result=l;
                else if(auto lit=literalInteger(e->args[0]);lit&&literalFitsInteger(r,*lit))result=r;
                else if(canAssign(l,r))result=l;
                else if(canAssign(r,l))result=r;
                else diagnostics_.error("NOE-T3055",e->span,name+" requires matching integer types");
            }
            e->builtinText=name;
            e->builtinResultType=result;
            e->builtinWidth=std::max<std::size_t>(1,result.size());
            return result;
        }
        if(name=="len"){
            if(e->args.size()!=1){diagnostics_.error("NOE-T3040",e->span,"len expects exactly one array or slice");return simple(TypeKind::Usize);}Type t=checkExpr(e->args[0]);if(t.kind==TypeKind::Array){e->builtinCount=t.count;e->builtinCountKnown=true;}
            else if(t.kind==TypeKind::List){e->growableListMethod=true;e->builtinText="length";}
            else if(auto cursor=cursorLayout(t)){e->cursor=*cursor;}
            else if(t.kind!=TypeKind::Slice)
                diagnostics_.error("NOE-T3041",e->args[0]->span,"len expects an array, slice, owned list, or borrowed scalar cursor");
            return simple(TypeKind::Usize);
        }
        if(name=="slice"||name=="raw.borrow_slice"){
            if(e->args.size()==1){Type a=checkExpr(e->args[0]);if(a.kind!=TypeKind::Array||!a.element){diagnostics_.error("NOE-T3042",e->span,"slice(array) expects a fixed array");return simple(TypeKind::Unknown);}e->builtinCount=a.count;e->builtinCountKnown=true;e->builtinWidth=std::max<std::size_t>(1,a.element->size());Type s;s.kind=TypeKind::Slice;s.element=a.element;e->builtinResultType=s;return s;}
            if(e->args.size()==2){
                Type p=checkExpr(e->args[0]),n=checkExpr(e->args[1]);
                if(!n.isInteger()&&n.kind!=TypeKind::Unknown)diagnostics_.error("NOE-T3044",e->args[1]->span,"slice length must be an integer");
                Type s;s.kind=TypeKind::Slice;
                if(p.kind==TypeKind::Pointer&&p.pointee){e->rawSliceSource=true;e->builtinWidth=std::max<std::size_t>(1,p.pointee->size());s.element=p.pointee;e->builtinResultType=s;return s;}
                if(p.kind==TypeKind::Array&&p.element){e->builtinCount=p.count;e->builtinCountKnown=true;e->builtinWidth=std::max<std::size_t>(1,p.element->size());s.element=p.element;e->builtinResultType=s;return s;}if(p.kind==TypeKind::Slice&&p.element){e->builtinWidth=std::max<std::size_t>(1,p.element->size());e->builtinSliceSource=true;s.element=p.element;e->builtinResultType=s;return s;}
                diagnostics_.error("NOE-T3043",e->args[0]->span,"slice(value, length) expects a pointer, fixed array, or slice");return simple(TypeKind::Unknown);
            }
            diagnostics_.error("NOE-T3045",e->span,"slice expects either an array or pointer plus length");return simple(TypeKind::Unknown);
        }
        if(name=="atomic.load"||name=="atomicLoad"||name=="atomic.store"||name=="atomicStore"||name=="atomic.exchange"||name=="atomicExchange"||name=="atomic.compareExchange"||name=="atomicCompareExchange"){
            std::size_t expected=(name.find("compare")!=std::string::npos||name.find("Compare")!=std::string::npos)?3:((name.find("store")!=std::string::npos||name.find("Store")!=std::string::npos||name.find("exchange")!=std::string::npos||name.find("Exchange")!=std::string::npos)?2:1);
            if(e->args.size()!=expected){diagnostics_.error("NOE-T3046",e->span,"wrong argument count for atomic operation");return simple(TypeKind::Unknown);}Type p=checkExpr(e->args[0]);if(p.kind!=TypeKind::Pointer||!p.pointee){diagnostics_.error("NOE-T3047",e->args[0]->span,"atomic operation requires a pointer");return simple(TypeKind::Unknown);}Type value=*p.pointee;if((!value.isInteger()&&value.kind!=TypeKind::Pointer&&value.kind!=TypeKind::Bool)||value.size()>8){diagnostics_.error("NOE-T3048",e->args[0]->span,"atomic values must be integer, bool or pointer sized at most 8 bytes");}e->builtinWidth=std::max<std::size_t>(1,value.size());e->builtinResultType=value;for(std::size_t i=1;i<e->args.size();++i){Type a=checkExpr(e->args[i]);if(!canAssignValue(value,a,e->args[i]))diagnostics_.error("NOE-T3049",e->args[i]->span,"atomic value type mismatch");}if(name.find("store")!=std::string::npos||name.find("Store")!=std::string::npos)return simple(TypeKind::Void);return value;
        }
        if(name=="atomic.fence"||name=="atomicFence"){if(!e->args.empty())diagnostics_.error("NOE-T3050",e->span,"atomic fence takes no arguments");return simple(TypeKind::Void);}
        if(name=="asm"){
            if(e->args.size()!=1||!literalString(e->args[0]))diagnostics_.error("NOE-T3051",e->span,"asm expects one string literal instruction");
            else{
                const std::string eff=e->builtinText;
                if(!eff.empty()&&eff!="none"&&eff!="memory"&&eff!="volatile"&&eff!="all")
                    diagnostics_.error("NQR-T3136",e->span,"unknown asm effects mode '."+eff+"'","use .none, .memory, .volatile, or .all");
                e->builtinText=*literalString(e->args[0]);
                e->volatileAccess=(eff!="none");
            }
            return simple(TypeKind::Void);
        }
        if(name=="intrinsic"){
            if(e->args.empty()||!literalString(e->args[0])){diagnostics_.error("NOE-T3052",e->span,"intrinsic expects a string literal intrinsic name");return simple(TypeKind::Unknown);}
            const std::string id=*literalString(e->args[0]);
            e->builtinText=id;
            std::vector<Type> argTypes;
            for(std::size_t i=1;i<e->args.size();++i)argTypes.push_back(checkExpr(e->args[i]));
            auto expectArgs=[&](std::size_t n){if(argTypes.size()!=n)diagnostics_.error("NOE-T3012",e->span,"wrong argument count for intrinsic '"+id+"'");};
            if(id=="x86.rdtsc"||id=="x86.rdtscp"||id=="x86.read_cr0"||id=="x86.read_cr2"||id=="x86.read_cr3"||id=="x86.read_cr4"){expectArgs(0);return simple(TypeKind::U64);}
            if(id=="x86.rdmsr"){expectArgs(1);return simple(TypeKind::U64);}
            if(id=="x86.wrmsr"){expectArgs(2);return simple(TypeKind::Void);}
            if(id=="x86.write_cr3"){expectArgs(1);return simple(TypeKind::Void);}
            if(id=="x86.cpuid_eax"||id=="x86.cpuid_ebx"||id=="x86.cpuid_ecx"||id=="x86.cpuid_edx"){expectArgs(2);return simple(TypeKind::U32);}
            if(id=="x86.in8"){expectArgs(1);return simple(TypeKind::U8);}
            if(id=="x86.in16"){expectArgs(1);return simple(TypeKind::U16);}
            if(id=="x86.in32"){expectArgs(1);return simple(TypeKind::U32);}
            if(id=="x86.out8"||id=="x86.out16"||id=="x86.out32"){expectArgs(2);return simple(TypeKind::Void);}
            if(id=="x86.invlpg"||id=="x86.clflush"||id=="cpu.prefetch"){expectArgs(1);return simple(TypeKind::Void);}
            if(id=="cpu.popcnt"||id=="cpu.clz"||id=="cpu.ctz"||id=="cpu.bswap64"){expectArgs(1);return simple(TypeKind::U64);}
            if(id=="cpu.bswap32"){expectArgs(1);return simple(TypeKind::U32);}
            if(id=="cpu.rotl64"||id=="cpu.rotr64"){expectArgs(2);return simple(TypeKind::U64);}
            if(id=="x86.pause"||id=="x86.halt"||id=="x86.nop"||id=="x86.cli"||id=="x86.sti"||id=="x86.ud2"||id=="x86.wbinvd"||
               id=="compiler.fence"||id=="cpu.mfence"||id=="cpu.lfence"||id=="cpu.sfence"||
               id=="arm.wfi"||id=="arm.wfe"||id=="arm.sev"||id=="arm.dmb"||id=="arm.dsb"||id=="arm.isb"||id=="arm.yield"){
                expectArgs(0);return simple(TypeKind::Void);
            }
            diagnostics_.error("NOE-T3053",e->span,"unknown intrinsic '"+e->builtinText+"'");return simple(TypeKind::Unknown);
        }
        auto it=functions_.find(name);if(it==functions_.end()){diagnostics_.error("NOE-T3011",e->span,"unknown function '"+name+"'");return simple(TypeKind::Unknown);}const auto&sig=it->second;if(name!="print"&&e->args.size()!=sig.params.size())diagnostics_.error("NOE-T3012",e->span,"wrong argument count for '"+name+"'");
        std::unordered_map<std::string,Type> bindings;
        e->implicitSharedBorrowArgs.assign(e->args.size(),false);
        e->implicitBorrowCounts.assign(e->args.size(),0);
        e->implicitBorrowWidths.assign(e->args.size(),0);
        for(std::size_t i=0;i<e->args.size();++i){
            Type a=checkExpr(e->args[i]);
            if(i<sig.params.size()){
                if(!sig.genericParams.empty()){
                    if(!bindGeneric(sig.params[i],a,bindings))
                        diagnostics_.error("NOE-T3054",e->args[i]->span,"generic argument does not match parameter "+sig.params[i].name());
                }else if(sig.params[i].kind==TypeKind::Slice && a.kind==TypeKind::Array &&
                         sig.params[i].element && a.element && *sig.params[i].element==*a.element){
                    // A mutable slice cannot be manufactured from const or
                    // anonymous storage at an implicit borrow boundary.
                    if(sig.params[i].isMutableSlice){
                        const auto owner=std::dynamic_pointer_cast<NameExpr>(e->args[i]);
                        if(!owner||isConstSymbol(owner->name))
                            diagnostics_.error("NQR-A4207",e->args[i]->span,
                                "implicit mutable slice borrow requires a writable named array");
                    }
                    e->implicitSharedBorrowArgs[i]=true;
                    e->implicitBorrowCounts[i]=a.count;
                    e->implicitBorrowWidths[i]=std::max<std::size_t>(1,a.element->size());
                }else if(!canAssignValue(sig.params[i],a,e->args[i]))
                    diagnostics_.error("NOE-T3013",e->args[i]->span,"argument type mismatch: expected "+sig.params[i].name()+", found "+a.name());
            }
        }
        return substituteGeneric(sig.result,bindings);
    }
    return simple(TypeKind::Unknown);
}
} // namespace noe
