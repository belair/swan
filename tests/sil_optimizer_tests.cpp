#include "argonc/sil/SIL.hpp"
#include "argonc/ir/IR.hpp"
#include <cassert>
#include <algorithm>
#include <utility>
#include <vector>

using namespace argonc::sil;

static Type i64() { return {TypeKind::Int, "i64"}; }
static Type boolean() { return {TypeKind::Bool, "bool"}; }

static void arithmeticAndAdapters() {
    Function f; f.name = "fold"; BasicBlock b; b.id = 1; b.name = "entry";
    Instruction a; a.opcode = Opcode::Constant; a.result = 1; a.type = i64(); a.literal = "20";
    Instruction c; c.opcode = Opcode::Constant; c.result = 2; c.type = i64(); c.literal = "22";
    Instruction add; add.opcode = Opcode::Binary; add.result = 3; add.type = i64();
    add.operation = "+"; add.operands = {1, 2};
    b.instructions = {a, c, add}; b.terminator.kind = Terminator::Kind::Return;
    b.terminator.value = 3; f.blocks = {b}; f.nextValue = 4;
    Module m; m.functions.push_back(f);

    assert(Verifier::verify(m).ok());
    assert(Verifier::runStage(m).ready());
    auto demand = DemandAnalysis::run(m.functions[0]);
    assert(DemandAnalysis::runStage(m.functions[0]).ready());
    assert(demand.reachableBlocks.size() == 1 && demand.demandedValues.size() == 3);

    auto optimized = Optimizer::run(m);
    assert(optimized.ok() && optimized.statistics.constantsFolded == 1);
    assert(Optimizer::runStage(m).ready());
    const auto& instructions = m.functions[0].blocks[0].instructions;
    assert(instructions.size() == 1);
    assert(instructions[0].opcode == Opcode::Constant && instructions[0].literal == "42");
    assert(m.functions[0].blocks[0].terminator.value == 3);
}


static void narrowIntegerOverflowIsNotFolded() {
    Module module;
    Function function;
    function.name = "i32_overflow";
    function.returnType = {TypeKind::Int, "i32"};
    BasicBlock block;
    block.id = 1;
    Instruction maximum;
    maximum.opcode = Opcode::Constant;
    maximum.result = 1;
    maximum.type = {TypeKind::Int, "i32"};
    maximum.literal = "2147483647";
    Instruction one = maximum;
    one.result = 2;
    one.literal = "1";
    Instruction add;
    add.opcode = Opcode::Binary;
    add.result = 3;
    add.type = {TypeKind::Int, "i32"};
    add.operation = "+";
    add.operands = {1, 2};
    block.instructions = {maximum, one, add};
    block.terminator.kind = Terminator::Kind::Return;
    block.terminator.value = 3;
    function.blocks = {block};
    module.functions = {function};

    const auto result = Optimizer::run(module);
    assert(result.ok());
    assert(result.statistics.constantsFolded == 0);
    assert(module.functions[0].blocks[0].instructions.size() == 3);
    assert(module.functions[0].blocks[0].instructions.back().opcode == Opcode::Binary);

    Module unary;
    Function unaryFunction;
    unaryFunction.name = "i32_negation_overflow";
    unaryFunction.returnType = {TypeKind::Int, "i32"};
    BasicBlock unaryBlock;
    unaryBlock.id = 1;
    Instruction minimum;
    minimum.opcode = Opcode::Constant;
    minimum.result = 1;
    minimum.type = {TypeKind::Int, "i32"};
    minimum.literal = "-2147483648";
    Instruction negate;
    negate.opcode = Opcode::Unary;
    negate.result = 2;
    negate.type = {TypeKind::Int, "i32"};
    negate.operation = "-";
    negate.operands = {1};
    unaryBlock.instructions = {minimum, negate};
    unaryBlock.terminator.kind = Terminator::Kind::Return;
    unaryBlock.terminator.value = 2;
    unaryFunction.blocks = {unaryBlock};
    unary.functions = {unaryFunction};
    const auto unaryResult = Optimizer::run(unary);
    assert(unaryResult.ok());
    assert(unaryResult.statistics.constantsFolded == 0);
    assert(unary.functions[0].blocks[0].instructions.back().opcode == Opcode::Unary);

    Module unsignedModule;
    Function unsignedFunction;
    unsignedFunction.name = "u64_unsigned_arithmetic";
    unsignedFunction.returnType = {TypeKind::Int, "u64"};
    BasicBlock unsignedBlock;
    unsignedBlock.id = 1;
    Instruction unsignedOne;
    unsignedOne.opcode = Opcode::Constant;
    unsignedOne.result = 1;
    unsignedOne.type = {TypeKind::Int, "u64"};
    unsignedOne.literal = "1";
    Instruction unsignedTwo = unsignedOne;
    unsignedTwo.result = 2;
    unsignedTwo.literal = "2";
    Instruction unsignedAdd;
    unsignedAdd.opcode = Opcode::Binary;
    unsignedAdd.result = 3;
    unsignedAdd.type = {TypeKind::Int, "u64"};
    unsignedAdd.operation = "+";
    unsignedAdd.operands = {1, 2};
    unsignedBlock.instructions = {unsignedOne, unsignedTwo, unsignedAdd};
    unsignedBlock.terminator.kind = Terminator::Kind::Return;
    unsignedBlock.terminator.value = 3;
    unsignedFunction.blocks = {unsignedBlock};
    unsignedModule.functions = {unsignedFunction};
    const auto unsignedResult = Optimizer::run(unsignedModule);
    assert(unsignedResult.ok());
    assert(unsignedResult.statistics.constantsFolded == 0);
    assert(unsignedModule.functions[0].blocks[0].instructions.back().opcode == Opcode::Binary);
}


static void overloadedConstantOperatorsArePreserved() {
    Module module;
    Function function;
    function.name = "overloaded_constant_operator";
    function.returnType = i64();
    BasicBlock block;
    block.id = 1;
    Instruction lhs;
    lhs.opcode = Opcode::Constant;
    lhs.result = 1;
    lhs.type = i64();
    lhs.literal = "20";
    Instruction rhs = lhs;
    rhs.result = 2;
    rhs.literal = "22";
    Instruction addition;
    addition.opcode = Opcode::Binary;
    addition.result = 3;
    addition.type = i64();
    addition.operation = "+";
    addition.operands = {1, 2};
    addition.symbol = 77;
    block.instructions = {lhs, rhs, addition};
    block.terminator.kind = Terminator::Kind::Return;
    block.terminator.value = 3;
    function.blocks = {block};
    module.functions = {function};

    const auto result = Optimizer::run(module);
    assert(result.ok());
    assert(result.statistics.constantsFolded == 0);
    assert(result.statistics.integerIdentitiesSimplified == 0);
    assert(module.functions[0].blocks[0].instructions.size() == 3);
    assert(module.functions[0].blocks[0].instructions.back().opcode == Opcode::Binary);
    assert(module.functions[0].blocks[0].instructions.back().symbol == 77);
}

