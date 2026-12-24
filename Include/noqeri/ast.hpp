#pragma once
#include "diagnostics.hpp"
#include "types.hpp"
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace noe {

enum class TokenKind {
    Eof, Identifier, Integer, Float, String, InterpolatedString,
    LineComment, BlockComment,
    Let, Const, Function, If, Else, While, Repeat, Break, Continue, Return, True, False, Null,
    Import, Module, Record, Class, Extern, Export, Volatile, As, Throw, Try, Unsafe,
    LParen, RParen, LBrace, RBrace, LBracket, RBracket,
    Comma, Colon, ColonEqual, Semicolon, Dot, DotDot, DotDotEqual, At,
    Plus, Minus, Star, Slash, Percent, Ampersand, Caret, Tilde,
    ShiftLeft, ShiftRight,
    Bang, BangEqual, Equal, EqualEqual,
    Less, LessEqual, Greater, GreaterEqual,
    AndAnd, OrOr, Pipe, Question, QuestionQuestion
};

struct Token { TokenKind kind=TokenKind::Eof; std::string lexeme; Span span; };
const char* tokenKindName(TokenKind kind);

using Literal = std::variant<std::monostate,std::int64_t,double,bool,std::string>;

struct Expr { virtual ~Expr()=default; Span span; };
using ExprPtr = std::shared_ptr<Expr>;
struct LiteralExpr final : Expr { Literal value; };
struct NameExpr final : Expr { std::string name; bool aggregateStorage=false; };
struct UnaryExpr final : Expr { TokenKind op; ExprPtr operand; std::size_t memoryWidth=8; bool volatileAccess=false; bool isMutableAddress=false; bool baseIsReference=false; Type memoryType{}; std::size_t tryOkOffset=0,tryValueOffset=0,tryValueWidth=0; };
struct BinaryExpr final : Expr { ExprPtr left; TokenKind op; ExprPtr right; };
// An explicit, borrowed contiguous cursor contract. The frontend validates
// the four fields before setting enabled; NIR never guesses record offsets.
struct CursorLayout { bool enabled=false; std::size_t data=0,length=0,front=0,back=0; };
struct CallExpr final : Expr {
    bool inlineLambdaCollection=false;
    bool inlineClosureCall=false;
    std::string closureParameter;
    ExprPtr closureBody;
    Type mapInputType{},mapOutputType{};
    CursorLayout cursor;
    ExprPtr callee;
    std::vector<ExprPtr> args;
    // A fixed array passed to a []T parameter is lowered as a shared slice
    // without requiring an explicit slice(...) wrapper.
    std::vector<bool> implicitSharedBorrowArgs;
    std::vector<std::size_t> implicitBorrowCounts;
    std::vector<std::size_t> implicitBorrowWidths;
    bool borrowReceiverAsSlice=false;
    std::size_t builtinWidth=8;
    std::size_t builtinCount=0;
    bool builtinCountKnown=false;
    bool builtinSliceSource=false;
    bool rawSliceSource=false;
    std::string builtinText;
    bool growableListMethod=false;
    bool volatileAccess=false;
    Type builtinResultType{};
    // Checked language-level effect boundary. This is not an ordinary ABI
    // call: the type checker verifies the enclosing `uses` capability and
    // the lowerer emits an explicit EffectCall instruction.
    bool isEffectCall=false;
    std::string effectName;
    std::string effectOperation;
};
struct CastExpr final : Expr { ExprPtr value; std::string typeName; bool rawPointerConversion=false; };
struct IndexExpr final : Expr { CursorLayout cursor; ExprPtr object,index; std::size_t elementSize=1; bool volatileAccess=false; bool baseIsSlice=false; bool baseIsPointer=false; bool baseIsReference=false; bool hasFixedBound=false; std::size_t fixedBound=0; bool growableListRead=false; Type elementType{}; };
struct MemberExpr final : Expr { ExprPtr object; std::string member; std::size_t offset=0; std::size_t fieldSize=0; std::size_t bitWidth=0; std::size_t bitOffset=0; std::size_t bitUnitBytes=0; bool volatileAccess=false; bool baseIsPointer=false; bool baseIsReference=false; Type fieldType{}; };
struct ArrayExpr final : Expr { std::vector<ExprPtr> elements; std::size_t elementSize=0; };
struct InterpolatedStringExpr final : Expr {
    std::vector<ExprPtr> parts;
    std::vector<Type> partTypes;
};
// Non-escaping expression lambdas. A full closure value/function-pointer
// ABI is intentionally outside this bounded collection lowering.
struct LambdaExpr final : Expr {
    std::string parameter;
    ExprPtr body;
    Type inputType{},outputType{};
};
// Inferred, stack-backed structural record. Field offsets are computed by
// type checking before NIR lowering; values are evaluated in source order.
struct AnonymousField { std::string name; ExprPtr initializer; Span span; Type type{}; std::size_t offset=0,size=0; };
struct AnonymousRecordExpr final : Expr { std::vector<AnonymousField> fields; std::string typeName; std::size_t size=0,alignment=1; };
struct ConditionalExpr final : Expr { ExprPtr condition; ExprPtr thenExpr; ExprPtr elseExpr; };
struct ComprehensionExpr final : Expr {
    std::string varName;
    ExprPtr source;
    ExprPtr filter;
    ExprPtr body;
    Type varType{};
    Type elementType{};
    std::size_t sourceFixedCount=0;
    bool sourceIsSlice=false;
    bool sourceIsList=false;
    bool sourceIsArray=false;
};

struct Stmt { virtual ~Stmt()=default; Span span; };
using StmtPtr = std::shared_ptr<Stmt>;
struct ExprStmt final : Stmt { ExprPtr expr; };
struct PartitionAttribute { std::string strategy; std::uint32_t nodes=0; std::size_t elements=0; };
struct LetStmt final : Stmt { bool inferredGrowableIntList=false; bool inferredGrowableList=false; bool ownsListResult=false; Type inferredGrowableElementType{}; bool borrowedListLoopCapture=false; std::optional<PartitionAttribute> partition; bool isConst=false; std::string name; std::optional<std::string> annotation; ExprPtr initializer; bool zeroInitialized=false; bool zeroRequiresStorage=false; std::size_t zeroStorageBytes=0; };
struct BlockStmt final : Stmt { std::vector<StmtPtr> statements; bool isUnsafe=false; };
struct IfStmt final : Stmt { ExprPtr condition; StmtPtr thenBranch; StmtPtr elseBranch; };
struct WhileStmt final : Stmt { ExprPtr condition; StmtPtr body; };
struct DeferStmt final : Stmt { StmtPtr action; };
struct ComptimeAssertStmt final : Stmt { ExprPtr condition; std::string message; };
struct BreakStmt final : Stmt {};
struct ContinueStmt final : Stmt {};
struct ReturnStmt final : Stmt { ExprPtr value; };
struct ThrowStmt final : Stmt { ExprPtr value; };
struct Parameter { std::string name; std::optional<std::string> annotation; Span span; };
struct FunctionStmt final : Stmt {
    std::string name;
    std::vector<std::string> genericParams;
    std::unordered_map<std::string,std::vector<std::string>> genericConstraints;
    std::vector<Parameter> params;
    std::optional<std::string> returnType;
    std::shared_ptr<BlockStmt> body;
    bool isExtern=false;
    bool isExport=false;
    bool isForward=false;
    bool isNoAlloc=false;
    bool isNoBlock=false;
    std::optional<std::string> abiName;
    std::optional<std::string> sectionName;
    std::size_t explicitAlignment=0;
    std::vector<std::string> usesEffects;
};
struct EffectOpDecl { std::string name; std::vector<Parameter> params; std::optional<std::string> returnType; Span span; };
struct EffectStmt final : Stmt { std::string name; std::vector<EffectOpDecl> operations; };
struct RecordField { std::string name,typeName; Span span; std::size_t offset=0,size=0; std::size_t bitWidth=0; std::size_t bitOffset=0; std::size_t bitUnitBytes=0; };
struct RecordStmt final : Stmt {
    std::string name;
    std::vector<std::string> genericParams;
    std::vector<RecordField> fields;
    std::size_t size=0,alignment=1;
    std::size_t explicitAlignment=0;
    bool isPacked=false;
    std::optional<std::string> bitOrder;
    std::optional<std::string> bitBackingType;
};
struct ImportStmt final : Stmt { std::string path; std::optional<std::string> alias; };
struct ModuleStmt final : Stmt { std::string name; };
struct Program { std::vector<StmtPtr> statements; };

} // namespace noe
