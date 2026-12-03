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

    // A task closure cannot silently retain a local binding. This is checked
    // independently of the structural Send/Sync test because capture escape
    // is an ownership proof, not a field-trait proof.
    auto captureFunction=std::make_shared<FunctionStmt>();
    captureFunction->name="capture";
    captureFunction->body=std::make_shared<BlockStmt>();
    auto captured=std::make_shared<LetStmt>();captured->name="local";captured->annotation="u64";
    auto capturedLiteral=std::make_shared<LiteralExpr>();capturedLiteral->value=std::int64_t{1};captured->initializer=capturedLiteral;
    captureFunction->body->statements.push_back(captured);
    auto lambda=std::make_shared<LambdaExpr>();lambda->parameter="item";lambda->body=name("local");
    captureFunction->body->statements.push_back(expression(call("thread_spawn",{lambda})));
    Program capturedProgram;capturedProgram.statements={captureFunction};
    Diagnostics captureDiagnostics;
    assert(!SendSyncChecker{}.check(capturedProgram,captureDiagnostics,false));
    assert(captureDiagnostics.hasErrors());

    auto listFunction=std::make_shared<FunctionStmt>();listFunction->name="list";listFunction->body=std::make_shared<BlockStmt>();
    auto list=std::make_shared<LetStmt>();list->name="items";list->annotation="list";
    list->initializer=std::make_shared<LiteralExpr>();listFunction->body->statements.push_back(list);
    listFunction->body->statements.push_back(expression(call("thread_spawn",{name("items")})));
    Program listProgram;listProgram.statements={listFunction};
    Diagnostics listDiagnostics;
    assert(SendSyncChecker{}.check(listProgram,listDiagnostics,false));
    assert(!listDiagnostics.hasErrors());
    std::cout << "Send/Sync thread-boundary checks passed\n";
}