static void booleanConstantsAreFolded() {
    Module module;
    Function function;
    function.name = "boolean_constant_fold";
    function.returnType = boolean();
    BasicBlock block;
    block.id = 1;
    Instruction lhs;
    lhs.opcode = Opcode::Constant;
    lhs.result = 1;
    lhs.type = boolean();
    lhs.literal = "true";
    Instruction rhs = lhs;
    rhs.result = 2;
    rhs.literal = "false";
    Instruction conjunction;
    conjunction.opcode = Opcode::Binary;
    conjunction.result = 3;
    conjunction.type = boolean();
    conjunction.operation = "&&";
    conjunction.operands = {1, 2};
    block.instructions = {lhs, rhs, conjunction};
    block.terminator.kind = Terminator::Kind::Return;
    block.terminator.value = 3;
    function.blocks = {block};
    module.functions = {function};

    const auto result = Optimizer::run(module);
    assert(result.ok());
    assert(result.statistics.constantsFolded == 1);
    const auto& instructions = module.functions[0].blocks[0].instructions;
    assert(instructions.size() == 1);
    assert(instructions[0].opcode == Opcode::Constant);
    assert(instructions[0].literal == "false");
}


static void overloadedOperatorsRemainEffectful() {
    argonc::ir::Module source;
    argonc::ir::Function function;
    function.name = "overloaded_operator_effects";
    function.returnType = {argonc::ir::TypeKind::Int, "i64"};
    for (std::uint32_t value = 1; value <= 2; ++value) {
        argonc::ir::Parameter parameter;
        parameter.value = value;
        parameter.name = "p" + std::to_string(value);
        parameter.type = {argonc::ir::TypeKind::Int, "i64"};
        function.parameters.push_back(parameter);
    }
    argonc::ir::BasicBlock block;
    block.id = 1;
    for (std::uint32_t result = 3; result <= 4; ++result) {
        argonc::ir::Instruction operation;
        operation.opcode = argonc::ir::Opcode::Binary;
        operation.result = result;
        operation.type = {argonc::ir::TypeKind::Int, "i64"};
        operation.text = "+";
        operation.operands = {1, 2};
        operation.symbol = 77;
        block.instructions.push_back(operation);
    }
    block.terminator.kind = argonc::ir::Terminator::Kind::Return;
    block.terminator.value = 4;
    function.blocks.push_back(block);
    source.functions.push_back(function);

    Module generated;
    const auto generation = Generator::run(source, generated);
    assert(generation.ready());
    auto& instructions = generated.functions[0].blocks[0].instructions;
    assert(instructions.size() == 4);
    assert(instructions[2].opcode == Opcode::Binary && instructions[2].sideEffect);
    assert(instructions[3].opcode == Opcode::Binary && instructions[3].sideEffect);

    const auto optimized = Optimizer::run(generated);
    assert(optimized.ok());
    assert(optimized.statistics.commonExpressionsEliminated == 0);
    assert(optimized.statistics.instructionsRemoved == 0);
    assert(generated.functions[0].blocks[0].instructions.size() == 4);
}


static void effectfulIdentityOperationsArePreserved() {
    Module module;
    Function function;
    function.name = "effectful_identity";
    function.returnType = i64();
    BasicBlock block;
    block.id = 1;
    Instruction parameter;
    parameter.opcode = Opcode::Parameter;
    parameter.result = 1;
    parameter.type = i64();
    Instruction zero;
    zero.opcode = Opcode::Constant;
    zero.result = 2;
    zero.type = i64();
    zero.literal = "0";
    Instruction add;
    add.opcode = Opcode::Binary;
    add.result = 3;
    add.type = i64();
    add.operation = "+";
    add.operands = {1, 2};
    add.sideEffect = true;
    block.instructions = {parameter, zero, add};
    block.terminator.kind = Terminator::Kind::Return;
    block.terminator.value = 3;
    function.blocks = {block};
    module.functions = {function};

    const auto result = Optimizer::run(module);
    assert(result.ok());
    assert(result.statistics.integerIdentitiesSimplified == 0);
    assert(module.functions[0].blocks[0].instructions.size() == 3);
    assert(module.functions[0].blocks[0].instructions.back().opcode == Opcode::Binary);
    assert(module.functions[0].blocks[0].instructions.back().sideEffect);

    Module constantModule;
    Function constantFunction;
    constantFunction.name = "effectful_constant_fold";
    constantFunction.returnType = i64();
    BasicBlock constantBlock;
    constantBlock.id = 1;
    Instruction left;
    left.opcode = Opcode::Constant;
    left.result = 1;
    left.type = i64();
    left.literal = "2";
    Instruction right = left;
    right.result = 2;
    right.literal = "3";
    Instruction effectfulAdd;
    effectfulAdd.opcode = Opcode::Binary;
    effectfulAdd.result = 3;
    effectfulAdd.type = i64();
    effectfulAdd.operation = "+";
    effectfulAdd.operands = {1, 2};
    effectfulAdd.sideEffect = true;
    constantBlock.instructions = {left, right, effectfulAdd};
    constantBlock.terminator.kind = Terminator::Kind::Return;
    constantBlock.terminator.value = 3;
    constantFunction.blocks = {constantBlock};
    constantModule.functions = {constantFunction};
    const auto constantResult = Optimizer::run(constantModule);
    assert(constantResult.ok());
    assert(constantResult.statistics.constantsFolded == 0);
    assert(constantModule.functions[0].blocks[0].instructions.back().opcode == Opcode::Binary);
}


static void integerSignednessIsVerified() {
    Module module;
    Function function;
    function.name = "signedness_phi";
    function.returnType = {TypeKind::Int, "i64"};
    BasicBlock entry;
    entry.id = 1;
    Instruction condition;
    condition.opcode = Opcode::Parameter;
    condition.result = 1;
    condition.type = boolean();
    Instruction signedValue;
    signedValue.opcode = Opcode::Parameter;
    signedValue.result = 2;
    signedValue.type = {TypeKind::Int, "i64"};
    Instruction unsignedValue;
    unsignedValue.opcode = Opcode::Constant;
    unsignedValue.result = 3;
    unsignedValue.type = {TypeKind::Int, "u64"};
    unsignedValue.literal = "7";
    entry.instructions = {condition, signedValue, unsignedValue};
    entry.terminator.kind = Terminator::Kind::Conditional;
    entry.terminator.condition = 1;
    entry.terminator.first = 2;
    entry.terminator.second = 3;

    BasicBlock left;
    left.id = 2;
    left.terminator.kind = Terminator::Kind::Branch;
    left.terminator.first = 4;
    BasicBlock right = left;
    right.id = 3;
    BasicBlock join;
    join.id = 4;
    Instruction phi;
    phi.opcode = Opcode::Phi;
    phi.result = 4;
    phi.type = {TypeKind::Int, "i64"};
    phi.operands = {2, 3};
    phi.incomingBlocks = {2, 3};
    join.instructions = {phi};
    join.terminator.kind = Terminator::Kind::Return;
    join.terminator.value = 4;
    function.blocks = {entry, left, right, join};
    module.functions = {function};

    const auto verification = Verifier::verify(module);
    assert(!verification.ok());
    bool mismatchReported = false;
    for (const auto& diagnostic : verification.diagnostics)
        mismatchReported = mismatchReported ||
            diagnostic.message.find("phi incoming value type") != std::string::npos;
    assert(mismatchReported);
}

