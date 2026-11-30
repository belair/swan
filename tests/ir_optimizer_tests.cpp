#include "basicc/ir/Optimizer.hpp"

#include <cassert>
#include <string>

using namespace basicc::ir;

static Instruction makeConstant(ValueId result, const std::string& value) {
    Instruction instruction;
    instruction.opcode = Opcode::Constant;
    instruction.result = result;
    instruction.type = {TypeKind::Int, "i64"};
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
