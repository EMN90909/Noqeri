#include "noe.hpp"
#include <algorithm>
#include <cctype>
#include <functional>
#include <stdexcept>

namespace noe {
namespace {
struct ParseError:std::runtime_error{using std::runtime_error::runtime_error;};

bool isNameKind(TokenKind kind){
    switch(kind){
        case TokenKind::Identifier:
        case TokenKind::Let: case TokenKind::Const: case TokenKind::Function:
        case TokenKind::If: case TokenKind::Else: case TokenKind::While: case TokenKind::Repeat:
        case TokenKind::Return: case TokenKind::Import: case TokenKind::Module:
        case TokenKind::Record: case TokenKind::Class: case TokenKind::Extern:
        case TokenKind::Export: case TokenKind::Volatile: case TokenKind::As:
        case TokenKind::Throw: case TokenKind::Try: case TokenKind::Unsafe:
            return true;
        default:return false;
    }
}

std::string decodeStringLiteral(const std::string& lexeme){
    if(lexeme.size()<2)return {};
    std::string out;
    out.reserve(lexeme.size()-2);
    for(std::size_t i=1;i+1<lexeme.size();++i){
        char c=lexeme[i];
        if(c!='\\'||i+2>=lexeme.size()){out+=c;continue;}
        char escaped=lexeme[++i];
        switch(escaped){
            case '\\':out+='\\';break;
            case '"':out+='"';break;
            case 'n':out+='\n';break;
            case 'r':out+='\r';break;
            case 't':out+='\t';break;
            case '0':out+='\0';break;
            default:out+=escaped;break;
        }
    }
    return out;
}
}

Parser::Parser(std::vector<Token> tokens,Diagnostics& diagnostics):tokens_(std::move(tokens)),diagnostics_(diagnostics){}

Program Parser::parse(){
    Program p;
    while(!check(TokenKind::Eof)){
        try{p.statements.push_back(declaration());}
        catch(const ParseError&){synchronize();}
    }
    return p;
}

StmtPtr Parser::declaration(){
    std::optional<PartitionAttribute> pendingPartition;
    std::optional<Span> partitionSpan;
    bool attrNoAlloc=false,attrNoBlock=false,attrPacked=false;
    std::optional<std::string> attrAbi,attrSection,attrBitOrder,attrBitBacking;
    std::size_t attrAlign=0;
    bool hasFnOrRecAttr=false;

    while(match({TokenKind::At})){
        const Token& attribute=consumeName("expected attribute name");
        if(attribute.lexeme=="partition"){
            consume(TokenKind::LParen,"expected '(' after @partition");
            const Token& strategyKey=consumeName("expected strategy property");
            if(strategyKey.lexeme!="strategy"){diagnostics_.error("NQR-PGAS101",strategyKey.span,"@partition first property must be strategy");throw ParseError("parse");}
            consume(TokenKind::Colon,"expected ':' after strategy");
            const Token& strategyValue=consume(TokenKind::String,"expected quoted block/cyclic strategy");
            const std::string strategy=decodeStringLiteral(strategyValue.lexeme);
            if(strategy!="block"&&strategy!="cyclic"){diagnostics_.error("NQR-PGAS102",strategyValue.span,"partition strategy must be block or cyclic");throw ParseError("parse");}
            consume(TokenKind::Comma,"expected ',' before nodes property");
            const Token& nodesKey=consumeName("expected nodes property");
            if(nodesKey.lexeme!="nodes"){diagnostics_.error("NQR-PGAS103",nodesKey.span,"@partition second property must be nodes");throw ParseError("parse");}
            consume(TokenKind::Colon,"expected ':' after nodes");
            const Token& count=consume(TokenKind::Integer,"expected integer number of nodes");
            if(count.lexeme.size()>4||count.lexeme.empty()||count.lexeme.find_first_not_of("0123456789")!=std::string::npos){diagnostics_.error("NQR-PGAS104",count.span,"nodes must be an integer between 1 and 1024");throw ParseError("parse");}
            const unsigned long parsed=std::stoul(count.lexeme);
            if(parsed==0||parsed>1024){diagnostics_.error("NQR-PGAS104",count.span,"nodes must be an integer between 1 and 1024");throw ParseError("parse");}
            consume(TokenKind::RParen,"expected ')' after @partition properties");
            pendingPartition=PartitionAttribute{strategy,static_cast<std::uint32_t>(parsed),0};
            partitionSpan=attribute.span;
        }else if(attribute.lexeme=="noalloc"){
            if(match({TokenKind::LParen}))consume(TokenKind::RParen,"expected ')' after @noalloc");
            attrNoAlloc=true;hasFnOrRecAttr=true;
        }else if(attribute.lexeme=="noblock"){
            if(match({TokenKind::LParen}))consume(TokenKind::RParen,"expected ')' after @noblock");
            attrNoBlock=true;hasFnOrRecAttr=true;
        }else if(attribute.lexeme=="packed"){
            if(match({TokenKind::LParen}))consume(TokenKind::RParen,"expected ')' after @packed");
            attrPacked=true;hasFnOrRecAttr=true;
        }else if(attribute.lexeme=="abi"){
            consume(TokenKind::LParen,"expected '(' after @abi");
            const Token& val=consume(TokenKind::String,"expected quoted ABI name");
            consume(TokenKind::RParen,"expected ')' after @abi");
            attrAbi=decodeStringLiteral(val.lexeme);hasFnOrRecAttr=true;
        }else if(attribute.lexeme=="section"){
            consume(TokenKind::LParen,"expected '(' after @section");
            const Token& val=consume(TokenKind::String,"expected quoted section name");
            consume(TokenKind::RParen,"expected ')' after @section");
            attrSection=decodeStringLiteral(val.lexeme);hasFnOrRecAttr=true;
        }else if(attribute.lexeme=="align"){
            consume(TokenKind::LParen,"expected '(' after @align");
            const Token& count=consume(TokenKind::Integer,"expected alignment in bytes");
            std::size_t n=0;
            try{n=static_cast<std::size_t>(std::stoull(count.lexeme,nullptr,0));}catch(...){n=0;}
            if(n==0||(n&(n-1))!=0){diagnostics_.error("NQR-P2040",count.span,"@align requires a positive power-of-two byte alignment");throw ParseError("parse");}
            consume(TokenKind::RParen,"expected ')' after @align");
            attrAlign=n;hasFnOrRecAttr=true;
        }else if(attribute.lexeme=="cc"){
            consume(TokenKind::LParen,"expected '(' after @cc");
            const Token& val=consume(TokenKind::String,"expected quoted calling convention");
            consume(TokenKind::RParen,"expected ')' after @cc");
            attrAbi=decodeStringLiteral(val.lexeme);hasFnOrRecAttr=true;
        }else if(attribute.lexeme=="naked"){
            if(match({TokenKind::LParen}))consume(TokenKind::RParen,"expected ')' after @naked");
            attrAbi="naked";hasFnOrRecAttr=true;
        }else if(attribute.lexeme=="repr"){
            consume(TokenKind::LParen,"expected '(' after @repr");
            if(check(TokenKind::String))advance(); else consumeName("expected repr kind (e.g. C, packed)");
            consume(TokenKind::RParen,"expected ')' after @repr");
            hasFnOrRecAttr=true;
        }else if(attribute.lexeme=="inline"||attribute.lexeme=="noinline"){
            if(match({TokenKind::LParen})){
                if(check(TokenKind::String))advance(); else if(!check(TokenKind::RParen))advance();
                consume(TokenKind::RParen,"expected ')' after @inline");
            }
            hasFnOrRecAttr=true;
        }else if(attribute.lexeme=="target_feature"){
            consume(TokenKind::LParen,"expected '(' after @target_feature");
            const Token& val=consume(TokenKind::String,"expected quoted target_feature ISA name");
            consume(TokenKind::RParen,"expected ')' after @target_feature");
            (void)val;hasFnOrRecAttr=true;
        }else if(attribute.lexeme=="bits"){
            std::string order="lsb0";
            std::optional<std::string> backing;
            consume(TokenKind::LParen,"expected '(' after @bits");
            if(!check(TokenKind::RParen)){
                const Token& first=peek();
                if(first.lexeme=="u8"||first.lexeme=="u16"||first.lexeme=="u32"||first.lexeme=="u64"){
                    backing=first.lexeme;
                    advance();
                    if(match({TokenKind::Comma})){
                        const Token& key=consumeName("expected 'order' in @bits");
                        if(key.lexeme!="order"){diagnostics_.error("NQR-P2045",key.span,"@bits expected 'order: lsb0' or 'order: msb0'");throw ParseError("parse");}
                        consume(TokenKind::Colon,"expected ':' after order");
                        const Token& ord=consumeName("expected 'lsb0' or 'msb0'");
                        if(ord.lexeme=="msb"||ord.lexeme=="msb0")order="msb0";
                        else if(ord.lexeme=="lsb"||ord.lexeme=="lsb0")order="lsb0";
                        else{diagnostics_.error("NQR-P2045",ord.span,"@bits order must be 'lsb0' or 'msb0'");throw ParseError("parse");}
                    }
                }else{
                    diagnostics_.error("NQR-P2045",first.span,"@bits backing type must be u8, u16, u32, or u64");
                    throw ParseError("parse");
                }
            }else{
                diagnostics_.error("NQR-P2045",peek().span,"@bits requires a backing unsigned integer type (u8, u16, u32, or u64)");
                throw ParseError("parse");
            }
            consume(TokenKind::RParen,"expected ')' after @bits");
            attrBitOrder=order;attrBitBacking=backing;hasFnOrRecAttr=true;
        }else{
            diagnostics_.error("NQR-PGAS100",attribute.span,"unknown attribute @"+attribute.lexeme);
            throw ParseError("parse");
        }
    }

    if(pendingPartition){
        if(!match({TokenKind::Let})){
            diagnostics_.error("NQR-PGAS105",*partitionSpan,"@partition can annotate only a typed let declaration");
            throw ParseError("parse");
        }
        auto declared=letDeclaration(false);
        auto variable=std::dynamic_pointer_cast<LetStmt>(declared);
        variable->partition=pendingPartition;
        return declared;
    }

    bool isExport=false,isExtern=false;
    if(match({TokenKind::Export})) isExport=true;
    if(match({TokenKind::Extern})) isExtern=true;
    if(isExport && match({TokenKind::Extern})) isExtern=true;
    if(isExtern && match({TokenKind::Export})) isExport=true;

    auto nextKind=[&](std::size_t offset)->TokenKind{
        const auto index=current_+offset;
        return index<tokens_.size()?tokens_[index].kind:TokenKind::Eof;
    };
    const bool functionDecl=check(TokenKind::Function)&&isNameKind(nextKind(1))&&(nextKind(2)==TokenKind::LParen||nextKind(2)==TokenKind::Less);
    if((isExport||isExtern)||functionDecl){
        if(!match({TokenKind::Function})){diagnostics_.error("NOE-P2010",peek().span,"export/extern currently apply to function declarations");throw ParseError("parse");}
        auto s=functionDeclaration(isExtern,isExport);
        if(auto fn=std::dynamic_pointer_cast<FunctionStmt>(s)){
            fn->isNoAlloc=attrNoAlloc;
            fn->isNoBlock=attrNoBlock;
            fn->abiName=attrAbi;
            fn->sectionName=attrSection;
            fn->explicitAlignment=attrAlign;
        }
        return s;
    }
    if(check(TokenKind::Record)&&isNameKind(nextKind(1))&&nextKind(2)==TokenKind::LBrace){
        advance();
        auto s=recordDeclaration();
        if(auto rec=std::dynamic_pointer_cast<RecordStmt>(s)){
            rec->explicitAlignment=attrAlign;
            rec->isPacked=attrPacked;
            rec->bitOrder=attrBitOrder;
            rec->bitBackingType=attrBitBacking;
        }
        return s;
    }
    if(hasFnOrRecAttr){
        diagnostics_.error("NQR-P2041",peek().span,"function/struct attribute must precede a function, fn, record, or struct declaration");
        throw ParseError("parse");
    }
    if(check(TokenKind::Identifier)&&peek().lexeme=="effect"&&isNameKind(nextKind(1))&&nextKind(2)==TokenKind::LBrace){
        advance();
        return effectDeclaration();
    }
    if(check(TokenKind::Module)&&isNameKind(nextKind(1))){advance();return moduleDeclaration();}
    if(check(TokenKind::Import)){
        advance();
        if(!check(TokenKind::String)){
            diagnostics_.error("NQR-P2023",peek().span,
                "module imports require a quoted path",
                "write import \"std/list\" for a standard module or import \"./helpers.noqeri\" for a local file");
            throw ParseError("parse");
        }
        return importDeclaration();
    }
    if(match({TokenKind::Let}))return letDeclaration(false);
    if(match({TokenKind::Const}))return letDeclaration(true);

    // Support Grammar 1.5 fresh mutable binding: name := expr or name: Type := expr
    if(isNameKind(peek().kind)){
        if(nextKind(1)==TokenKind::ColonEqual)return letDeclaration(false,true);
        if(nextKind(1)==TokenKind::Colon){
            int depth=0;
            bool isTypedWalrus=false;
            for(std::size_t k=current_+2;k<tokens_.size();++k){
                TokenKind tk=tokens_[k].kind;
                if(tk==TokenKind::LBracket||tk==TokenKind::LParen)++depth;
                else if(tk==TokenKind::RBracket||tk==TokenKind::RParen){if(depth>0)--depth;else break;}
                else if(depth==0&&tk==TokenKind::ColonEqual){isTypedWalrus=true;break;}
                else if(depth==0&&(tk==TokenKind::Equal||tk==TokenKind::Semicolon||tk==TokenKind::LBrace||tk==TokenKind::RBrace||tk==TokenKind::Eof))break;
            }
            if(isTypedWalrus)return letDeclaration(false,true);
        }
    }
    return statement();
}

std::vector<std::string> Parser::parseGenericParams(){
    std::vector<std::string> out;
    if(!match({TokenKind::Less}))return out;
    do{out.push_back(consumeName("expected generic type parameter").lexeme);}while(match({TokenKind::Comma}));
    consume(TokenKind::Greater,"expected '>' after generic parameters");
    return out;
}

std::string Parser::parseTypeName(){
    if(match({TokenKind::Ampersand})){
        bool mut=false;
        if(check(TokenKind::Identifier)&&peek().lexeme=="mut"){advance();mut=true;}
        return std::string(mut?"&mut ":"&")+parseTypeName();
    }
    if(match({TokenKind::Star})){
        bool vol=match({TokenKind::Volatile});
        return std::string("*")+(vol?"volatile ":"")+parseTypeName();
    }
    if(match({TokenKind::LBracket})){
        if(match({TokenKind::RBracket})){
            bool mut=false;
            if(check(TokenKind::Identifier)&&peek().lexeme=="mut"){advance();mut=true;}
            return std::string(mut?"[]mut ":"[]")+parseTypeName();
        }
        if(check(TokenKind::Integer)&&current_+1<tokens_.size()&&tokens_[current_+1].kind==TokenKind::RBracket){
            const Token& count=advance();
            consume(TokenKind::RBracket,"expected ']' after array length");
            std::string element=parseTypeName();
            return "["+element+";"+count.lexeme+"]";
        }
        std::string element=parseTypeName();
        consume(TokenKind::Semicolon,"expected ';' between array element type and length");
        const Token& count=consume(TokenKind::Integer,"expected fixed array length");
        consume(TokenKind::RBracket,"expected ']' after fixed array type");
        return "["+element+";"+count.lexeme+"]";
    }
    const Token& base=consumeName("expected type name");
    return base.lexeme;
}

StmtPtr Parser::moduleDeclaration(){
    const Token& first=consumeName("expected module name");
    std::string name=first.lexeme;
    while(match({TokenKind::Dot}))name+="."+consumeName("expected module name segment").lexeme;
    match({TokenKind::Semicolon});
    auto m=std::make_shared<ModuleStmt>();m->span=first.span;m->name=std::move(name);return m;
}

StmtPtr Parser::importDeclaration(){
    const Token& path=consume(TokenKind::String,"expected quoted import path, for example import \"math.noqeri\"");
    auto i=std::make_shared<ImportStmt>();i->span=path.span;i->path=decodeStringLiteral(path.lexeme);
    if(match({TokenKind::As})){
        const Token& aliasTok=consumeName("expected alias after 'as'");
        i->alias=aliasTok.lexeme;
    }
    match({TokenKind::Semicolon});return i;
}

StmtPtr Parser::recordDeclaration(){
    const Token& name=consumeName("expected record name");
    consume(TokenKind::LBrace,"expected '{' after record name");
    auto r=std::make_shared<RecordStmt>();r->name=name.lexeme;r->span=name.span;
    while(!check(TokenKind::RBrace)&&!check(TokenKind::Eof)){
        const Token& field=consumeName("expected field name");
        consume(TokenKind::Colon,"expected ':' after field name");
        r->fields.push_back(RecordField{field.lexeme,parseTypeName(),field.span});
        match({TokenKind::Comma,TokenKind::Semicolon});
    }
    consume(TokenKind::RBrace,"expected '}' after record fields");
    match({TokenKind::Semicolon});
    return r;
}

StmtPtr Parser::functionDeclaration(bool isExtern,bool isExport){
    const Token& name=consumeName("expected function name");
    auto genericParams=parseGenericParams();
    consume(TokenKind::LParen,"expected '(' after function name");
    std::vector<Parameter> params;
    if(!check(TokenKind::RParen)){
        do{
            const Token& p=consumeName("expected parameter name");
            std::optional<std::string> type;
            if(match({TokenKind::Colon}))type=parseTypeName();
            params.push_back({p.lexeme,type,p.span});
        }while(match({TokenKind::Comma}));
    }
    consume(TokenKind::RParen,"expected ')' after parameters");
    std::optional<std::string> ret;
    if(match({TokenKind::Colon}))ret=parseTypeName();
    else if(match({TokenKind::Minus})){consume(TokenKind::Greater,"expected '>' after '-' in return type");ret=parseTypeName();}
    std::vector<std::string> usesEffects;
    if(check(TokenKind::Identifier)&&peek().lexeme=="uses"){
        advance();
        do{
            usesEffects.push_back(consumeName("expected effect name after 'uses'").lexeme);
        }while(match({TokenKind::Comma}));
    }
    auto fn=std::make_shared<FunctionStmt>();
    fn->span=name.span;fn->name=name.lexeme;fn->genericParams=std::move(genericParams);fn->params=std::move(params);fn->returnType=ret;fn->isExtern=isExtern;fn->isExport=isExport;fn->usesEffects=std::move(usesEffects);
    if(isExtern){match({TokenKind::Semicolon});fn->body=std::make_shared<BlockStmt>();return fn;}
    if(match({TokenKind::Equal})){
        // An expression body can infer a return type when its parameters are
        // fully typed; the type checker owns inference and public ABI rules.
        // Preserve explicit return annotations where the author supplies one.
        auto value=expression();
        match({TokenKind::Semicolon});
        auto result=std::make_shared<ReturnStmt>();
        result->span=name.span;
        result->value=value;
        auto body=std::make_shared<BlockStmt>();
        body->span=name.span;
        body->statements.push_back(result);
        fn->body=body;
        return fn;
    }
    if(!check(TokenKind::LBrace)){
        fn->isForward=true;
        match({TokenKind::Semicolon});
        fn->body=std::make_shared<BlockStmt>();
        return fn;
    }
    advance();
    fn->body=block();
    return fn;
}

StmtPtr Parser::effectDeclaration(){
    const Token& name=consumeName("expected effect name");
    consume(TokenKind::LBrace,"expected '{' after effect name");
    auto eff=std::make_shared<EffectStmt>();
    eff->span=name.span;
    eff->name=name.lexeme;
    while(!check(TokenKind::RBrace)&&!check(TokenKind::Eof)){
        const Token& opName=consumeName("expected effect operation name");
        consume(TokenKind::LParen,"expected '(' after effect operation name");
        std::vector<Parameter> params;
        if(!check(TokenKind::RParen)){
            do{
                const Token& p=consumeName("expected parameter name");
                std::optional<std::string> type;
                if(match({TokenKind::Colon}))type=parseTypeName();
                params.push_back({p.lexeme,type,p.span});
            }while(match({TokenKind::Comma}));
        }
        consume(TokenKind::RParen,"expected ')' after effect operation parameters");
        std::optional<std::string> ret;
        if(match({TokenKind::Colon}))ret=parseTypeName();
        else if(match({TokenKind::Minus})){consume(TokenKind::Greater,"expected '>' after '-' in effect return type");ret=parseTypeName();}
        match({TokenKind::Comma,TokenKind::Semicolon});
        eff->operations.push_back(EffectOpDecl{opName.lexeme,std::move(params),ret,opName.span});
    }
    consume(TokenKind::RBrace,"expected '}' after effect declaration");
    match({TokenKind::Semicolon});
    return eff;
}

StmtPtr Parser::letDeclaration(bool isConst,bool isWalrus){
    const Token& name=consumeName("expected variable name");
    std::optional<std::string> annotation;
    if(match({TokenKind::Colon}))annotation=parseTypeName();
    auto s=std::make_shared<LetStmt>();s->span=name.span;s->isConst=isConst;s->name=name.lexeme;s->annotation=annotation;
    if(isWalrus){
        consume(TokenKind::ColonEqual,"expected ':=' before initial value");
        s->initializer=expression();
    }else if(match({TokenKind::Equal})){
        s->initializer=expression();
    }else{
        if(!annotation){
            diagnostics_.error("NOE-P2011",name.span,"uninitialized variable requires an explicit type annotation","write 'let name: Type' or provide '= value'");
            throw ParseError("parse");
        }
        if(isConst){
            diagnostics_.error("NOE-P2012",name.span,"const declarations require an initializer","use 'let' for a zero-initialized typed local");
            throw ParseError("parse");
        }
        s->zeroInitialized=true;
    }
    match({TokenKind::Semicolon});return s;
}

StmtPtr Parser::statement(){
    auto nextKind=[&](std::size_t offset)->TokenKind{
        const auto index=current_+offset;
        return index<tokens_.size()?tokens_[index].kind:TokenKind::Eof;
    };
    if(match({TokenKind::If}))return ifStatement();
    if(match({TokenKind::While}))return whileStatement();
    if(check(TokenKind::Identifier)&&peek().lexeme=="loop"&&nextKind(1)==TokenKind::LBrace){advance();return loopStatement();}
    if(match({TokenKind::Repeat}))return repeatStatement();
    if(check(TokenKind::Identifier) && peek().lexeme=="for"){advance();return forStatement();}
    if(check(TokenKind::Identifier) && peek().lexeme=="defer"){
        TokenKind nk=nextKind(1);
        if(nk!=TokenKind::Equal&&nk!=TokenKind::LParen&&nk!=TokenKind::LBracket&&nk!=TokenKind::Dot&&nk!=TokenKind::Colon&&nk!=TokenKind::ColonEqual&&nk!=TokenKind::Semicolon&&nk!=TokenKind::Comma&&nk!=TokenKind::RParen&&nk!=TokenKind::RBrace&&nk!=TokenKind::Eof){
            advance();return deferStatement();
        }
    }
    if(match({TokenKind::Break}))return breakStatement();
    if(match({TokenKind::Continue}))return continueStatement();
    if(match({TokenKind::Return}))return returnStatement();
    if(match({TokenKind::Throw}))return throwStatement();
    if(match({TokenKind::Unsafe})){
        Token start=previous();
        consume(TokenKind::LBrace,"expected '{' after unsafe");
        auto body=block();
        body->span=start.span;
        body->isUnsafe=true;
        return body;
    }
    if(check(TokenKind::Identifier)&&peek().lexeme=="comptime"&&nextKind(1)==TokenKind::LBrace){
        Token start=advance();
        consume(TokenKind::LBrace,"expected '{' after comptime");
        auto b=std::make_shared<BlockStmt>();
        b->span=start.span;
        while(!check(TokenKind::RBrace)&&!check(TokenKind::Eof)){
            if(check(TokenKind::Identifier)&&peek().lexeme=="assert"){
                Token atok=advance();
                consume(TokenKind::LParen,"expected '(' after assert");
                auto ca=std::make_shared<ComptimeAssertStmt>();
                ca->span=atok.span;
                ca->condition=expression();
                if(match({TokenKind::Comma})){
                    const Token& msg=consume(TokenKind::String,"expected assertion message string");
                    ca->message=decodeStringLiteral(msg.lexeme);
                }
                consume(TokenKind::RParen,"expected ')' after comptime assert");
                match({TokenKind::Semicolon});
                b->statements.push_back(ca);
            }else{
                diagnostics_.error("NQR-P2044",peek().span,"comptime block currently supports 'assert(condition)' statements");
                synchronize();
                break;
            }
        }
        consume(TokenKind::RBrace,"expected '}' after comptime block");
        return b;
    }
    if(match({TokenKind::LBrace}))return block();
    return expressionStatement();
}
StmtPtr Parser::ifStatement(){Token start=previous();ExprPtr cond=expression();auto s=std::make_shared<IfStmt>();s->span=start.span;s->condition=cond;s->thenBranch=statement();if(match({TokenKind::Else}))s->elseBranch=statement();return s;}
StmtPtr Parser::whileStatement(){Token start=previous();ExprPtr cond=expression();auto s=std::make_shared<WhileStmt>();s->span=start.span;s->condition=cond;s->body=statement();return s;}
StmtPtr Parser::loopStatement(){
    Token start=previous();
    consume(TokenKind::LBrace,"expected '{' after loop");
    auto body=block();
    auto cond=std::make_shared<LiteralExpr>();
    cond->span=start.span;cond->value=true;
    auto s=std::make_shared<WhileStmt>();
    s->span=start.span;s->condition=cond;s->body=body;
    return s;
}
StmtPtr Parser::deferStatement(){
    Token start=previous();
    auto s=std::make_shared<DeferStmt>();
    s->span=start.span;
    if(match({TokenKind::LBrace})){
        s->action=block();
    }else if(match({TokenKind::Unsafe})){
        Token ustart=previous();
        consume(TokenKind::LBrace,"expected '{' after unsafe");
        auto body=block();body->span=ustart.span;body->isUnsafe=true;
        s->action=body;
    }else{
        auto es=std::make_shared<ExprStmt>();
        es->expr=expression();
        es->span=es->expr->span;
        match({TokenKind::Semicolon});
        s->action=es;
    }
    return s;
}
StmtPtr Parser::forStatement(){
    const Token start=previous();
    const Token name=consumeName("expected item name after for");
    if(!(check(TokenKind::Identifier)&&peek().lexeme=="in")){
        diagnostics_.error("NQR-P2022",peek().span,
            "expected 'in' between the item and collection",
            "write 'for item in items { ... }'");
        throw ParseError("parse");
    }
    advance();
    auto source=expression();

    if(match({TokenKind::DotDot,TokenKind::DotDotEqual})){
        const bool inclusive=(previous().kind==TokenKind::DotDotEqual);
        auto endExpr=expression();
        consume(TokenKind::LBrace,"expected '{' after range");
        auto userBody=block();

        const std::string suffix=std::to_string(start.span.source)+"_"+std::to_string(start.span.start);
        const std::string curName="__nq_range_cur_"+suffix;
        const std::string endName="__nq_range_end_"+suffix;
        auto makeName=[&](const std::string& value)->ExprPtr{
            auto r=std::make_shared<NameExpr>();r->span=start.span;r->name=value;return r;
        };
        auto makeOne=[&]()->ExprPtr{
            auto r=std::make_shared<LiteralExpr>();r->span=start.span;r->value=static_cast<std::int64_t>(1);return r;
        };

        auto curInit=std::make_shared<LetStmt>();curInit->span=start.span;
        curInit->name=curName;curInit->initializer=source;
        auto endInit=std::make_shared<LetStmt>();endInit->span=start.span;
        endInit->name=endName;endInit->initializer=endExpr;

        auto cond=std::make_shared<BinaryExpr>();cond->span=start.span;
        cond->left=makeName(curName);
        cond->op=inclusive?TokenKind::LessEqual:TokenKind::Less;
        cond->right=makeName(endName);

        auto itemBind=std::make_shared<LetStmt>();itemBind->span=name.span;
        itemBind->name=name.lexeme;itemBind->initializer=makeName(curName);

        auto addOne=std::make_shared<BinaryExpr>();addOne->span=start.span;
        addOne->left=makeName(curName);addOne->op=TokenKind::Plus;addOne->right=makeOne();
        auto stepAssign=std::make_shared<BinaryExpr>();stepAssign->span=start.span;
        stepAssign->left=makeName(curName);stepAssign->op=TokenKind::Equal;stepAssign->right=addOne;
        auto stepStmt=std::make_shared<ExprStmt>();stepStmt->span=start.span;stepStmt->expr=stepAssign;

        auto loopBody=std::make_shared<BlockStmt>();loopBody->span=userBody->span;
        loopBody->statements.push_back(itemBind);
        loopBody->statements.push_back(stepStmt);
        loopBody->statements.insert(loopBody->statements.end(),userBody->statements.begin(),userBody->statements.end());

        auto loop=std::make_shared<WhileStmt>();loop->span=start.span;
        loop->condition=cond;loop->body=loopBody;

        auto outer=std::make_shared<BlockStmt>();outer->span=start.span;
        outer->statements={curInit,endInit,loop};
        return outer;
    }

    consume(TokenKind::LBrace,"expected '{' after the collection");
    auto userBody=block();

    const std::string suffix=std::to_string(start.span.source)+"_"+
                             std::to_string(start.span.start);
    const std::string collectionName="__nq_for_collection_"+suffix;
    const std::string indexName="__nq_for_index_"+suffix;
    auto makeName=[&](const std::string& value)->ExprPtr{
        auto result=std::make_shared<NameExpr>();
        result->span=start.span;result->name=value;return result;
    };
    auto makeNumber=[&](std::int64_t value)->ExprPtr{
        auto result=std::make_shared<LiteralExpr>();
        result->span=start.span;result->value=value;return result;
    };
    auto makeUsize=[&](ExprPtr value)->ExprPtr{
        auto result=std::make_shared<CastExpr>();result->span=start.span;
        result->value=std::move(value);result->typeName="usize";return result;
    };
    auto collection=std::make_shared<LetStmt>();collection->span=start.span;
    collection->name=collectionName;collection->initializer=source;
    collection->borrowedListLoopCapture=true;
    auto index=std::make_shared<LetStmt>();index->span=start.span;
    index->name=indexName;index->annotation=std::string("usize");
    index->initializer=makeUsize(makeNumber(0));

    auto length=std::make_shared<CallExpr>();length->span=start.span;
    length->callee=makeName("len");length->args.push_back(makeName(collectionName));
    auto condition=std::make_shared<BinaryExpr>();condition->span=start.span;
    condition->left=makeName(indexName);condition->op=TokenKind::Less;
    condition->right=length;

    auto element=std::make_shared<IndexExpr>();element->span=name.span;
    element->object=makeName(collectionName);element->index=makeName(indexName);
    auto binding=std::make_shared<LetStmt>();binding->span=name.span;
    binding->name=name.lexeme;binding->initializer=element;

    auto addition=std::make_shared<BinaryExpr>();addition->span=start.span;
    addition->left=makeName(indexName);addition->op=TokenKind::Plus;
    addition->right=makeUsize(makeNumber(1));
    auto assign=std::make_shared<BinaryExpr>();assign->span=start.span;
    assign->left=makeName(indexName);assign->op=TokenKind::Equal;
    assign->right=addition;
    auto increment=std::make_shared<ExprStmt>();increment->span=start.span;
    increment->expr=assign;

    auto loopBody=std::make_shared<BlockStmt>();loopBody->span=userBody->span;
    loopBody->statements.push_back(binding);
    loopBody->statements.push_back(increment); // continue always advances
    loopBody->statements.insert(loopBody->statements.end(),
        userBody->statements.begin(),userBody->statements.end());
    auto loop=std::make_shared<WhileStmt>();loop->span=start.span;
    loop->condition=condition;loop->body=loopBody;
    auto outer=std::make_shared<BlockStmt>();outer->span=start.span;
    outer->statements={collection,index,loop};
    return outer;
}

StmtPtr Parser::repeatStatement(){
    Token start=previous();
    auto count=expression();
    consume(TokenKind::LBrace,"expected '{' after repeat count");
    auto userBody=block();

    const std::string suffix=std::to_string(start.span.source)+"_"+std::to_string(start.span.start);
    const std::string limitName="__nq_repeat_limit_"+suffix;
    const std::string indexName="__nq_repeat_index_"+suffix;

    auto countCast=std::make_shared<CastExpr>();countCast->span=start.span;countCast->value=count;countCast->typeName="int";
    auto limit=std::make_shared<LetStmt>();limit->span=start.span;limit->name=limitName;limit->annotation=std::string("int");limit->initializer=countCast;

    auto zero=std::make_shared<LiteralExpr>();zero->span=start.span;zero->value=static_cast<std::int64_t>(0);
    auto index=std::make_shared<LetStmt>();index->span=start.span;index->name=indexName;index->annotation=std::string("int");index->initializer=zero;

    auto indexCond=std::make_shared<NameExpr>();indexCond->span=start.span;indexCond->name=indexName;
    auto limitCond=std::make_shared<NameExpr>();limitCond->span=start.span;limitCond->name=limitName;
    auto condition=std::make_shared<BinaryExpr>();condition->span=start.span;condition->left=indexCond;condition->op=TokenKind::Less;condition->right=limitCond;

    auto indexLeft=std::make_shared<NameExpr>();indexLeft->span=start.span;indexLeft->name=indexName;
    auto indexRead=std::make_shared<NameExpr>();indexRead->span=start.span;indexRead->name=indexName;
    auto one=std::make_shared<LiteralExpr>();one->span=start.span;one->value=static_cast<std::int64_t>(1);
    auto add=std::make_shared<BinaryExpr>();add->span=start.span;add->left=indexRead;add->op=TokenKind::Plus;add->right=one;
    auto assign=std::make_shared<BinaryExpr>();assign->span=start.span;assign->left=indexLeft;assign->op=TokenKind::Equal;assign->right=add;
    auto increment=std::make_shared<ExprStmt>();increment->span=start.span;increment->expr=assign;

    auto loopBody=std::make_shared<BlockStmt>();loopBody->span=userBody->span;loopBody->statements.push_back(increment);loopBody->statements.insert(loopBody->statements.end(),userBody->statements.begin(),userBody->statements.end());
    auto loop=std::make_shared<WhileStmt>();loop->span=start.span;loop->condition=condition;loop->body=loopBody;

    auto outer=std::make_shared<BlockStmt>();outer->span=start.span;outer->statements.push_back(limit);outer->statements.push_back(index);outer->statements.push_back(loop);
    return outer;
}
StmtPtr Parser::breakStatement(){Token start=previous();match({TokenKind::Semicolon});auto s=std::make_shared<BreakStmt>();s->span=start.span;return s;}
StmtPtr Parser::continueStatement(){Token start=previous();match({TokenKind::Semicolon});auto s=std::make_shared<ContinueStmt>();s->span=start.span;return s;}
StmtPtr Parser::returnStatement(){Token start=previous();auto s=std::make_shared<ReturnStmt>();s->span=start.span;if(!check(TokenKind::Semicolon)&&!check(TokenKind::RBrace)&&!check(TokenKind::Eof))s->value=expression();match({TokenKind::Semicolon});return s;}
StmtPtr Parser::throwStatement(){Token start=previous();auto s=std::make_shared<ThrowStmt>();s->span=start.span;s->value=expression();match({TokenKind::Semicolon});return s;}
std::shared_ptr<BlockStmt> Parser::block(){auto b=std::make_shared<BlockStmt>();b->span=previous().span;while(!check(TokenKind::RBrace)&&!check(TokenKind::Eof)){try{b->statements.push_back(declaration());}catch(const ParseError&){synchronize();}}consume(TokenKind::RBrace,"expected '}' after block");return b;}
StmtPtr Parser::expressionStatement(){auto s=std::make_shared<ExprStmt>();s->expr=expression();s->span=s->expr->span;match({TokenKind::Semicolon});return s;}

ExprPtr Parser::expression(){return assignment();}
ExprPtr Parser::assignment(){
    auto left=conditional();
    if(match({TokenKind::Equal})){
        Token eq=previous();auto value=assignment();
        bool valid=std::dynamic_pointer_cast<NameExpr>(left)||std::dynamic_pointer_cast<IndexExpr>(left)||std::dynamic_pointer_cast<MemberExpr>(left);
        if(auto u=std::dynamic_pointer_cast<UnaryExpr>(left))valid=u->op==TokenKind::Star;
        if(!valid){diagnostics_.error("NOE-P2004",eq.span,"invalid assignment target");return left;}
        auto b=std::make_shared<BinaryExpr>();b->span=eq.span;b->left=left;b->op=TokenKind::Equal;b->right=value;return b;
    }
    return left;
}
static ExprPtr makeBinary(ExprPtr l,TokenKind op,ExprPtr r,Span span){auto b=std::make_shared<BinaryExpr>();b->left=std::move(l);b->op=op;b->right=std::move(r);b->span=span;return b;}
ExprPtr Parser::conditional(){
    if(match({TokenKind::If})){
        Token start=previous();
        auto cond=expression();
        if(!(check(TokenKind::Identifier)&&peek().lexeme=="then")){
            diagnostics_.error("NQR-P2042",peek().span,"expected 'then' in conditional expression","write 'if condition then a else b'");
            throw ParseError("parse");
        }
        advance();
        auto thenExpr=expression();
        consume(TokenKind::Else,"expected 'else' in conditional expression");
        auto elseExpr=expression();
        auto c=std::make_shared<ConditionalExpr>();
        c->span=start.span;c->condition=cond;c->thenExpr=thenExpr;c->elseExpr=elseExpr;
        return c;
    }
    return coalesce();
}
// Right associative, below logical-or and above assignment.
ExprPtr Parser::coalesce(){
    auto left=logicalOr();
    if(match({TokenKind::QuestionQuestion})){
        auto token=previous();
        auto expr=std::make_shared<BinaryExpr>();
        expr->span=token.span;expr->left=left;expr->op=token.kind;expr->right=coalesce();
        return expr;
    }
    return left;
}
ExprPtr Parser::logicalOr(){auto e=logicalAnd();while(match({TokenKind::OrOr})){auto o=previous();e=makeBinary(e,o.kind,logicalAnd(),o.span);}return e;}
ExprPtr Parser::logicalAnd(){auto e=equality();while(match({TokenKind::AndAnd})){auto o=previous();e=makeBinary(e,o.kind,equality(),o.span);}return e;}
ExprPtr Parser::equality(){auto e=comparison();while(match({TokenKind::EqualEqual,TokenKind::BangEqual})){auto o=previous();e=makeBinary(e,o.kind,comparison(),o.span);}return e;}
ExprPtr Parser::comparison(){auto e=bitOr();while(match({TokenKind::Less,TokenKind::LessEqual,TokenKind::Greater,TokenKind::GreaterEqual})){auto o=previous();e=makeBinary(e,o.kind,bitOr(),o.span);}return e;}
ExprPtr Parser::bitOr(){auto e=bitXor();while(match({TokenKind::Pipe})){auto o=previous();e=makeBinary(e,o.kind,bitXor(),o.span);}return e;}
ExprPtr Parser::bitXor(){auto e=bitAnd();while(match({TokenKind::Caret})){auto o=previous();e=makeBinary(e,o.kind,bitAnd(),o.span);}return e;}
ExprPtr Parser::bitAnd(){auto e=shift();while(match({TokenKind::Ampersand})){auto o=previous();e=makeBinary(e,o.kind,shift(),o.span);}return e;}
ExprPtr Parser::shift(){auto e=term();while(match({TokenKind::ShiftLeft,TokenKind::ShiftRight})){auto o=previous();e=makeBinary(e,o.kind,term(),o.span);}return e;}
ExprPtr Parser::term(){auto e=factor();while(match({TokenKind::Plus,TokenKind::Minus})){auto o=previous();e=makeBinary(e,o.kind,factor(),o.span);}return e;}
ExprPtr Parser::factor(){
    auto e=unary();
    for(;;){
        if(check(TokenKind::Star)&&peek().span.line>previous().span.line){
            std::size_t scan=current_+1;
            while(scan<tokens_.size()&&tokens_[scan].kind==TokenKind::Star)++scan;
            if(scan<tokens_.size()&&isNameKind(tokens_[scan].kind)){
                ++scan;
                while(scan<tokens_.size()){
                    if(tokens_[scan].kind==TokenKind::Dot&&scan+1<tokens_.size()&&isNameKind(tokens_[scan+1].kind)){scan+=2;continue;}
                    if(tokens_[scan].kind==TokenKind::LBracket){
                        int depth=1;++scan;
                        while(scan<tokens_.size()&&depth>0){
                            if(tokens_[scan].kind==TokenKind::LBracket)++depth;
                            else if(tokens_[scan].kind==TokenKind::RBracket)--depth;
                            ++scan;
                        }
                        continue;
                    }
                    break;
                }
                if(scan<tokens_.size()&&tokens_[scan].kind==TokenKind::Equal)break;
            }
        }
        if(!match({TokenKind::Star,TokenKind::Slash,TokenKind::Percent}))break;
        auto o=previous();e=makeBinary(e,o.kind,unary(),o.span);
    }
    return e;
}
ExprPtr Parser::unary(){
    if(match({TokenKind::Bang,TokenKind::Minus,TokenKind::Plus,TokenKind::Tilde,TokenKind::Star,TokenKind::Ampersand,TokenKind::Try})){
        auto op=previous();
        bool isMutAddr=false;
        if(op.kind==TokenKind::Ampersand&&check(TokenKind::Identifier)&&peek().lexeme=="mut"){
            const TokenKind after=current_+1<tokens_.size()?tokens_[current_+1].kind:TokenKind::Eof;
            if(isNameKind(after)||after==TokenKind::LParen){advance();isMutAddr=true;}
        }
        auto u=std::make_shared<UnaryExpr>();
        u->op=op.kind;u->isMutableAddress=isMutAddr;u->operand=unary();u->span=op.span;
        return u;
    }
    return cast();
}
ExprPtr Parser::cast(){auto e=call();while(match({TokenKind::As})){auto c=std::make_shared<CastExpr>();c->span=previous().span;c->value=e;c->typeName=parseTypeName();e=c;}return e;}
ExprPtr Parser::call(){
    auto e=primary();
    for(;;){
        if(match({TokenKind::LParen})){
            auto c=std::make_shared<CallExpr>();c->callee=e;c->span=previous().span;
            auto isAsmCallee=[&](){auto n=std::dynamic_pointer_cast<NameExpr>(e);return n&&n->name=="asm";};
            if(!check(TokenKind::RParen))do{
                if(isAsmCallee()&&check(TokenKind::Identifier)&&peek().lexeme=="effects"&&
                   current_+1<tokens_.size()&&tokens_[current_+1].kind==TokenKind::Colon){
                    advance();advance(); // effects :
                    consume(TokenKind::Dot,"expected '.' before asm effect mode (.none, .memory, .volatile, .all)");
                    const Token& mode=consumeName("expected asm effect mode");
                    c->builtinText=mode.lexeme;
                }else{
                    c->args.push_back(expression());
                }
            }while(match({TokenKind::Comma}));
            consume(TokenKind::RParen,"expected ')' after arguments");e=c;continue;
        }
        if(match({TokenKind::LBracket})){auto x=std::make_shared<IndexExpr>();x->object=e;x->index=expression();x->span=previous().span;consume(TokenKind::RBracket,"expected ']' after index");e=x;continue;}
        if(match({TokenKind::Dot})){const auto& m=consumeName("expected field name after '.'");auto x=std::make_shared<MemberExpr>();x->object=e;x->member=m.lexeme;x->span=m.span;e=x;continue;}
        if(match({TokenKind::Question})){
            // Postfix '?' selects integer-status Try or checked typed
            // Result/Outcome propagation during semantic analysis.
            const auto suffix=previous();
            auto propagate=std::make_shared<UnaryExpr>();
            propagate->op=TokenKind::Question;
            propagate->operand=e;
            propagate->span=suffix.span;
            e=propagate;
            continue;
        }
        break;
    }
    return e;
}
ExprPtr Parser::primary(){
    if(match({TokenKind::Pipe})){
        const Token open=previous();
        const Token name=consumeName("expected lambda parameter after '|'");
        consume(TokenKind::Pipe,"expected closing '|' after lambda parameter");
        auto lambda=std::make_shared<LambdaExpr>();
        lambda->span=open.span;
        lambda->parameter="__nq_lambda_"+std::to_string(open.span.source)+
            "_"+std::to_string(open.span.start)+"_"+name.lexeme;
        lambda->body=expression();
        // Rewrite only references to this lambda's argument; unresolved
        // surrounding names remain lexical captures in the caller scope.
        std::function<void(const ExprPtr&)> rename;
        rename=[&](const ExprPtr&e){
            if(!e)return;
            if(auto n=std::dynamic_pointer_cast<NameExpr>(e)){
                if(n->name==name.lexeme)n->name=lambda->parameter;
            }else if(auto unary=std::dynamic_pointer_cast<UnaryExpr>(e))rename(unary->operand);
            else if(auto binary=std::dynamic_pointer_cast<BinaryExpr>(e)){
                rename(binary->left);rename(binary->right);
            }else if(auto call=std::dynamic_pointer_cast<CallExpr>(e)){
                rename(call->callee);for(const auto&arg:call->args)rename(arg);
            }else if(auto cast=std::dynamic_pointer_cast<CastExpr>(e))rename(cast->value);
            else if(auto index=std::dynamic_pointer_cast<IndexExpr>(e)){
                rename(index->object);rename(index->index);
            }else if(auto member=std::dynamic_pointer_cast<MemberExpr>(e))rename(member->object);
            else if(auto record=std::dynamic_pointer_cast<AnonymousRecordExpr>(e)){
                for(const auto&f:record->fields)rename(f.initializer);
            }else if(auto cond=std::dynamic_pointer_cast<ConditionalExpr>(e)){
                rename(cond->condition);rename(cond->thenExpr);rename(cond->elseExpr);
            }else if(auto comp=std::dynamic_pointer_cast<ComprehensionExpr>(e)){
                rename(comp->source);
                if(comp->varName!=name.lexeme){rename(comp->filter);rename(comp->body);}
            }else if(auto interpolation=std::dynamic_pointer_cast<InterpolatedStringExpr>(e)){
                for(const auto&part:interpolation->parts)rename(part);
            }else if(auto array=std::dynamic_pointer_cast<ArrayExpr>(e)){
                for(const auto&item:array->elements)rename(item);
            }
        };
        rename(lambda->body);
        return lambda;
    }
    if(match({TokenKind::Integer})){auto x=std::make_shared<LiteralExpr>();x->span=previous().span;x->value=static_cast<std::int64_t>(std::stoull(previous().lexeme,nullptr,0));return x;}
    if(match({TokenKind::Float})){auto x=std::make_shared<LiteralExpr>();x->span=previous().span;x->value=std::stod(previous().lexeme);return x;}
    if(match({TokenKind::True,TokenKind::False})){auto x=std::make_shared<LiteralExpr>();x->span=previous().span;x->value=previous().kind==TokenKind::True;return x;}
    if(match({TokenKind::Null})){auto x=std::make_shared<LiteralExpr>();x->span=previous().span;x->value=std::monostate{};return x;}
    if(match({TokenKind::String})){auto x=std::make_shared<LiteralExpr>();x->span=previous().span;x->value=decodeStringLiteral(previous().lexeme);return x;}
    if(match({TokenKind::InterpolatedString})){
        const Token token=previous();
        const std::string contents=decodeStringLiteral(token.lexeme.substr(1));
        auto result=std::make_shared<InterpolatedStringExpr>();
        result->span=token.span;
        std::string text;
        std::size_t substitutions=0;
        auto appendLiteral=[&](){
            if(text.empty())return;
            auto literal=std::make_shared<LiteralExpr>();
            literal->span=token.span;literal->value=text;
            result->parts.push_back(literal);text.clear();
        };
        for(std::size_t i=0;i<contents.size();){
            const char c=contents[i];
            if(c=='{'&&i+1<contents.size()&&contents[i+1]=='{'){
                text.push_back('{');i+=2;continue;
            }
            if(c=='}'&&i+1<contents.size()&&contents[i+1]=='}'){
                text.push_back('}');i+=2;continue;
            }
            if(c=='}'){
                diagnostics_.error("NQR-P2094",token.span,
                    "unmatched closing '}' in interpolated string",
                    "double literal braces as {{ and }}");
                throw ParseError("interpolation");
            }
            if(c!='{'){text.push_back(c);++i;continue;}
            const auto begin=i+1;
            std::size_t end=begin,depth=0;
            bool inString=false,escaped=false;
            for(;end<contents.size();++end){
                const char part=contents[end];
                if(inString){
                    if(escaped){escaped=false;continue;}
                    if(part=='\\') {escaped=true;continue;}
                    if(part=='\"') inString=false;
                    continue;
                }
                if(part=='\"'){inString=true;continue;}
                if(part=='{'){++depth;continue;}
                if(part=='}'){
                    if(depth==0)break;
                    --depth;
                }
            }
            if(end==begin||end>=contents.size()||inString||depth!=0){
                diagnostics_.error("NQR-P2095",token.span,
                    "interpolation requires a complete expression between '{' and '}'",
                    "close the expression and escape literal braces as '{{' and '}}'");
                throw ParseError("interpolation");
            }
            if(++substitutions>64){
                diagnostics_.error("NQR-P2096",token.span,
                    "interpolated string exceeds 64 placeholders");
                throw ParseError("interpolation");
            }
            appendLiteral();
            // Parse each placeholder through the normal expression grammar.
            // This keeps f-strings aligned with the language type checker and
            // permits calls, indexing, arithmetic and parenthesised values
            // without giving interpolation a second, subtly different syntax.
            const std::string expressionText=contents.substr(begin,end-begin);
            Diagnostics placeholderDiagnostics;
            Lexer placeholderLexer("let __nq_interpolation_value = "+expressionText,
                                   placeholderDiagnostics,token.span.source);
            Parser placeholderParser(placeholderLexer.lex(),placeholderDiagnostics);
            Program placeholderProgram=placeholderParser.parse();
            if(placeholderDiagnostics.hasErrors()||placeholderProgram.statements.size()!=1){
                diagnostics_.error("NQR-P2095",token.span,
                    "invalid expression in interpolated string",
                    "use any ordinary scalar expression between '{' and '}'");
                throw ParseError("interpolation");
            }
            auto binding=std::dynamic_pointer_cast<LetStmt>(placeholderProgram.statements.front());
            if(!binding||!binding->initializer){
                diagnostics_.error("NQR-P2095",token.span,"invalid expression in interpolated string");
                throw ParseError("interpolation");
            }
            binding->initializer->span=token.span;
            result->parts.push_back(binding->initializer);
            i=end+1;
        }
        appendLiteral();
        if(result->parts.empty()){
            auto literal=std::make_shared<LiteralExpr>();
            literal->span=token.span;literal->value=std::string{};
            return literal;
        }
        if(result->parts.size()==1&&
           std::dynamic_pointer_cast<LiteralExpr>(result->parts.front()))
            return result->parts.front();
        return result;
    }
    if(isNameKind(peek().kind)){const Token name=advance();auto x=std::make_shared<NameExpr>();x->span=name.span;x->name=name.lexeme;return x;}
    if(match({TokenKind::LBrace})){
        const auto start=previous();
        auto record=std::make_shared<AnonymousRecordExpr>();
        record->span=start.span;
        if(check(TokenKind::RBrace)){
            diagnostics_.error("NQR-P2090",peek().span,
                "cannot infer field types from an empty anonymous record",
                "write { field: value } with at least one typed field");
            throw ParseError("parse");
        }
        do {
            const auto field=consumeName("expected named field in anonymous record");
            consume(TokenKind::Colon,"expected ':' after anonymous record field");
            AnonymousField entry;entry.name=field.lexeme;entry.span=field.span;
            entry.initializer=expression();
            record->fields.push_back(std::move(entry));
            if(record->fields.size()>64){
                diagnostics_.error("NQR-P2091",field.span,
                    "anonymous record exceeds the 64-field limit");
                throw ParseError("parse");
            }
        } while(match({TokenKind::Comma}) && !check(TokenKind::RBrace));
        consume(TokenKind::RBrace,"expected '}' after anonymous record fields");
        return record;
    }
    if(match({TokenKind::LBracket})){
        const Span start=previous().span;
        if(check(TokenKind::RBracket)){
            advance();
            auto a=std::make_shared<ArrayExpr>();a->span=start;return a;
        }
        if(isNameKind(peek().kind)&&current_+1<tokens_.size()&&tokens_[current_+1].kind==TokenKind::Identifier&&tokens_[current_+1].lexeme=="in"){
            const Token varTok=advance();
            advance(); // 'in'
            auto comp=std::make_shared<ComprehensionExpr>();
            comp->span=start;
            comp->varName=varTok.lexeme;
            comp->source=expression();
            if(match({TokenKind::If}))comp->filter=expression();
            if(match({TokenKind::Colon}))comp->body=expression();
            consume(TokenKind::RBracket,"expected ']' after comprehension");
            return comp;
        }
        auto a=std::make_shared<ArrayExpr>();a->span=start;
        auto first=expression();
        if(match({TokenKind::Semicolon})){
            const Token& countTok=consume(TokenKind::Integer,"expected integer repeat count after ';'");
            consume(TokenKind::RBracket,"expected ']' after repeat array literal");
            std::size_t count=0;
            try{count=static_cast<std::size_t>(std::stoull(countTok.lexeme,nullptr,0));}catch(...){count=0;}
            if(count==0||count>65536){
                diagnostics_.error("NQR-P2043",countTok.span,"repeat array count must be between 1 and 65536");
                throw ParseError("parse");
            }
            for(std::size_t idx=0;idx<count;++idx){
                if(auto lit=std::dynamic_pointer_cast<LiteralExpr>(first))a->elements.push_back(std::make_shared<LiteralExpr>(*lit));
                else a->elements.push_back(first);
            }
            return a;
        }
        a->elements.push_back(std::move(first));
        while(match({TokenKind::Comma})){
            if(check(TokenKind::RBracket))break;
            a->elements.push_back(expression());
        }
        consume(TokenKind::RBracket,"expected ']' after array literal");
        return a;
    }
    if(match({TokenKind::LParen})){auto e=expression();consume(TokenKind::RParen,"expected ')' after expression");return e;}
    diagnostics_.error("NOE-P2001",peek().span,"expected expression");throw ParseError("parse");
}

bool Parser::match(std::initializer_list<TokenKind> kinds){for(auto k:kinds)if(check(k)){advance();return true;}return false;}
bool Parser::check(TokenKind kind)const{return peek().kind==kind;}
const Token& Parser::advance(){if(!check(TokenKind::Eof))++current_;return previous();}
const Token& Parser::previous()const{return tokens_[current_-1];}
const Token& Parser::peek()const{return tokens_[current_];}
const Token& Parser::consume(TokenKind kind,const std::string& message){
    if(check(kind))return advance();
    std::string help;
    switch(kind){
        case TokenKind::RParen: help="add ')' to close the opening '('";break;
        case TokenKind::RBrace: help="add '}' to close the opening '{'";break;
        case TokenKind::RBracket: help="add ']' to close the opening '['";break;
        case TokenKind::LBrace: help="add '{' to start a block";break;
        case TokenKind::LParen: help="add '(' before the parameters";break;
        case TokenKind::Colon: help="add ':' between the name and its type";break;
        case TokenKind::Equal: help="add '=' before the value";break;
        default: break;
    }
    diagnostics_.error("NOE-P2000",peek().span,message,help);
    throw ParseError("parse");
}
const Token& Parser::consumeName(const std::string& message){if(isNameKind(peek().kind))return advance();diagnostics_.error("NOE-P2000",peek().span,message);throw ParseError("parse");}
void Parser::synchronize(){if(!check(TokenKind::Eof))advance();while(!check(TokenKind::Eof)){if(previous().kind==TokenKind::Semicolon)return;switch(peek().kind){case TokenKind::Function:case TokenKind::Record:case TokenKind::Module:case TokenKind::Import:case TokenKind::Extern:case TokenKind::Export:case TokenKind::Let:case TokenKind::Const:case TokenKind::If:case TokenKind::While:case TokenKind::Repeat:case TokenKind::Return:case TokenKind::Throw:case TokenKind::Unsafe:return;default:break;}advance();}}
} // namespace noe