static void sideEffectsAndTraps() {
    Module dead; Function df; df.name = "dead"; BasicBlock db; db.id = 1;
    Instruction value; value.opcode = Opcode::Constant; value.result = 1; value.type = i64(); value.literal = "9";
    Instruction slot; slot.opcode = Opcode::Parameter; slot.result = 2;
    slot.type = {TypeKind::Pointer, "i64"};
    Instruction store; store.opcode = Opcode::Store; store.operands = {2, 1}; store.sideEffect = true;
    db.instructions = {value, slot, store}; db.terminator.kind = Terminator::Kind::Return;
    df.blocks = {db}; dead.functions = {df};
    assert(Optimizer::run(dead).ok());
    assert(dead.functions[0].blocks[0].instructions.size() == 3);

    Module trap; Function tf; tf.name = "trap"; BasicBlock tb; tb.id = 1;
    Instruction one; one.opcode = Opcode::Constant; one.result = 1; one.type = i64(); one.literal = "1";
    Instruction zero; zero.opcode = Opcode::Constant; zero.result = 2; zero.type = i64(); zero.literal = "0";
    Instruction div; div.opcode = Opcode::Binary; div.result = 3; div.type = i64();
    div.operation = "/"; div.operands = {1, 2}; div.mayTrap = true;
    tb.instructions = {one, zero, div}; tb.terminator.kind = Terminator::Kind::Return;
    tb.terminator.value = 3; tf.blocks = {tb}; trap.functions = {tf};
    auto result = Optimizer::run(trap);
    assert(result.ok() && trap.functions[0].blocks[0].instructions.size() == 3);
}

static void malformedCfgAndReachability() {
    Module bad; Function bf; bf.name = "bad"; BasicBlock bb; bb.id = 1;
    bb.terminator.kind = Terminator::Kind::Branch; bb.terminator.first = 99;
    bf.blocks = {bb}; bad.functions = {bf};
    auto invalid = Optimizer::run(bad);
    assert(!invalid.ok() && bad.functions[0].blocks[0].terminator.first == 99);

    Module cfg; Function cf; cf.name = "cfg"; BasicBlock entry; entry.id = 1;
    entry.terminator.kind = Terminator::Kind::Return;
    BasicBlock unreachable; unreachable.id = 2; unreachable.terminator.kind = Terminator::Kind::Return;
    cf.blocks = {entry, unreachable}; cfg.functions = {cf};
    auto result = Optimizer::run(cfg);
    assert(result.ok() && result.statistics.blocksRemoved == 1);
    assert(cfg.functions[0].blocks.size() == 1);
}

static void ssaOrderingAndDominance() {
    Module order; Function of; of.name = "order"; BasicBlock ob; ob.id = 1;
    Instruction use; use.opcode = Opcode::Unary; use.result = 2; use.type = i64();
    use.operation = "-"; use.operands = {1};
    Instruction def; def.opcode = Opcode::Constant; def.result = 1; def.type = i64(); def.literal = "3";
    ob.instructions = {use, def}; ob.terminator.kind = Terminator::Kind::Return;
    ob.terminator.value = 2; of.blocks = {ob}; order.functions = {of};
    assert(!Verifier::verify(order).ok());

    Module diamond; Function f; f.name = "dominance";
    BasicBlock entry; entry.id = 1;
    Instruction cond; cond.opcode = Opcode::Constant; cond.result = 1; cond.type = boolean(); cond.literal = "true";
    entry.instructions = {cond}; entry.terminator.kind = Terminator::Kind::Conditional;
    entry.terminator.condition = 1; entry.terminator.first = 2; entry.terminator.second = 3;
    BasicBlock left; left.id = 2;
    Instruction value; value.opcode = Opcode::Constant; value.result = 2; value.type = i64(); value.literal = "5";
    left.instructions = {value}; left.terminator.kind = Terminator::Kind::Branch; left.terminator.first = 4;
    BasicBlock right; right.id = 3; right.terminator.kind = Terminator::Kind::Branch; right.terminator.first = 4;
    BasicBlock merge; merge.id = 4;
    Instruction consume; consume.opcode = Opcode::Unary; consume.result = 3; consume.type = i64(); consume.operands = {2};
    merge.instructions = {consume}; merge.terminator.kind = Terminator::Kind::Return; merge.terminator.value = 3;
    f.blocks = {entry, left, right, merge}; diamond.functions = {f};
    assert(!Verifier::verify(diamond).ok());
}

static Module makePhiModule() {
    Module module; Function f; f.name = "phi";
    BasicBlock entry; entry.id = 1;
    Instruction condition; condition.opcode = Opcode::Constant; condition.result = 1;
    condition.type = boolean(); condition.literal = "true";
    entry.instructions = {condition}; entry.terminator.kind = Terminator::Kind::Conditional;
    entry.terminator.condition = 1; entry.terminator.first = 2; entry.terminator.second = 3;
    BasicBlock left; left.id = 2;
    Instruction lv; lv.opcode = Opcode::Constant; lv.result = 2; lv.type = i64(); lv.literal = "10";
    left.instructions = {lv}; left.terminator.kind = Terminator::Kind::Branch; left.terminator.first = 4;
    BasicBlock right; right.id = 3;
    Instruction rv; rv.opcode = Opcode::Constant; rv.result = 3; rv.type = i64(); rv.literal = "20";
    right.instructions = {rv}; right.terminator.kind = Terminator::Kind::Branch; right.terminator.first = 4;
    BasicBlock merge; merge.id = 4;
    Instruction phi; phi.opcode = Opcode::Phi; phi.result = 4; phi.type = i64();
    phi.operands = {2, 3}; phi.incomingBlocks = {2, 3};
    merge.instructions = {phi}; merge.terminator.kind = Terminator::Kind::Return; merge.terminator.value = 4;
    f.blocks = {entry, left, right, merge}; module.functions = {f};
    return module;
}

static void phiValidation() {
    Module valid = makePhiModule();
    assert(Verifier::verify(valid).ok());
    valid.functions[0].blocks[3].instructions[0].incomingBlocks = {2};
    assert(!Verifier::verify(valid).ok());
    valid = makePhiModule();
    valid.functions[0].blocks[3].instructions[0].operands = {1, 3};
    assert(!Verifier::verify(valid).ok());
}

static void phiSimplificationAfterBranchFolding() {
    Module module = makePhiModule();
    auto result = Optimizer::run(module);
    assert(result.ok() && result.statistics.branchesFolded == 1);
    assert(result.statistics.phiNodesSimplified == 1);
    const auto& merge = module.functions[0].blocks.back();
    assert(merge.instructions.empty());
    assert(merge.terminator.kind == Terminator::Kind::Return);
    assert(merge.terminator.value == 2);
}

