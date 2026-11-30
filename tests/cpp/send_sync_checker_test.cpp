#include "toolchain.hpp"
#include <cassert>
#include <iostream>

using namespace noe;

static ExprPtr name(const std::string& value) {
    auto result=std::make_shared<NameExpr>();result->name=value;return result;
}
static ExprPtr call(const std::string& callee,std::vector<ExprPtr> args) {
    auto result=std::make_shared<CallExpr>();result->callee=name(callee);result->args=std::move(args);return result;
}
static StmtPtr expression(ExprPtr value) {
    auto result=std::make_shared<ExprStmt>();result->expr=std::move(value);return result;
}

int main() {
    auto unsafeRecord=std::make_shared<RecordStmt>();unsafeRecord->name="Unsafe";
    RecordField field;field.name="data";field.typeName="*int";unsafeRecord->fields.push_back(field);
    auto function=std::make_shared<FunctionStmt>();function->name="main";function->body=std::make_shared<BlockStmt>();
    auto pointer=std::make_shared<LetStmt>();pointer->name="value";pointer->annotation="*int";
    pointer->initializer=std::make_shared<LiteralExpr>();
    function->body->statements.push_back(pointer);
    function->body->statements.push_back(expression(call("thread_spawn",{name("value")})));
    Program rejected;rejected.statements={unsafeRecord,function};
    Diagnostics rejectedDiagnostics;
    assert(!SendSyncChecker{}.check(rejected,rejectedDiagnostics,false));
    assert(rejectedDiagnostics.hasErrors());

    auto safeFunction=std::make_shared<FunctionStmt>();safeFunction->name="main";safeFunction->body=std::make_shared<BlockStmt>();
    auto value=std::make_shared<LetStmt>();value->name="count";value->annotation="u64";
    auto literal=std::make_shared<LiteralExpr>();literal->value=std::int64_t{1};value->initializer=literal;
    safeFunction->body->statements.push_back(value);
    safeFunction->body->statements.push_back(expression(call("thread_spawn",{name("count")})));
    Program accepted;accepted.statements={safeFunction};
    Diagnostics acceptedDiagnostics;
    assert(SendSyncChecker{}.check(accepted,acceptedDiagnostics,false));
    assert(!acceptedDiagnostics.hasErrors());
    std::cout << "Send/Sync thread-boundary checks passed\n";
}
