#include "basicc/llvm/LLVMIR.hpp"
#include "basicc/pipeline/Stages.hpp"
#include <cassert>

int main() {
    using namespace basicc;
    ir::Module source;
    source.name = "llvm.ir.test";

    ir::Function main;
    main.name = "main";
    main.returnType = {ir::TypeKind::Int, "i64"};
    main.parameters.push_back({1, ir::InvalidSymbol, "input", {ir::TypeKind::Int, "i64"}});

    ir::BasicBlock entry;
    entry.id = 1;
    entry.name = "entry";

    ir::Instruction two;
    two.opcode = ir::Opcode::Constant;
    two.result = 2;
    two.type = {ir::TypeKind::Int, "i64"};
    two.text = "2";
    entry.instructions.push_back(two);

    ir::Instruction sum;
    sum.opcode = ir::Opcode::Binary;
    sum.result = 3;
    sum.type = {ir::TypeKind::Int, "i64"};
    sum.operands = {1, 2};
    sum.text = "+";
    entry.instructions.push_back(sum);

    entry.terminator.kind = ir::Terminator::Kind::Return;
    entry.terminator.value = 3;
    main.blocks.push_back(entry);
    source.functions.push_back(main);

    ir::Function helper;
    helper.symbol = 42;
    helper.name = "helper";
    helper.returnType = {ir::TypeKind::Int, "i64"};
    ir::BasicBlock helperEntry;
    helperEntry.id = 2;
    helperEntry.name = "entry";
    ir::Instruction seven;
    seven.opcode = ir::Opcode::Constant;
    seven.result = 4;
    seven.type = {ir::TypeKind::Int, "i64"};
    seven.text = "7";
    helperEntry.instructions.push_back(seven);

    semantic::SymbolInfo local;
    local.id = 77;
    local.kind = semantic::SymbolKind::Variable;
    local.name = "local";
    local.declaredType = "Int";
    source.symbols.push_back(local);

    ir::Instruction allocation;
    allocation.opcode = ir::Opcode::Allocate;
    allocation.result = 5;
    allocation.type = {ir::TypeKind::Pointer, "ptr"};
    allocation.text = "local";
    allocation.symbol = 77;
    helperEntry.instructions.push_back(allocation);

    ir::Instruction store;
    store.opcode = ir::Opcode::Store;
    store.operands = {5, 4};
    helperEntry.instructions.push_back(store);

    ir::Instruction load;
    load.opcode = ir::Opcode::Load;
    load.result = 6;
    load.type = {ir::TypeKind::Int, "i64"};
    load.operands = {5};
    load.symbol = 77;
    helperEntry.instructions.push_back(load);

    helperEntry.terminator.kind = ir::Terminator::Kind::Return;
    helperEntry.terminator.value = 6;
    helper.blocks.push_back(helperEntry);
    source.functions.push_back(helper);
    source.exports.push_back("helper");

    auto generated = llvm_backend::IRGenerator{}.generate(source);
    assert(generated.ok());
    assert(generated.module);
    assert(generated.module->getFunction("main"));
    assert(generated.module->getFunction("main")->getEntryBlock().getTerminator());
    assert(generated.module->getFunction("helper"));
    assert(generated.module->getFunction("helper")->hasExternalLinkage());

    llvm_backend::LLVMModuleResult staged;
    const auto generationStage = llvm_backend::Generator::run(source, staged);
    assert(generationStage.ready());
    assert(llvm_backend::Verifier::run(staged).ready());

    ir::Module invalidAsync = source;
    invalidAsync.functions.front().isAsync = true;
    const auto rejectedAsync = llvm_backend::IRGenerator{}.generate(invalidAsync);
    assert(!rejectedAsync.ok());
    assert(!rejectedAsync.diagnostics.empty());

    ir::Module invalidOperator = source;
    invalidOperator.functions.front().blocks.front().instructions.back().text = "+";
    invalidOperator.functions.front().blocks.front().instructions.back().operands = {1, 1};
    invalidOperator.functions.front().blocks.front().instructions.back().type = {ir::TypeKind::Bool, "bool"};
    const auto rejectedType = llvm_backend::IRGenerator{}.generate(invalidOperator);
    assert(!rejectedType.ok());

    ir::Module invalidLogicalOperands = source;
    invalidLogicalOperands.functions.front().blocks.front().instructions.back().text = "&&";
    invalidLogicalOperands.functions.front().blocks.front().instructions.back().type =
        {ir::TypeKind::Bool, "bool"};
    const auto rejectedIntegerLogical = llvm_backend::IRGenerator{}.generate(invalidLogicalOperands);
    assert(!rejectedIntegerLogical.ok());

    ir::Module invalidBooleanArithmetic = source;
    auto& booleanConstant = invalidBooleanArithmetic.functions.front().blocks.front().instructions.front();
    booleanConstant.type = {ir::TypeKind::Bool, "bool"};
    booleanConstant.text = "true";
    auto& booleanSum = invalidBooleanArithmetic.functions.front().blocks.front().instructions.back();
    booleanSum.operands = {2, 2};
    booleanSum.type = {ir::TypeKind::Bool, "bool"};
    const auto rejectedBooleanArithmetic = llvm_backend::IRGenerator{}.generate(invalidBooleanArithmetic);
    assert(!rejectedBooleanArithmetic.ok());

    ir::Module invalidIntegerNot = source;
    auto& integerNot = invalidIntegerNot.functions.front().blocks.front().instructions.back();
    integerNot.opcode = ir::Opcode::Unary;
    integerNot.text = "!";
    integerNot.operands = {1};
    integerNot.type = {ir::TypeKind::Int, "i64"};
    const auto rejectedIntegerNot = llvm_backend::IRGenerator{}.generate(invalidIntegerNot);
    assert(!rejectedIntegerNot.ok());

    ir::Module duplicateFunction = source;
    duplicateFunction.functions.push_back(duplicateFunction.functions.back());
    const auto rejectedDuplicate = llvm_backend::IRGenerator{}.generate(duplicateFunction);
    assert(!rejectedDuplicate.ok());
    return 0;
}