static void commonSubexpressionElimination() {
    Module module;
    Function function;
    function.name = "sil_cse";
    function.returnType = i64();
    BasicBlock entry;
    entry.id = 1;
    Instruction parameter;
    parameter.opcode = Opcode::Parameter;
    parameter.result = 1;
    parameter.type = i64();
    Instruction firstConstant;
    firstConstant.opcode = Opcode::Constant;
    firstConstant.result = 2;
    firstConstant.type = i64();
    firstConstant.literal = "9";
    Instruction duplicateConstant = firstConstant;
    duplicateConstant.result = 3;
    Instruction firstAdd;
    firstAdd.opcode = Opcode::Binary;
    firstAdd.result = 4;
    firstAdd.type = i64();
    firstAdd.operation = "+";
    firstAdd.operands = {1, 2};
    Instruction duplicateAdd = firstAdd;
    duplicateAdd.result = 5;
    duplicateAdd.operands = {1, 3};
    entry.instructions = {parameter, firstConstant, duplicateConstant,
                          firstAdd, duplicateAdd};
    entry.terminator.kind = Terminator::Kind::Return;
    entry.terminator.value = 5;
    function.blocks = {entry};
    module.functions.push_back(function);

    const auto result = Optimizer::run(module);
    assert(result.ok());
    assert(result.statistics.commonExpressionsEliminated == 2);
    assert(module.functions[0].blocks[0].instructions.size() == 3);
    assert(module.functions[0].blocks[0].terminator.value == 4);
}


static void branchAndTypeOptimization() {
    Module branch; Function f; f.name = "branch";
    BasicBlock entry; entry.id = 1;
    Instruction truth; truth.opcode = Opcode::Constant; truth.result = 1;
    truth.type = boolean(); truth.literal = "true"; entry.instructions = {truth};
    entry.terminator.kind = Terminator::Kind::Conditional; entry.terminator.condition = 1;
    entry.terminator.first = 2; entry.terminator.second = 3;
    BasicBlock yes; yes.id = 2; yes.terminator.kind = Terminator::Kind::Return;
    BasicBlock no; no.id = 3; no.terminator.kind = Terminator::Kind::Return;
    f.blocks = {entry, yes, no}; branch.functions = {f};
    auto folded = Optimizer::run(branch);
    assert(folded.ok() && folded.statistics.branchesFolded == 1 && folded.statistics.blocksRemoved == 1);
    assert(branch.functions[0].blocks[0].terminator.kind == Terminator::Kind::Branch);

    Module comparison; Function cf; cf.name = "comparison"; cf.returnType = boolean();
    BasicBlock cb; cb.id = 1;
    Instruction one; one.opcode = Opcode::Constant; one.result = 1; one.type = i64(); one.literal = "1";
    Instruction two; two.opcode = Opcode::Constant; two.result = 2; two.type = i64(); two.literal = "2";
    Instruction less; less.opcode = Opcode::Binary; less.result = 3; less.type = boolean();
    less.operation = "<"; less.operands = {1, 2};
    cb.instructions = {one, two, less}; cb.terminator.kind = Terminator::Kind::Return; cb.terminator.value = 3;
    cf.blocks = {cb}; comparison.functions = {cf};
    auto cmp = Optimizer::run(comparison);
    assert(cmp.ok() && cmp.statistics.constantsFolded == 1);
    assert(comparison.functions[0].blocks[0].instructions.size() == 1);
    assert(comparison.functions[0].blocks[0].instructions[0].literal == "true");

    Module invalid; Function typed; typed.name = "typed"; typed.returnType = i64();
    BasicBlock tb; tb.id = 1;
    Instruction integerCondition; integerCondition.opcode = Opcode::Constant; integerCondition.result = 1;
    integerCondition.type = i64(); integerCondition.literal = "1"; tb.instructions = {integerCondition};
    tb.terminator.kind = Terminator::Kind::Conditional; tb.terminator.condition = 1;
    tb.terminator.first = 2; tb.terminator.second = 3;
    BasicBlock retA; retA.id = 2; retA.terminator.kind = Terminator::Kind::Return;
    BasicBlock retB; retB.id = 3; retB.terminator.kind = Terminator::Kind::Return;
    typed.blocks = {tb, retA, retB}; invalid.functions = {typed};
    assert(!Verifier::verify(invalid).ok());
}


static void unaryConstantFolding() {
    Module module; Function f; f.name = "unary"; f.returnType = i64();
    BasicBlock b; b.id = 1;
    Instruction constant; constant.opcode = Opcode::Constant; constant.result = 1;
    constant.type = i64(); constant.literal = "8";
    Instruction negate; negate.opcode = Opcode::Unary; negate.result = 2;
    negate.type = i64(); negate.operation = "-"; negate.operands = {1};
    b.instructions = {constant, negate}; b.terminator.kind = Terminator::Kind::Return;
    b.terminator.value = 2; f.blocks = {b}; module.functions = {f};
    auto result = Optimizer::run(module);
    assert(result.ok() && result.statistics.constantsFolded == 1);
    assert(module.functions[0].blocks[0].instructions.size() == 1);
    assert(module.functions[0].blocks[0].instructions[0].literal == "-8");

    Module booleanModule; Function bf; bf.name = "not"; bf.returnType = boolean();
    BasicBlock bb; bb.id = 1;
    Instruction yes; yes.opcode = Opcode::Constant; yes.result = 1; yes.type = boolean(); yes.literal = "true";
    Instruction invert; invert.opcode = Opcode::Unary; invert.result = 2; invert.type = boolean();
    invert.operation = "!"; invert.operands = {1};
    bb.instructions = {yes, invert}; bb.terminator.kind = Terminator::Kind::Return; bb.terminator.value = 2;
    bf.blocks = {bb}; booleanModule.functions = {bf};
    auto boolResult = Optimizer::run(booleanModule);
    assert(boolResult.ok() && boolResult.statistics.constantsFolded == 1);
    assert(booleanModule.functions[0].blocks[0].instructions[0].literal == "false");
}

static void deadCodeChains() {
    Module module; Function f; f.name = "dead_chain"; BasicBlock b; b.id = 1;
    Instruction a; a.opcode = Opcode::Constant; a.result = 1; a.type = i64(); a.literal = "4";
    Instruction c; c.opcode = Opcode::Constant; c.result = 2; c.type = i64(); c.literal = "5";
    Instruction add; add.opcode = Opcode::Binary; add.result = 3; add.type = i64();
    add.operation = "+"; add.operands = {1, 2};
    b.instructions = {a, c, add}; b.terminator.kind = Terminator::Kind::Return;
    f.blocks = {b}; module.functions = {f};
    auto result = Optimizer::run(module);
    assert(result.ok() && result.statistics.instructionsRemoved == 3);
    assert(module.functions[0].blocks[0].instructions.empty());
}


