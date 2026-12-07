#include "loan_checker.hpp"
#include <cstdlib>
#include <iostream>
using namespace noe;
static void expect(bool value){if(!value)std::abort();}
static ExprPtr name(const std::string& n){auto e=std::make_shared<NameExpr>();e->name=n;return e;}
static ExprPtr lit(){auto e=std::make_shared<LiteralExpr>();e->value=std::int64_t{1};return e;}
static ExprPtr slice(const std::string& n){auto e=std::make_shared<CallExpr>();e->callee=name("slice");e->args={name(n)};return e;}
static ExprPtr sliceOf(ExprPtr source){auto e=std::make_shared<CallExpr>();e->callee=name("slice");e->args={std::move(source)};return e;}
static StmtPtr let(const std::string& n,ExprPtr value){auto s=std::make_shared<LetStmt>();s->name=n;s->initializer=std::move(value);return s;}
static StmtPtr expr(ExprPtr value){auto s=std::make_shared<ExprStmt>();s->expr=std::move(value);return s;}
static StmtPtr assign(ExprPtr a,ExprPtr b){auto e=std::make_shared<BinaryExpr>();e->op=TokenKind::Equal;e->left=std::move(a);e->right=std::move(b);auto s=std::make_shared<ExprStmt>();s->expr=e;return s;}
static ExprPtr member(const std::string& object,const std::string& field){auto e=std::make_shared<MemberExpr>();e->object=name(object);e->member=field;return e;}
static StmtPtr ret(ExprPtr value){auto s=std::make_shared<ReturnStmt>();s->value=std::move(value);return s;}
static StmtPtr write(const std::string& n){auto e=std::make_shared<IndexExpr>();e->object=name(n);e->index=lit();return assign(e,lit());}
static ExprPtr methodCall(const std::string& object,const std::string& method){auto callee=std::make_shared<MemberExpr>();callee->object=name(object);callee->member=method;auto call=std::make_shared<CallExpr>();call->callee=callee;return call;}
static ExprPtr lambdaReset(const std::string& object){auto lambda=std::make_shared<LambdaExpr>();lambda->parameter="item";lambda->body=methodCall(object,"reset");return lambda;}
static std::shared_ptr<BlockStmt> block(std::initializer_list<StmtPtr> statements){auto s=std::make_shared<BlockStmt>();s->statements=statements;return s;}
static StmtPtr branch(StmtPtr a,StmtPtr b={}){auto s=std::make_shared<IfStmt>();s->condition=lit();s->thenBranch=std::move(a);s->elseBranch=std::move(b);return s;}
static StmtPtr loop(StmtPtr body){auto s=std::make_shared<WhileStmt>();s->condition=lit();s->body=std::move(body);return s;}
static bool rejected(std::initializer_list<StmtPtr> stmts){FunctionStmt fn;fn.body=block(stmts);Diagnostics d;detail::LexicalLoanChecker(d).function(fn);return d.hasErrors();}
int main(){
    expect(rejected({let("a",lit()),let("v",slice("a")),write("a")}));
    expect(!rejected({let("a",lit()),block({let("v",slice("a"))}),write("a")}));
    expect(!rejected({let("a",lit()),let("v",slice("a")),block({let("a",lit()),write("a")})}));
    expect(rejected({let("a",lit()),let("v",slice("a")),block({let("v",lit()),write("a")})}));
    expect(rejected({let("a",lit()),let("b",lit()),let("v",slice("a")),branch(block({assign(name("v"),slice("b"))})),write("b")}));
    expect(rejected({let("a",lit()),let("b",lit()),let("v",slice("a")),loop(block({assign(name("v"),slice("b")),std::make_shared<BreakStmt>(),assign(name("v"),slice("a"))})),write("b")}));
    expect(rejected({let("a",lit()),let("b",lit()),let("v",slice("a")),loop(block({write("b"),assign(name("v"),slice("b"))}))}));
    expect(rejected({let("a",lit()),let("v",slice("a")),let("w",name("v")),write("v")}));
    expect(!rejected({let("a",lit()),let("v",slice("a")),write("v")}));
    // Different offsets are still views of the same backing storage.
    auto offsetA=std::make_shared<IndexExpr>();offsetA->object=name("a");offsetA->index=lit();
    auto offsetB=std::make_shared<IndexExpr>();offsetB->object=name("a");offsetB->index=lit();
    expect(rejected({let("a",lit()),let("left",sliceOf(offsetA)),let("right",sliceOf(offsetB)),write("a")}));
    // Reset invalidates every view rooted in the arena. The same rule must
    // hold when reset appears in a branch, loop body, or captured closure.
    expect(rejected({let("arena",lit()),let("view",methodCall("arena","alloc")),expr(methodCall("arena","reset"))}));
    expect(rejected({let("arena",lit()),let("view",methodCall("arena","alloc")),branch(block({expr(methodCall("arena","reset"))}))}));
    expect(rejected({let("arena",lit()),let("view",methodCall("arena","alloc")),loop(block({expr(methodCall("arena","reset"))}))}));
    expect(rejected({let("arena",lit()),let("view",methodCall("arena","alloc")),expr(lambdaReset("arena"))}));
    // Borrow origins stored in aggregate fields remain live and cannot
    // escape function-owned storage.
    expect(rejected({let("a",lit()),let("holder",lit()),assign(member("holder","view"),slice("a")),write("a")}));
    expect(rejected({let("a",lit()),let("holder",lit()),assign(member("holder","view"),slice("a")),ret(member("holder","view"))}));
    // Shadowed aggregates have different lexical field identities.
    expect(!rejected({let("a",lit()),let("holder",lit()),assign(member("holder","view"),slice("a")),block({let("holder",lit()),assign(member("holder","view"),lit())})}));
    FunctionStmt borrowedParameter;
    Parameter parameter;parameter.name="input";parameter.annotation="[]int";
    borrowedParameter.params.push_back(parameter);
    borrowedParameter.body=block({ret(name("input"))});
    Diagnostics parameterDiagnostics;
    detail::LexicalLoanChecker(parameterDiagnostics).function(borrowedParameter);
    expect(!parameterDiagnostics.hasErrors());

    // Rust-grade move, use-after-move, double-move, and move-while-borrowed checks:
    auto moveCall=[&](const std::string& v){
        auto c=std::make_shared<CallExpr>();c->callee=name("move");c->args={name(v)};return c;
    };
    auto mutBorrowCall=[&](const std::string& obj){
        return methodCall(obj,"mut_borrow");
    };
    // 1. Use-after-move is rejected
    expect(rejected({let("x",lit()),expr(moveCall("x")),expr(name("x"))}));
    // 2. Double-move is rejected
    expect(rejected({let("x",lit()),expr(moveCall("x")),expr(moveCall("x"))}));
    // 3. Re-initializing after move restores ownership
    expect(!rejected({let("x",lit()),expr(moveCall("x")),assign(name("x"),lit()),expr(name("x"))}));
    // 4. Move in one branch -> MaybeMoved -> use after branch rejected
    expect(rejected({let("x",lit()),branch(block({expr(moveCall("x"))})),expr(name("x"))}));
    // 5. Move while borrow is still live is rejected
    expect(rejected({let("x",lit()),let("v",slice("x")),expr(moveCall("x")),expr(name("v"))}));
    // 6. Two simultaneous exclusive mutable borrows are rejected
    expect(rejected({let("x",lit()),let("m1",mutBorrowCall("x")),let("m2",mutBorrowCall("x")),expr(name("m1")),expr(name("m2"))}));
    // 7. Shared borrow while exclusive mutable borrow is live is rejected
    expect(rejected({let("x",lit()),let("m1",mutBorrowCall("x")),let("s1",slice("x")),expr(name("m1")),expr(name("s1"))}));

    std::cout<<"loan checker AST tests passed\n";
}
