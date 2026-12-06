#include "basicc/mir/MIR.hpp"

#include <cassert>

int main() {
    using namespace basicc;

    ir::Module source;
    source.name = "mir.test";

    ir::Function function;
    function.name = "arithmetic";
    function.returnType = {ir::TypeKind::Int, "Int"};
    function.parameters.push_back({1, ir::InvalidSymbol, "input",
                                   {ir::TypeKind::Int, "Int"}});

    ir::BasicBlock entry;
    entry.id = 1;
    entry.name = "entry";
    entry.terminator.kind = ir::Terminator::Kind::Branch;
    entry.terminator.first = 3;

    ir::BasicBlock exit;
    exit.id = 2;
    exit.name = "exit";
    ir::Instruction multiply;
    multiply.opcode = ir::Opcode::Binary;
    multiply.result = 4;
    multiply.type = {ir::TypeKind::Int, "Int"};
    multiply.operands = {3, 2};
    multiply.text = "*";
    exit.instructions.push_back(multiply);
    exit.terminator.kind = ir::Terminator::Kind::Return;
    exit.terminator.value = 4;

    ir::BasicBlock definition;
    definition.id = 3;
    definition.name = "definition";
    ir::Instruction constant;
    constant.opcode = ir::Opcode::Constant;
    constant.result = 2;
    constant.type = {ir::TypeKind::Int, "Int"};
    constant.text = "3";
    definition.instructions.push_back(constant);

    ir::Instruction add;
    add.opcode = ir::Opcode::Binary;
    add.result = 3;
    add.type = {ir::TypeKind::Int, "Int"};
    add.operands = {1, 2};
    add.text = "+";
    definition.instructions.push_back(add);
    definition.terminator.kind = ir::Terminator::Kind::Branch;
    definition.terminator.first = 2;

    ir::BasicBlock unreachable;
    unreachable.id = 4;
    unreachable.name = "unreachable";
    unreachable.terminator.kind = ir::Terminator::Kind::Unreachable;

    function.blocks = {entry, exit, definition, unreachable};
    source.functions.push_back(function);

    auto built = mir::Construction::run(source);
    assert(built.ok());
    assert(built.module.functions.size() == 1);
    auto& lowered = built.module.functions.front();
    assert(lowered.locals.size() == 4);
    assert(lowered.blocks.size() == 4);
    assert(mir::Verifier::verify(built.module).empty());

    auto flow = mir::DataflowAnalysis::run(lowered);
    assert(flow.ok());
    assert(flow.reachableBlocks.size() == 3);
    assert(!flow.liveIn.empty());
    assert(!flow.liveOut.empty());

    auto optimized = mir::Optimizer::run(built.module);
    assert(optimized.ok());
    assert(optimized.statistics.blocksRemoved == 1);
    assert(built.module.functions.front().blocks.size() == 3);
    assert(built.module.functions.front().blocks[0].statements.empty());
    assert(built.module.functions.front().blocks[1].statements.size() == 1);
    assert(built.module.functions.front().blocks[2].statements.size() == 2);

    auto malformed = built.module;
    malformed.functions.front().blocks.front().terminator.target = 999;
    malformed.functions.front().blocks.front().terminator.kind = mir::TerminatorKind::Goto;
    assert(!mir::Verifier::verify(malformed).empty());
}