static void irToSilGeneration() {
    argonc::ir::Module source;
    argonc::ir::Function function;
    function.name = "generated";
    function.returnType = {argonc::ir::TypeKind::Int, "i64"};
    function.parameters.push_back(
        {1, argonc::ir::InvalidSymbol, "unused", {argonc::ir::TypeKind::Int, "i64"}});
    argonc::ir::BasicBlock block;
    block.id = 1;
    block.name = "entry";
    argonc::ir::Instruction left;
    left.opcode = argonc::ir::Opcode::Constant;
    left.result = 2;
    left.type = {argonc::ir::TypeKind::Int, "i64"};
    left.text = "20";
    argonc::ir::Instruction right = left;
    right.result = 3;
    right.text = "22";
    argonc::ir::Instruction add;
    add.opcode = argonc::ir::Opcode::Binary;
    add.result = 4;
    add.type = {argonc::ir::TypeKind::Int, "i64"};
    add.text = "+";
    add.operands = {2, 3};
    block.instructions = {left, right, add};
    block.terminator.kind = argonc::ir::Terminator::Kind::Return;
    block.terminator.value = 4;
    function.blocks.push_back(block);
    source.functions.push_back(function);

    Module generated;
    assert(Generator::run(source, generated).ready());
    assert(Verifier::verify(generated).ok());
    assert(generated.functions.size() == 1);
    assert(generated.functions[0].blocks[0].instructions[0].opcode == Opcode::Parameter);
    auto optimized = Optimizer::run(generated);
    assert(optimized.ok() && optimized.statistics.constantsFolded == 1);
}



static void integerIdentitySimplification() {
    Module module;
    Function function;
    function.name = "integer_identities";
    function.returnType = {TypeKind::Int, "i64"};
    BasicBlock block;
    block.id = 1;
    Instruction parameter;
    parameter.opcode = Opcode::Parameter;
    parameter.result = 1;
    parameter.type = {TypeKind::Int, "i64"};
    Instruction zero;
    zero.opcode = Opcode::Constant;
    zero.result = 2;
    zero.type = {TypeKind::Int, "i64"};
    zero.literal = "0";
    Instruction add;
    add.opcode = Opcode::Binary;
    add.result = 3;
    add.type = {TypeKind::Int, "i64"};
    add.operation = "+";
    add.operands = {1, 2};
    Instruction multiplyZero = add;
    multiplyZero.result = 4;
    multiplyZero.operation = "*";
    multiplyZero.operands = {3, 2};
    Instruction one = zero;
    one.result = 5;
    one.literal = "1";
    Instruction subtractZero = add;
    subtractZero.result = 6;
    subtractZero.operation = "-";
    subtractZero.operands = {1, 2};
    Instruction multiplyOne = add;
    multiplyOne.result = 7;
    multiplyOne.operation = "*";
    multiplyOne.operands = {1, 5};
    Instruction reverseMultiplyOne = add;
    reverseMultiplyOne.result = 8;
    reverseMultiplyOne.operation = "*";
    reverseMultiplyOne.operands = {5, 1};
    Instruction divideOne = add;
    divideOne.result = 9;
    divideOne.operation = "/";
    divideOne.operands = {1, 5};
    Instruction moduloOne = add;
    moduloOne.result = 10;
    moduloOne.operation = "%";
    moduloOne.operands = {1, 5};
    Instruction subtractSelf = add;
    subtractSelf.result = 11;
    subtractSelf.operation = "-";
    subtractSelf.operands = {1, 1};
    block.instructions = {parameter, zero, add, multiplyZero, one, subtractZero,
                          multiplyOne, reverseMultiplyOne, divideOne, moduloOne,
                          subtractSelf};
    block.terminator.kind = Terminator::Kind::Return;
    block.terminator.value = 11;
    function.blocks = {block};
    module.functions = {function};

    const auto result = Optimizer::run(module);
    assert(result.ok());
    assert(result.statistics.integerIdentitiesSimplified == 8);
    const auto& instructions = module.functions[0].blocks[0].instructions;
    assert(instructions.size() == 1);
    assert(instructions[0].opcode == Opcode::Constant);
    assert(instructions[0].result == 2 && instructions[0].literal == "0");

    Module overloadedModule;
    Function overloadedFunction;
    overloadedFunction.name = "overloaded_integer_add";
    overloadedFunction.returnType = {TypeKind::Int, "i64"};
    BasicBlock overloadedBlock;
    overloadedBlock.id = 1;
    Instruction overloadedParameter = parameter;
    Instruction overloadedZero = zero;
    Instruction overloadedAdd = add;
    overloadedAdd.symbol = 88;
    overloadedBlock.instructions = {
        overloadedParameter, overloadedZero, overloadedAdd
    };
    overloadedBlock.terminator.kind = Terminator::Kind::Return;
    overloadedBlock.terminator.value = 3;
    overloadedFunction.blocks = {overloadedBlock};
    overloadedModule.functions = {overloadedFunction};
    const auto overloadedResult = Optimizer::run(overloadedModule);
    assert(overloadedResult.ok());
    assert(overloadedResult.statistics.integerIdentitiesSimplified == 0);
    assert(overloadedModule.functions[0].blocks[0].instructions.back().opcode ==
           Opcode::Binary);

    Module mismatchedModule;
    Function mismatchedFunction;
    mismatchedFunction.name = "mismatched_integer_identity";
    mismatchedFunction.returnType = {TypeKind::Int, "i64"};
    BasicBlock mismatchedBlock;
    mismatchedBlock.id = 1;
    Instruction mismatchedFloatingParameter;
    mismatchedFloatingParameter.opcode = Opcode::Parameter;
    mismatchedFloatingParameter.result = 1;
    mismatchedFloatingParameter.type = {TypeKind::Float, "f64"};
    Instruction integerZero = zero;
    integerZero.result = 2;
    Instruction mismatchedAdd = add;
    mismatchedAdd.result = 3;
    mismatchedAdd.operands = {1, 2};
    mismatchedBlock.instructions = {
        mismatchedFloatingParameter, integerZero, mismatchedAdd
    };
    mismatchedBlock.terminator.kind = Terminator::Kind::Return;
    mismatchedBlock.terminator.value = 3;
    mismatchedFunction.blocks = {mismatchedBlock};
    mismatchedModule.functions = {mismatchedFunction};
    const auto mismatchedResult = Optimizer::run(mismatchedModule);
    assert(mismatchedResult.ok());
    assert(mismatchedResult.statistics.integerIdentitiesSimplified == 0);
    assert(mismatchedModule.functions[0].blocks[0].instructions.back().opcode ==
           Opcode::Binary);

    Module comparisonModule;
    Function comparisonFunction;
    comparisonFunction.name = "integer_self_comparison";
    comparisonFunction.returnType = {TypeKind::Bool, "Bool"};
    BasicBlock comparisonBlock;
    comparisonBlock.id = 1;
    Instruction integerParameter;
    integerParameter.opcode = Opcode::Parameter;
    integerParameter.result = 1;
    integerParameter.type = {TypeKind::Int, "i64"};
    Instruction equality;
    equality.opcode = Opcode::Binary;
    equality.result = 2;
    equality.type = {TypeKind::Bool, "Bool"};
    equality.operation = "==";
    equality.operands = {1, 1};
    comparisonBlock.instructions = {integerParameter, equality};
    comparisonBlock.terminator.kind = Terminator::Kind::Return;
    comparisonBlock.terminator.value = 2;
    comparisonFunction.blocks = {comparisonBlock};
    comparisonModule.functions = {comparisonFunction};
    const auto comparisonResult = Optimizer::run(comparisonModule);
    assert(comparisonResult.ok());
    assert(comparisonResult.statistics.integerIdentitiesSimplified == 1);
    const auto& comparisonInstructions =
        comparisonModule.functions[0].blocks[0].instructions;
    assert(comparisonInstructions.size() == 1);
    assert(comparisonInstructions[0].opcode == Opcode::Constant);
    assert(comparisonInstructions[0].literal == "true");

    Module floatingModule;
    Function floatingFunction;
    floatingFunction.name = "float_self_comparison";
    floatingFunction.returnType = {TypeKind::Bool, "Bool"};
    BasicBlock floatingBlock;
    floatingBlock.id = 1;
    Instruction floatingParameter;
    floatingParameter.opcode = Opcode::Parameter;
    floatingParameter.result = 1;
    floatingParameter.type = {TypeKind::Float, "f64"};
    Instruction floatingEquality = equality;
    floatingEquality.result = 2;
    floatingEquality.operands = {1, 1};
    floatingBlock.instructions = {floatingParameter, floatingEquality};
    floatingBlock.terminator.kind = Terminator::Kind::Return;
    floatingBlock.terminator.value = 2;
    floatingFunction.blocks = {floatingBlock};
    floatingModule.functions = {floatingFunction};
    const auto floatingResult = Optimizer::run(floatingModule);
    assert(floatingResult.ok());
    assert(floatingResult.statistics.integerIdentitiesSimplified == 0);
    assert(floatingModule.functions[0].blocks[0].instructions.back().opcode ==
           Opcode::Binary);
}


