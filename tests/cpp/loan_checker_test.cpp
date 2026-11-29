#include "loan_checker.hpp"
#include <cstdlib>
#include <iostream>
using namespace noe;
static void expect(bool value){if(!value)std::abort();}
static ExprPtr name(const std::string& n){auto e=std::make_shared<NameExpr>();e->name=n;return e;}
static ExprPtr lit(){auto e=std::make_shared<LiteralExpr>();e->value=std::int64_t{1};return e;}
static ExprPtr slice(const std::string& n){auto e=std::make_shared<CallExpr>();e->callee=name("slice");e->args={name(n)};return e;}
static StmtPtr let(const std::string& n,ExprPtr value){auto s=std::make_shared<LetStmt>();s->name=n;s->initializer=std::move(value);return s;}
static StmtPtr assign(ExprPtr a,ExprPtr b){auto e=std::make_shared<BinaryExpr>();e->op=TokenKind::Equal;e->left=std::move(a);e->right=std::move(b);auto s=std::make_shared<ExprStmt>();s->expr=e;return s;}
static StmtPtr write(const std::string& n){auto e=std::make_shared<IndexExpr>();e->object=name(n);e->index=lit();return assign(e,lit());}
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
    std::cout<<"loan checker AST tests passed\n";
}
