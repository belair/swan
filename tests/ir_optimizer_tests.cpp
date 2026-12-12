#include "argonc/ir/Optimizer.hpp"

#include <algorithm>
#include <cassert>
#include <string>
#include <utility>
#include <vector>

using namespace argonc::ir;

static Instruction makeConstant(ValueId result, const std::string& value) {
    Instruction instruction;
    instruction.opcode = Opcode::Constant;
    instruction.result = result;
    instruction.type = {TypeKind::Int, "i64"};
    instruction.text = value;
    return instruction;
}

static Instruction makeBoolConstant(ValueId result, const std::string& value) {
    Instruction instruction;
    instruction.opcode = Opcode::Constant;
    instruction.result = result;
    instruction.type = {TypeKind::Bool, "bool"};
    instruction.text = value;
    return instruction;
}

int main() {
    Module module;
    Function function;
    function.name = "optimizer_fixture";

    BasicBlock entry;
    entry.id = 1;
    entry.name = "entry";

    entry.instructions.push_back(makeConstant(1, "10"));
    entry.instructions.push_back(makeConstant(2, "0"));

    Instruction division;
    division.opcode = Opcode::Binary;
    division.result = 3;
    division.type = {TypeKind::Int, "i64"};
    division.operands = {1, 2};
    division.text = "/";
    entry.instructions.push_back(division);

    entry.instructions.push_back(makeConstant(4, "unused"));

    Instruction functionReference;
    functionReference.opcode = Opcode::FunctionReference;
    functionReference.result = 5;
    functionReference.type = {TypeKind::Pointer, "function"};
    functionReference.text = "unused_function";
    functionReference.symbol = 99;
    entry.instructions.push_back(functionReference);

    Terminator entryBranch;
    entryBranch.kind = Terminator::Kind::Branch;
    entryBranch.first = 2;
    entry.terminator = entryBranch;

    BasicBlock exit;
    exit.id = 2;
    exit.name = "exit";
    exit.terminator.kind = Terminator::Kind::Return;

    BasicBlock unreachable;
    unreachable.id = 3;
    unreachable.name = "unreachable";
    unreachable.instructions.push_back(makeConstant(6, "unreachable"));
    unreachable.terminator.kind = Terminator::Kind::Return;

    function.blocks.push_back(entry);
    function.blocks.push_back(exit);
    function.blocks.push_back(unreachable);
    module.functions.push_back(function);

    Optimizer optimizer;
    const OptimizationResult result =
        optimizer.optimize(module, OptimizationLevel::Basic);

    assert(result.ok());
    assert(result.statistics.functionsVisited == 1);
    assert(result.statistics.blocksRemoved == 1);
    assert(result.statistics.instructionsRemoved == 2);
    assert(module.functions.front().blocks.size() == 2);

    const BasicBlock& optimizedEntry = module.functions.front().blocks.front();
    assert(optimizedEntry.instructions.size() == 3);
    assert(optimizedEntry.instructions[0].opcode == Opcode::Constant);
    assert(optimizedEntry.instructions[1].opcode == Opcode::Constant);
    assert(optimizedEntry.instructions[2].opcode == Opcode::Binary);
    assert(optimizedEntry.instructions[2].text == "/");

    // Checked arithmetic folds constants but preserves division by zero
    // and signed overflow for the language's normal runtime semantics.
    Module arithmeticModule;
    Function arithmeticFunction;
    arithmeticFunction.name = "constant_arithmetic_fixture";
    BasicBlock arithmeticEntry;
    arithmeticEntry.id = 1;
    arithmeticEntry.name = "entry";
    arithmeticEntry.instructions.push_back(makeConstant(1, "6"));
    arithmeticEntry.instructions.push_back(makeConstant(2, "7"));
    Instruction multiply;
    multiply.opcode = Opcode::Binary;
    multiply.result = 3;
    multiply.type = {TypeKind::Int, "i64"};
    multiply.operands = {1, 2};
    multiply.text = "*";
    arithmeticEntry.instructions.push_back(multiply);
    Instruction add;
    add.opcode = Opcode::Binary;
    add.result = 4;
    add.type = {TypeKind::Int, "i64"};
    add.operands = {3, 1};
    add.text = "+";
    arithmeticEntry.instructions.push_back(add);
    arithmeticEntry.instructions.push_back(makeConstant(6, "0"));
    Instruction unsafeDivision;
    unsafeDivision.opcode = Opcode::Binary;
    unsafeDivision.result = 5;
    unsafeDivision.type = {TypeKind::Int, "i64"};
    unsafeDivision.operands = {1, 6};
    unsafeDivision.text = "/";
    arithmeticEntry.instructions.push_back(unsafeDivision);
    arithmeticEntry.terminator.kind = Terminator::Kind::Return;
    arithmeticEntry.terminator.value = 4;
    arithmeticFunction.blocks.push_back(arithmeticEntry);
    arithmeticModule.functions.push_back(arithmeticFunction);

    const OptimizationResult arithmeticResult =
        optimizer.optimize(arithmeticModule, OptimizationLevel::Basic);
    assert(arithmeticResult.ok());
    assert(arithmeticResult.statistics.passesExecuted == 7);
    assert(arithmeticResult.statistics.constantExpressionsFolded == 2);
    const auto& arithmeticInstructions =
        arithmeticModule.functions.front().blocks.front().instructions;
    assert(arithmeticInstructions[1].opcode == Opcode::Constant);
    assert(arithmeticInstructions[1].text == "48");
    assert(arithmeticInstructions[2].opcode == Opcode::Constant);
    assert(arithmeticInstructions[2].text == "0");
    assert(arithmeticInstructions[3].opcode == Opcode::Binary);

    // Resolved operator calls carry a symbol. Neither identity
    // simplification nor literal folding may replace their user-defined
    // semantics with built-in arithmetic/comparison semantics.
    Module overloadedOperatorModule;
    Function overloadedOperatorFunction;
    overloadedOperatorFunction.name = "overloaded_operator_fixture";
    overloadedOperatorFunction.parameters = {
        Parameter{1, InvalidSymbol, "value", {TypeKind::Int, "i64"}},
        Parameter{9, InvalidSymbol, "left_bool", {TypeKind::Bool, "bool"}},
        Parameter{10, InvalidSymbol, "right_bool", {TypeKind::Bool, "bool"}}
    };
    BasicBlock overloadedOperatorEntry;
    overloadedOperatorEntry.id = 1;
    overloadedOperatorEntry.name = "entry";
    overloadedOperatorEntry.instructions.push_back(makeConstant(2, "0"));
    overloadedOperatorEntry.instructions.push_back(makeConstant(3, "6"));
    overloadedOperatorEntry.instructions.push_back(makeConstant(4, "7"));
    Instruction overloadedIdentity;
    overloadedIdentity.opcode = Opcode::Binary;
    overloadedIdentity.result = 5;
    overloadedIdentity.type = {TypeKind::Int, "i64"};
    overloadedIdentity.operands = {1, 2};
    overloadedIdentity.text = "+";
    overloadedIdentity.symbol = 77;
    overloadedOperatorEntry.instructions.push_back(overloadedIdentity);
    Instruction overloadedMultiply = overloadedIdentity;
    overloadedMultiply.result = 6;
    overloadedMultiply.operands = {3, 4};
    overloadedMultiply.text = "*";
    overloadedOperatorEntry.instructions.push_back(overloadedMultiply);
    Instruction overloadedComparison = overloadedIdentity;
    overloadedComparison.result = 7;
    overloadedComparison.type = {TypeKind::Bool, "bool"};
    overloadedComparison.operands = {3, 4};
    overloadedComparison.text = "<";
    overloadedOperatorEntry.instructions.push_back(overloadedComparison);
    Instruction overloadedUnary;
    overloadedUnary.opcode = Opcode::Unary;
    overloadedUnary.result = 8;
    overloadedUnary.type = {TypeKind::Int, "i64"};
    overloadedUnary.operands = {3};
    overloadedUnary.text = "-";
    overloadedUnary.symbol = 77;
    overloadedOperatorEntry.instructions.push_back(overloadedUnary);
    Instruction overloadedBoolean = overloadedIdentity;
    overloadedBoolean.result = 11;
    overloadedBoolean.type = {TypeKind::Bool, "bool"};
    overloadedBoolean.operands = {9, 10};
    overloadedBoolean.text = "&&";
    overloadedOperatorEntry.instructions.push_back(overloadedBoolean);
    Instruction observeOverloadedResults;
    observeOverloadedResults.opcode = Opcode::Call;
    observeOverloadedResults.operands = {5, 6, 7, 8, 11};
    observeOverloadedResults.sideEffect = true;
    overloadedOperatorEntry.instructions.push_back(observeOverloadedResults);
    overloadedOperatorEntry.terminator.kind = Terminator::Kind::Return;
    overloadedOperatorFunction.blocks.push_back(overloadedOperatorEntry);
    overloadedOperatorModule.functions.push_back(overloadedOperatorFunction);

    const OptimizationResult overloadedOperatorResult =
        optimizer.optimize(overloadedOperatorModule, OptimizationLevel::Basic);
    assert(overloadedOperatorResult.ok());
    assert(overloadedOperatorResult.statistics.integerIdentitiesSimplified == 0);
    assert(overloadedOperatorResult.statistics.booleanIdentitiesSimplified == 0);
    assert(overloadedOperatorResult.statistics.constantExpressionsFolded == 0);
    const auto& overloadedInstructions =
        overloadedOperatorModule.functions.front().blocks.front().instructions;
    assert(std::any_of(overloadedInstructions.begin(), overloadedInstructions.end(),
        [](const Instruction& instruction) {
            return instruction.result == 5 && instruction.opcode == Opcode::Binary &&
                   instruction.symbol == 77;
        }));
    assert(std::any_of(overloadedInstructions.begin(), overloadedInstructions.end(),
        [](const Instruction& instruction) {
            return instruction.result == 6 && instruction.opcode == Opcode::Binary &&
                   instruction.symbol == 77;
        }));
    assert(std::any_of(overloadedInstructions.begin(), overloadedInstructions.end(),
        [](const Instruction& instruction) {
            return instruction.result == 7 && instruction.opcode == Opcode::Binary &&
                   instruction.symbol == 77;
        }));
    assert(std::any_of(overloadedInstructions.begin(), overloadedInstructions.end(),
        [](const Instruction& instruction) {
            return instruction.result == 8 && instruction.opcode == Opcode::Unary &&
                   instruction.symbol == 77;
        }));

    assert(std::any_of(overloadedInstructions.begin(), overloadedInstructions.end(),
        [](const Instruction& instruction) {
            return instruction.result == 11 && instruction.opcode == Opcode::Binary &&
                   instruction.text == "&&" && instruction.symbol == 77;
        }));

    // A constant integer comparison becomes a Bool constant, then an
    // unconditional branch; reachability removes the unselected successor.
    Module branchModule;
    Function branchFunction;
    branchFunction.name = "constant_branch_fixture";
    BasicBlock branchEntry;
    branchEntry.id = 1;
    branchEntry.name = "entry";
    branchEntry.instructions.push_back(makeConstant(1, "5"));
    branchEntry.instructions.push_back(makeConstant(2, "8"));
    Instruction trueCondition;
    trueCondition.opcode = Opcode::Binary;
    trueCondition.result = 3;
    trueCondition.type = {TypeKind::Bool, "bool"};
    trueCondition.operands = {1, 2};
    trueCondition.text = ">";
    branchEntry.instructions.push_back(trueCondition);
    branchEntry.terminator.kind = Terminator::Kind::ConditionalBranch;
    branchEntry.terminator.condition = 3;
    branchEntry.terminator.first = 2;
    branchEntry.terminator.second = 3;
    BasicBlock selected;
    selected.id = 2;
    selected.name = "true";
    selected.terminator.kind = Terminator::Kind::Return;
    BasicBlock rejectedBlock;
    rejectedBlock.id = 3;
    rejectedBlock.name = "false";
    rejectedBlock.terminator.kind = Terminator::Kind::Return;
    branchFunction.blocks = {branchEntry, selected, rejectedBlock};
    branchModule.functions.push_back(branchFunction);

    const OptimizationResult branchResult =
        optimizer.optimize(branchModule, OptimizationLevel::Basic);
    assert(branchResult.ok());
    assert(branchResult.statistics.constantExpressionsFolded == 1);
    assert(branchResult.statistics.constantBranchesFolded == 1);
    assert(branchResult.statistics.blocksRemoved == 1);
    assert(branchModule.functions.front().blocks.size() == 2);
    assert(branchModule.functions.front().blocks.front().terminator.kind ==
           Terminator::Kind::Branch);
    assert(branchModule.functions.front().blocks.front().terminator.first == 3);

    Module identityModule;
    Function identityFunction;
    identityFunction.name = "integer_identity_fixture";
    BasicBlock identityEntry;
    identityEntry.id = 1;
    identityEntry.name = "entry";
    identityFunction.parameters.push_back(
        Parameter{1, InvalidSymbol, "runtime_value", {TypeKind::Int, "i64"}}
    );
    identityEntry.instructions.push_back(makeConstant(2, "0"));
    Instruction addZero;
    addZero.opcode = Opcode::Binary;
    addZero.result = 3;
    addZero.type = {TypeKind::Int, "i64"};
    addZero.operands = {1, 2};
    addZero.text = "+";
    identityEntry.instructions.push_back(addZero);
    Instruction reflexiveIntegerComparison;
    reflexiveIntegerComparison.opcode = Opcode::Binary;
    reflexiveIntegerComparison.result = 4;
    reflexiveIntegerComparison.type = {TypeKind::Bool, "bool"};
    reflexiveIntegerComparison.operands = {1, 1};
    reflexiveIntegerComparison.text = "==";
    identityEntry.instructions.push_back(reflexiveIntegerComparison);
    const std::vector<std::pair<ValueId, std::string>> reflexiveOperators = {
        {5, "!="}, {6, "<"}, {7, "<="}, {8, ">"}, {9, ">="}
    };
    for (const auto& [result, operation] : reflexiveOperators) {
        Instruction comparison = reflexiveIntegerComparison;
        comparison.result = result;
        comparison.text = operation;
        identityEntry.instructions.push_back(comparison);
    }
    Instruction observeComparison;
    observeComparison.opcode = Opcode::Call;
    observeComparison.operands = {4, 5, 6, 7, 8, 9};
    observeComparison.sideEffect = true;
    identityEntry.instructions.push_back(observeComparison);
    identityEntry.terminator.kind = Terminator::Kind::Return;
    identityEntry.terminator.value = 3;
    identityFunction.blocks.push_back(identityEntry);
    identityModule.functions.push_back(identityFunction);

    const OptimizationResult identityResult =
        optimizer.optimize(identityModule, OptimizationLevel::Basic);
    assert(identityResult.ok());
    assert(identityResult.statistics.integerIdentitiesSimplified == 7);
    const auto& identityInstructions =
        identityModule.functions.front().blocks.front().instructions;
    assert(identityInstructions.size() == 7);
    const std::vector<std::string> expectedReflexiveResults = {
        "true", "false", "false", "true", "false", "true"
    };
    for (ValueId result = 4; result <= 9; ++result) {
        const auto folded = std::find_if(identityInstructions.begin(),
            identityInstructions.end(), [result](const Instruction& instruction) {
                return instruction.result == result;
            });
        assert(folded != identityInstructions.end());
        assert(folded->opcode == Opcode::Constant);
        assert(folded->type.kind == TypeKind::Bool);
        assert(folded->text == expectedReflexiveResults[result - 4]);
    }
    assert(identityInstructions.back().opcode == Opcode::Call);
    assert(identityInstructions.back().operands ==
           (std::vector<ValueId>{4, 5, 6, 7, 8, 9}));
    assert(identityModule.functions.front().blocks.front().terminator.value == 1);

    // Boolean identities preserve the already-evaluated SSA operands,
    // replace identity operations with their surviving operand, and fold
    // absorbing/equality cases to typed Boolean constants.
    Module booleanIdentityModule;
    Function booleanIdentityFunction;
    booleanIdentityFunction.name = "boolean_identity_fixture";
    booleanIdentityFunction.parameters = {
        Parameter{1, InvalidSymbol, "left", {TypeKind::Bool, "bool"}},
        Parameter{2, InvalidSymbol, "right", {TypeKind::Bool, "bool"}}
    };
    BasicBlock booleanIdentityEntry;
    booleanIdentityEntry.id = 1;
    booleanIdentityEntry.name = "entry";
    booleanIdentityEntry.instructions.push_back(makeBoolConstant(3, "true"));
    booleanIdentityEntry.instructions.push_back(makeBoolConstant(4, "false"));
    auto booleanBinary = [](ValueId result, ValueId left, ValueId right,
                            const std::string& operation) {
        Instruction instruction;
        instruction.opcode = Opcode::Binary;
        instruction.result = result;
        instruction.type = {TypeKind::Bool, "bool"};
        instruction.operands = {left, right};
        instruction.text = operation;
        return instruction;
    };
    booleanIdentityEntry.instructions.push_back(booleanBinary(5, 1, 3, "&&"));
    booleanIdentityEntry.instructions.push_back(booleanBinary(6, 2, 4, "||"));
    booleanIdentityEntry.instructions.push_back(booleanBinary(7, 1, 1, "=="));
    booleanIdentityEntry.instructions.push_back(booleanBinary(8, 7, 3, "&&"));
    booleanIdentityEntry.instructions.push_back(booleanBinary(9, 1, 4, "&&"));
    booleanIdentityEntry.instructions.push_back(booleanBinary(10, 9, 2, "||"));
    booleanIdentityEntry.terminator.kind = Terminator::Kind::Return;
    booleanIdentityEntry.terminator.value = 10;
    booleanIdentityFunction.blocks.push_back(booleanIdentityEntry);
    booleanIdentityModule.functions.push_back(booleanIdentityFunction);

    const OptimizationResult booleanIdentityResult =
        optimizer.optimize(booleanIdentityModule, OptimizationLevel::Basic);
    assert(booleanIdentityResult.ok());
    assert(booleanIdentityResult.statistics.booleanIdentitiesSimplified == 6);
    assert(booleanIdentityResult.statistics.passesExecuted == 7);
    const auto& booleanIdentityOptimized =
        booleanIdentityModule.functions.front().blocks.front();
    assert(booleanIdentityOptimized.instructions.empty());
    assert(booleanIdentityOptimized.terminator.value == 2);

    // Floating-point self-equality is not a Boolean identity because
    // NaN compares unequal to itself; the optimizer must preserve it.
    Module floatingSelfComparisonModule;
    Function floatingSelfComparisonFunction;
    floatingSelfComparisonFunction.name = "floating_self_comparison";
    floatingSelfComparisonFunction.parameters.push_back(
        Parameter{1, InvalidSymbol, "value", {TypeKind::Float, "f64"}}
    );
    BasicBlock floatingSelfComparisonEntry;
    floatingSelfComparisonEntry.id = 1;
    floatingSelfComparisonEntry.name = "entry";
    Instruction floatingSelfComparison;
    floatingSelfComparison.opcode = Opcode::Binary;
    floatingSelfComparison.result = 2;
    floatingSelfComparison.type = {TypeKind::Bool, "bool"};
    floatingSelfComparison.operands = {1, 1};
    floatingSelfComparison.text = "==";
    floatingSelfComparisonEntry.instructions.push_back(floatingSelfComparison);
    floatingSelfComparisonEntry.terminator.kind = Terminator::Kind::Return;
    floatingSelfComparisonEntry.terminator.value = 2;
    floatingSelfComparisonFunction.blocks.push_back(floatingSelfComparisonEntry);
    floatingSelfComparisonModule.functions.push_back(floatingSelfComparisonFunction);
    const OptimizationResult floatingSelfComparisonResult =
        optimizer.optimize(floatingSelfComparisonModule, OptimizationLevel::Basic);
    assert(floatingSelfComparisonResult.ok());
    assert(floatingSelfComparisonResult.statistics.booleanIdentitiesSimplified == 0);
    assert(floatingSelfComparisonModule.functions.front().blocks.front()
               .instructions.front().opcode == Opcode::Binary);

    // Exact SSA expressions are shared within a block. Uses in successor
    // blocks must be rewritten even though CSE itself does not cross blocks.
    Module cseModule;
    Function cseFunction;
    cseFunction.name = "common_subexpression_fixture";
    cseFunction.parameters.push_back(
        Parameter{1, InvalidSymbol, "value", {TypeKind::Int, "i64"}}
    );
    BasicBlock cseEntry;
    cseEntry.id = 1;
    cseEntry.name = "entry";
    cseEntry.instructions.push_back(makeConstant(2, "5"));
    cseEntry.instructions.push_back(makeConstant(3, "5"));
    Instruction firstAdd;
    firstAdd.opcode = Opcode::Binary;
    firstAdd.result = 4;
    firstAdd.type = {TypeKind::Int, "i64"};
    firstAdd.operands = {1, 2};
    firstAdd.text = "+";
    cseEntry.instructions.push_back(firstAdd);
    Instruction repeatedAdd = firstAdd;
    repeatedAdd.result = 5;
    repeatedAdd.operands = {1, 3};
    cseEntry.instructions.push_back(repeatedAdd);
    cseEntry.terminator.kind = Terminator::Kind::Branch;
    cseEntry.terminator.first = 2;
    BasicBlock cseExit;
    cseExit.id = 2;
    cseExit.name = "exit";
    cseExit.terminator.kind = Terminator::Kind::Return;
    cseExit.terminator.value = 5;
    cseFunction.blocks = {cseEntry, cseExit};
    cseModule.functions.push_back(cseFunction);

    const OptimizationResult cseResult =
        optimizer.optimize(cseModule, OptimizationLevel::Basic);
    assert(cseResult.ok());
    assert(cseResult.statistics.commonExpressionsEliminated == 2);
    assert(cseResult.statistics.instructionsRemoved == 2);
    assert(cseModule.functions.front().blocks[0].instructions.size() == 2);
    assert(cseModule.functions.front().blocks[1].terminator.value == 4);

    // Aggressive optimization merges only linear blocks with one
    // predecessor, preserving instruction order and the return value.
    Module mergeModule;
    Function mergeFunction;
    mergeFunction.name = "linear_block_merge_fixture";
    mergeFunction.returnType = {TypeKind::Int, "i64"};
    BasicBlock mergeEntry;
    mergeEntry.id = 1;
    mergeEntry.name = "entry";
    mergeFunction.parameters.push_back(
        Parameter{1, InvalidSymbol, "value", {TypeKind::Int, "i64"}}
    );
    mergeEntry.terminator.kind = Terminator::Kind::Branch;
    mergeEntry.terminator.first = 2;
    BasicBlock mergeMiddle;
    mergeMiddle.id = 2;
    Instruction unaryPlus;
    unaryPlus.opcode = Opcode::Unary;
    unaryPlus.result = 2;
    unaryPlus.type = {TypeKind::Int, "i64"};
    unaryPlus.operands = {1};
    unaryPlus.text = "+";
    mergeMiddle.instructions.push_back(unaryPlus);
    mergeMiddle.terminator.kind = Terminator::Kind::Branch;
    mergeMiddle.terminator.first = 3;
    BasicBlock mergeExit;
    mergeExit.id = 3;
    mergeExit.terminator.kind = Terminator::Kind::Return;
    mergeExit.terminator.value = 2;
    mergeFunction.blocks = {mergeEntry, mergeMiddle, mergeExit};
    mergeModule.functions.push_back(mergeFunction);

    const OptimizationResult mergeResult =
        optimizer.optimize(mergeModule, OptimizationLevel::Aggressive);
    assert(mergeResult.ok());
    assert(mergeResult.statistics.blocksMerged == 2);
    assert(mergeModule.functions.front().blocks.size() == 1);
    assert(mergeModule.functions.front().blocks.front().instructions.size() == 1);
    assert(mergeModule.functions.front().blocks.front().terminator.kind ==
           Terminator::Kind::Return);
    assert(mergeModule.functions.front().blocks.front().terminator.value == 2);

    Module overflowModule;
    Function overflowFunction;
    overflowFunction.name = "constant_overflow_fixture";
    BasicBlock overflowEntry;
    overflowEntry.id = 1;
    overflowEntry.name = "entry";
    overflowEntry.instructions.push_back(
        makeConstant(1, "9223372036854775807")
    );
    overflowEntry.instructions.push_back(makeConstant(2, "1"));
    Instruction overflowingAdd;
    overflowingAdd.opcode = Opcode::Binary;
    overflowingAdd.result = 3;
    overflowingAdd.type = {TypeKind::Int, "i64"};
    overflowingAdd.operands = {1, 2};
    overflowingAdd.text = "+";
    overflowEntry.instructions.push_back(overflowingAdd);
    overflowEntry.terminator.kind = Terminator::Kind::Return;
    overflowEntry.terminator.value = 3;
    overflowFunction.blocks.push_back(overflowEntry);
    overflowModule.functions.push_back(overflowFunction);

    const OptimizationResult overflowResult =
        optimizer.optimize(overflowModule, OptimizationLevel::Basic);
    assert(overflowResult.ok());
    assert(overflowResult.statistics.constantExpressionsFolded == 0);
    assert(overflowModule.functions.front().blocks.front().instructions.back().opcode ==
           Opcode::Binary);

    Module malformedModule;
    Function malformedFunction;
    malformedFunction.name = "malformed";
    BasicBlock malformedEntry;
    malformedEntry.id = 1;
    malformedEntry.name = "entry";
    malformedEntry.terminator.kind = Terminator::Kind::Branch;
    malformedEntry.terminator.first = 999;
    malformedFunction.blocks.push_back(malformedEntry);
    malformedModule.functions.push_back(malformedFunction);

    const OptimizationResult rejected =
        optimizer.optimize(malformedModule, OptimizationLevel::Basic);

    assert(!rejected.ok());
    assert(malformedModule.functions.front().blocks.size() == 1);

    // Sparse externally-authored IDs must take the guarded fallback
    // rather than allocating a dense table indexed by the largest ID.
    Module sparseModule;
    Function sparseFunction;
    sparseFunction.name = "sparse_id_fixture";

    BasicBlock sparseEntry;
    sparseEntry.id = 1;
    sparseEntry.name = "entry";
    sparseEntry.instructions.push_back(
        makeConstant(1000000, "unused_sparse_value")
    );
    sparseEntry.terminator.kind = Terminator::Kind::Return;
    sparseFunction.blocks.push_back(sparseEntry);
    sparseModule.functions.push_back(sparseFunction);

    const OptimizationResult sparseResult =
        optimizer.optimize(sparseModule, OptimizationLevel::Basic);

    assert(sparseResult.ok());
    assert(sparseResult.statistics.instructionsRemoved == 1);
    assert(sparseModule.functions.front().blocks.front().instructions.empty());

    return 0;
}