static void booleanIdentitySimplification() {
    Module module;
    Function function;
    function.name = "boolean_identities";
    function.returnType = {TypeKind::Bool, "Bool"};
    BasicBlock block;
    block.id = 1;
    Instruction parameter;
    parameter.opcode = Opcode::Parameter;
    parameter.result = 1;
    parameter.type = {TypeKind::Bool, "Bool"};
    Instruction truth;
    truth.opcode = Opcode::Constant;
    truth.result = 2;
    truth.type = {TypeKind::Bool, "Bool"};
    truth.literal = "true";
    Instruction conjunction;
    conjunction.opcode = Opcode::Binary;
    conjunction.result = 3;
    conjunction.type = {TypeKind::Bool, "Bool"};
    conjunction.operation = "&&";
    conjunction.operands = {1, 2};
    Instruction falsity = truth;
    falsity.result = 4;
    falsity.literal = "false";
    Instruction disjunction = conjunction;
    disjunction.result = 5;
    disjunction.operation = "||";
    disjunction.operands = {1, 4};
    block.instructions = {parameter, truth, conjunction, falsity, disjunction};
    block.terminator.kind = Terminator::Kind::Return;
    block.terminator.value = 5;
    function.blocks = {block};
    module.functions = {function};

    const auto result = Optimizer::run(module);
    assert(result.ok());
    assert(result.statistics.booleanIdentitiesSimplified == 2);
    const auto& instructions = module.functions[0].blocks[0].instructions;
    assert(instructions.size() == 1);
    assert(instructions[0].opcode == Opcode::Parameter);
    assert(module.functions[0].blocks[0].terminator.value == 1);

    Module overloaded;
    Function overloadedFunction = function;
    overloadedFunction.name = "overloaded_boolean";
    BasicBlock overloadedBlock = block;
    conjunction.symbol = 91;
    overloadedBlock.instructions = {parameter, truth, conjunction};
    overloadedBlock.terminator.kind = Terminator::Kind::Return;
    overloadedBlock.terminator.value = 3;
    overloadedFunction.blocks = {overloadedBlock};
    overloaded.functions = {overloadedFunction};
    const auto preserved = Optimizer::run(overloaded);
    assert(preserved.ok());
    assert(preserved.statistics.booleanIdentitiesSimplified == 0);
    bool binaryRemains = false;
    for (const auto& instruction : overloaded.functions[0].blocks[0].instructions)
        binaryRemains = binaryRemains || instruction.opcode == Opcode::Binary;
    assert(binaryRemains);

    Module effects;
    Function effectFunction;
    effectFunction.name = "boolean_identity_preserves_effects";
    effectFunction.returnType = {TypeKind::Bool, "Bool"};
    BasicBlock effectBlock;
    effectBlock.id = 1;
    Instruction falseValue;
    falseValue.opcode = Opcode::Constant;
    falseValue.result = 1;
    falseValue.type = {TypeKind::Bool, "Bool"};
    falseValue.literal = "false";
    Instruction call;
    call.opcode = Opcode::Call;
    call.result = 2;
    call.type = {TypeKind::Bool, "Bool"};
    call.sideEffect = true;
    Instruction andFalse;
    andFalse.opcode = Opcode::Binary;
    andFalse.result = 3;
    andFalse.type = {TypeKind::Bool, "Bool"};
    andFalse.operation = "&&";
    andFalse.operands = {1, 2};
    effectBlock.instructions = {falseValue, call, andFalse};
    effectBlock.terminator.kind = Terminator::Kind::Return;
    effectBlock.terminator.value = 3;
    effectFunction.blocks = {effectBlock};
    effects.functions = {effectFunction};
    const auto effectResult = Optimizer::run(effects);
    assert(effectResult.ok());
    assert(effectResult.statistics.booleanIdentitiesSimplified == 1);
    bool callPreserved = false;
    bool falseResultPreserved = false;
    for (const auto& instruction : effects.functions[0].blocks[0].instructions) {
        callPreserved = callPreserved || instruction.opcode == Opcode::Call;
        falseResultPreserved = falseResultPreserved ||
            (instruction.opcode == Opcode::Constant && instruction.literal == "false");
    }
    assert(callPreserved && falseResultPreserved);
}


static void redundantCastElimination() {
    Module module;
    Function function;
    function.name = "redundant_cast";
    function.returnType = {TypeKind::Int, "i64"};
    BasicBlock block;
    block.id = 1;
    Instruction parameter;
    parameter.opcode = Opcode::Parameter;
    parameter.result = 1;
    parameter.type = {TypeKind::Int, "i64"};
    Instruction cast;
    cast.opcode = Opcode::Cast;
    cast.result = 2;
    cast.type = {TypeKind::Int, "i64"};
    cast.operands = {1};
    block.instructions = {parameter, cast};
    block.terminator.kind = Terminator::Kind::Return;
    block.terminator.value = 2;
    function.blocks = {block};
    module.functions = {function};

    const auto result = Optimizer::run(module);
    assert(result.ok());
    assert(result.statistics.redundantCastsRemoved == 1);
    assert(module.functions[0].blocks[0].instructions.size() == 1);
    assert(module.functions[0].blocks[0].instructions[0].opcode == Opcode::Parameter);
    assert(module.functions[0].blocks[0].terminator.value == 1);

    Module conversion;
    Function conversionFunction = function;
    conversionFunction.name = "real_cast";
    conversionFunction.returnType = {TypeKind::Float, "f64"};
    Instruction realCast = cast;
    realCast.type = {TypeKind::Float, "f64"};
    conversionFunction.blocks[0].instructions = {parameter, realCast};
    conversionFunction.blocks[0].terminator.value = 2;
    conversion.functions = {conversionFunction};
    const auto preserved = Optimizer::run(conversion);
    assert(preserved.ok());
    assert(preserved.statistics.redundantCastsRemoved == 0);
    assert(conversion.functions[0].blocks[0].instructions.back().opcode == Opcode::Cast);
}


static void iteratorProtocolEffectsArePreserved() {
    argonc::ir::Module source;
    argonc::ir::Function function;
    function.name = "iterator_protocol_effects";
    function.returnType = {argonc::ir::TypeKind::Void, "void"};
    argonc::ir::Parameter iterator;
    iterator.value = 1;
    iterator.name = "iterator";
    iterator.type = {argonc::ir::TypeKind::Iterator, "Iterator<i64>"};
    function.parameters.push_back(iterator);

    argonc::ir::BasicBlock block;
    block.id = 1;
    argonc::ir::Instruction hasNext;
    hasNext.opcode = argonc::ir::Opcode::IteratorHasNext;
    hasNext.result = 2;
    hasNext.type = {argonc::ir::TypeKind::Bool, "bool"};
    hasNext.operands = {1};
    block.instructions.push_back(hasNext);
    auto repeatedHasNext = hasNext;
    repeatedHasNext.result = 3;
    block.instructions.push_back(repeatedHasNext);
    block.terminator.kind = argonc::ir::Terminator::Kind::Return;
    function.blocks.push_back(block);
    source.functions.push_back(function);

    Module generated;
    const auto generation = Generator::run(source, generated);
    assert(generation.ready());
    assert(generated.functions.size() == 1);
    auto& instructions = generated.functions[0].blocks[0].instructions;
    assert(instructions.size() == 3);
    assert(instructions[1].opcode == Opcode::IteratorHasNext);
    assert(instructions[1].sideEffect);
    assert(instructions[2].opcode == Opcode::IteratorHasNext);
    assert(instructions[2].sideEffect);

    const auto optimized = Optimizer::run(generated);
    assert(optimized.ok());
    std::size_t protocolCalls = 0;
    for (const auto& instruction : generated.functions[0].blocks[0].instructions)
        if (instruction.opcode == Opcode::IteratorHasNext) ++protocolCalls;
    assert(protocolCalls == 2);
    assert(optimized.statistics.instructionsRemoved == 0);
    assert(optimized.statistics.commonExpressionsEliminated == 0);
}


static void doubleBooleanNegationIsRemoved() {
    Module module;
    Function function;
    function.name = "double_boolean_negation";
    function.returnType = boolean();
    BasicBlock block;
    block.id = 1;
    Instruction parameter;
    parameter.opcode = Opcode::Parameter;
    parameter.result = 1;
    parameter.type = boolean();
    Instruction inner;
    inner.opcode = Opcode::Unary;
    inner.result = 2;
    inner.type = boolean();
    inner.operation = "!";
    inner.operands = {1};
    Instruction outer = inner;
    outer.result = 3;
    outer.operation = "not";
    outer.operands = {2};
    block.instructions = {parameter, inner, outer};
    block.terminator.kind = Terminator::Kind::Return;
    block.terminator.value = 3;
    function.blocks = {block};
    module.functions = {function};

    const auto result = Optimizer::run(module);
    assert(result.ok());
    assert(result.statistics.booleanIdentitiesSimplified == 1);
    assert(module.functions[0].blocks[0].instructions.size() == 1);
    assert(module.functions[0].blocks[0].instructions[0].opcode == Opcode::Parameter);
    assert(module.functions[0].blocks[0].terminator.value == 1);
}


static void reflexiveBooleanIdentitiesAreSimplified() {
    Module module;
    Function function;
    function.name = "reflexive_boolean_identities";
    function.returnType = {TypeKind::Void, "void"};
    BasicBlock block;
    block.id = 1;
    Instruction parameter;
    parameter.opcode = Opcode::Parameter;
    parameter.result = 1;
    parameter.type = boolean();
    Instruction equality;
    equality.opcode = Opcode::Binary;
    equality.result = 2;
    equality.type = boolean();
    equality.operation = "==";
    equality.operands = {1, 1};
    Instruction disjunction = equality;
    disjunction.result = 3;
    disjunction.operation = "||";
    Instruction consume;
    consume.opcode = Opcode::Call;
    consume.type = {TypeKind::Void, "void"};
    consume.operands = {2, 3};
    consume.sideEffect = true;
    block.instructions = {parameter, equality, disjunction, consume};
    block.terminator.kind = Terminator::Kind::Return;
    function.blocks = {block};
    module.functions = {function};

    const auto result = Optimizer::run(module);
    assert(result.ok());
    assert(result.statistics.booleanIdentitiesSimplified == 2);
    const auto& instructions = module.functions[0].blocks[0].instructions;
    assert(instructions.size() == 3);
    assert(instructions[0].opcode == Opcode::Parameter);
    assert(instructions[1].opcode == Opcode::Constant);
    assert(instructions[1].literal == "true");
    assert(instructions[2].opcode == Opcode::Call);
    assert(instructions[2].operands == std::vector<ValueId>({2, 1}));
}


static void unaryIntegerIdentityIsRemoved() {
    Module module;
    Function function;
    function.name = "unary_plus_identity";
    function.returnType = i64();
    BasicBlock block;
    block.id = 1;
    Instruction parameter;
    parameter.opcode = Opcode::Parameter;
    parameter.result = 1;
    parameter.type = i64();
    Instruction unaryPlus;
    unaryPlus.opcode = Opcode::Unary;
    unaryPlus.result = 2;
    unaryPlus.type = i64();
    unaryPlus.operation = "+";
    unaryPlus.operands = {1};
    block.instructions = {parameter, unaryPlus};
    block.terminator.kind = Terminator::Kind::Return;
    block.terminator.value = 2;
    function.blocks = {block};
    module.functions = {function};

    const auto result = Optimizer::run(module);
    assert(result.ok());
    assert(result.statistics.integerIdentitiesSimplified == 1);
    assert(module.functions[0].blocks[0].instructions.size() == 1);
    assert(module.functions[0].blocks[0].instructions[0].opcode == Opcode::Parameter);
    assert(module.functions[0].blocks[0].terminator.value == 1);
}

static void typedThirSignatureValidation() {
    argonc::thir::Module typed;
    typed.root = 1;
    typed.source.root = 1;
    argonc::hir::Node root;
    root.id = 1;
    root.kind = argonc::hir::NodeKind::Program;
    argonc::hir::Node declaration;
    declaration.id = 2;
    declaration.kind = argonc::hir::NodeKind::Function;
    declaration.name = "typed_entry";
    typed.source.nodes = {root, declaration};
    typed.nodes = {argonc::thir::TypedNode{1}, argonc::thir::TypedNode{2}};
    typed.nodes[1].hasSymbol = true;
    typed.nodes[1].symbol = 77;
    typed.nodes[1].hasType = true;
    typed.nodes[1].type = {"Void", argonc::thir::TypeCategory::Void};
    typed.nodes[1].parameters = {88};
    typed.nodes[1].parameterTypes = {
        {"Int", argonc::thir::TypeCategory::Integer}
    };

    argonc::ir::Module source;
    argonc::ir::Function function;
    function.symbol = 77;
    function.name = "typed_entry";
    function.returnType = {argonc::ir::TypeKind::Void, "Void"};
    function.parameters.push_back(
        {1, 88, "input", {argonc::ir::TypeKind::Int, "Int"}});
    argonc::ir::BasicBlock entry;
    entry.id = 1;
    entry.name = "entry";
    entry.terminator.kind = argonc::ir::Terminator::Kind::Return;
    function.blocks.push_back(entry);
    source.functions.push_back(function);

    Module generated;
    assert(Generator::run(typed, source, generated).ready());
    assert(generated.functions.size() == 1);

    typed.nodes[1].parameterTypes[0] =
        {"Array<Int>", argonc::thir::TypeCategory::Array};
    source.functions[0].parameters[0].type =
        {argonc::ir::TypeKind::Array, "Int"};
    assert(Generator::run(typed, source, generated).ready());

    const std::vector<std::pair<argonc::thir::Type, argonc::ir::Type>> compoundTypes = {
        {{"Task<Int>", argonc::thir::TypeCategory::Task},
         {argonc::ir::TypeKind::Task, "Int"}},
        {{"Iterator<Int>", argonc::thir::TypeCategory::Iterator},
         {argonc::ir::TypeKind::Iterator, "Int"}},
        {{"Int*", argonc::thir::TypeCategory::Pointer},
         {argonc::ir::TypeKind::Pointer, "Int"}},
        {{"Function<Int>", argonc::thir::TypeCategory::Function},
         {argonc::ir::TypeKind::Pointer, "Function<Int>"}},
        {{"Tuple<Int,Int>", argonc::thir::TypeCategory::Tuple},
         {argonc::ir::TypeKind::Aggregate, "Tuple<Int,Int>"}},
        {{"Color", argonc::thir::TypeCategory::Aggregate},
         {argonc::ir::TypeKind::Enum, "Color"}}
    };
    for (const auto& typeCase : compoundTypes) {
        typed.nodes[1].parameterTypes[0] = typeCase.first;
        source.functions[0].parameters[0].type = typeCase.second;
        assert(Generator::run(typed, source, generated).ready());
    }
    typed.nodes[1].parameterTypes[0] =
        {"Int", argonc::thir::TypeCategory::Integer};
    source.functions[0].parameters[0].type =
        {argonc::ir::TypeKind::Int, "Int"};

    typed.nodes[1].type = {"Bool", argonc::thir::TypeCategory::Boolean};
    const auto returnMismatch = Generator::run(typed, source, generated);
    assert(!returnMismatch.ready());
    assert(!returnMismatch.diagnostics.empty());

    typed.nodes[1].type = {"Void", argonc::thir::TypeCategory::Void};
    typed.nodes[1].parameterTypes[0] =
        {"Bool", argonc::thir::TypeCategory::Boolean};
    const auto parameterMismatch = Generator::run(typed, source, generated);
    assert(!parameterMismatch.ready());
    assert(!parameterMismatch.diagnostics.empty());

    source.functions[0].isGenericTemplate = true;
    const auto unresolvedGenericParameter = Generator::run(typed, source, generated);
    assert(unresolvedGenericParameter.ready());
}

static void builtInBooleanOperatorTypesAreVerified() {
    const auto rejects = [](Opcode opcode, Type resultType,
                            std::vector<Type> operandTypes,
                            const std::string& operation, const char* name) {
        Module module;
        Function function;
        function.name = name;
        function.returnType = {TypeKind::Void, "void"};
        BasicBlock block;
        block.id = 1;
        ValueId next = 1;
        for (const Type& type : operandTypes) {
            Instruction parameter;
            parameter.opcode = Opcode::Parameter;
            parameter.result = next++;
            parameter.type = type;
            block.instructions.push_back(parameter);
        }
        Instruction operationInstruction;
        operationInstruction.opcode = opcode;
        operationInstruction.result = next;
        operationInstruction.type = resultType;
        operationInstruction.operation = operation;
        for (ValueId value = 1; value < next; ++value)
            operationInstruction.operands.push_back(value);
        block.instructions.push_back(operationInstruction);
        block.terminator.kind = Terminator::Kind::Return;
        function.blocks.push_back(block);
        module.functions.push_back(function);
        const auto verification = Verifier::verify(module);
        assert(!verification.ok());
    };

    rejects(Opcode::Unary, i64(), {i64()}, "!", "logical_not_with_integer_result");
    rejects(Opcode::Binary, i64(), {boolean(), boolean()}, "&&",
            "logical_and_with_integer_result");
    rejects(Opcode::Binary, i64(), {i64(), i64()}, "<",
            "comparison_with_integer_result");
}

static void malformedInstructionAritiesAreRejected() {
    const auto rejects = [](Opcode opcode, std::vector<ValueId> operands,
                            const char* name, bool producesValue = true) {
        Module module;
        Function function;
        function.name = name;
        function.returnType = {TypeKind::Void, "void"};
        BasicBlock block;
        block.id = 1;
        Instruction value;
        value.opcode = opcode;
        value.result = producesValue ? 1 : 0;
        value.type = producesValue ? i64() : Type{TypeKind::Void, "void"};
        value.operands = std::move(operands);
        block.instructions.push_back(value);
        block.terminator.kind = Terminator::Kind::Return;
        function.blocks.push_back(block);
        module.functions.push_back(function);
        const auto verification = Verifier::verify(module);
        assert(!verification.ok());
        bool foundArityDiagnostic = false;
        for (const auto& diagnostic : verification.diagnostics)
            if (diagnostic.message.find("operand") != std::string::npos)
                foundArityDiagnostic = true;
        assert(foundArityDiagnostic);
    };

    rejects(Opcode::Unary, {}, "unary_without_operand");
    rejects(Opcode::Unary, {1, 1}, "unary_with_extra_operand");
    rejects(Opcode::Binary, {1}, "binary_without_rhs");
    rejects(Opcode::Binary, {1, 1, 1}, "binary_with_extra_operand");
    rejects(Opcode::Cast, {}, "cast_without_operand");
    rejects(Opcode::Cast, {1, 1}, "cast_with_extra_operand");
    rejects(Opcode::Store, {1}, "store_without_value", false);
    rejects(Opcode::Allocate, {1}, "allocate_with_operand");
    rejects(Opcode::IndirectCall, {}, "indirect_call_without_callee", false);
}

int main() {
    builtInBooleanOperatorTypesAreVerified();
    malformedInstructionAritiesAreRejected();
    arithmeticAndAdapters();
    overloadedConstantOperatorsArePreserved();
    overloadedOperatorsRemainEffectful();
    booleanConstantsAreFolded();
    narrowIntegerOverflowIsNotFolded();
    sideEffectsAndTraps();
    effectfulIdentityOperationsArePreserved();
    malformedCfgAndReachability();
    integerSignednessIsVerified();
    ssaOrderingAndDominance();
    phiValidation();
    phiSimplificationAfterBranchFolding();
    branchAndTypeOptimization();
    deadCodeChains();
    unaryConstantFolding();
    irToSilGeneration();
    typedThirSignatureValidation();
    integerIdentitySimplification();
    unaryIntegerIdentityIsRemoved();
    booleanIdentitySimplification();
    doubleBooleanNegationIsRemoved();
    reflexiveBooleanIdentitiesAreSimplified();
    redundantCastElimination();
    iteratorProtocolEffectsArePreserved();
    commonSubexpressionElimination();
}
