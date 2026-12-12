#include "argonc/mir/MIR.hpp"
#include "argonc/cmm/CMM.hpp"

#include <cassert>
#include <string>
#include <algorithm>

int main() {
    using namespace argonc;

    // CMM stack coloring: disjoint proven live-block sets may share a frame
    // slot; intersecting or unknown lifetimes must remain in distinct slots.
    {
        mir::Module module;
        mir::Function function;
        function.name = "stack_slot_coloring";
        cmm::FunctionFacts facts;
        facts.name = function.name;
        for (mir::LocalId id = 1; id <= 7; ++id) {
            mir::LocalDecl local;
            local.id = id;
            local.name = "local" + std::to_string(id);
            local.type = {ir::TypeKind::Int, "Int"};
            function.locals.push_back(local);
            cmm::LocalFacts localFacts;
            localFacts.local = id;
            localFacts.size = 8;
            localFacts.alignment = id == 7 ? 16 : 8;
            localFacts.storage = (id <= 4 || id == 7)
                ? cmm::StorageKind::Stack : cmm::StorageKind::AsyncFrame;
            if (id == 1 || id == 3 || id == 5) localFacts.liveBlocks = {1};
            if (id == 2 || id == 6 || id == 7) localFacts.liveBlocks = {2};
            // local4 deliberately has unknown/empty liveness and cannot share.
            facts.locals.push_back(localFacts);
        }
        module.functions.push_back(function);
        cmm::Plan plan;
        plan.analysis.functions.push_back(facts);
        cmm::StackPlanner::run(module, plan);
        const auto& allocated = plan.analysis.functions.front();
        assert(allocated.locals[0].offset == 0);
        assert(allocated.locals[1].offset == 0);
        assert(allocated.locals[2].offset == 8);
        assert(allocated.locals[3].offset == 16);
        assert(allocated.locals[4].offset == 0);
        assert(allocated.locals[5].offset == 0);
        assert(allocated.locals[6].offset == 32);
        assert(allocated.stackSize == 40);
        assert(allocated.asyncFrameSize == 8);
        assert(plan.diagnostics.empty());
    }

    // MIR constants propagate through a diamond only when every reachable
    // predecessor establishes the same value.
    {
        auto makeDiamond = [] {
            mir::Module module;
            mir::Function function;
            function.name = "cross_block_constants";
            function.returnType = {ir::TypeKind::Int, "Int"};
            mir::LocalDecl condition;
            condition.id = 1;
            condition.name = "condition";
            condition.type = {ir::TypeKind::Bool, "Bool"};
            condition.argument = true;
            mir::LocalDecl shared;
            shared.id = 2;
            shared.name = "shared";
            shared.type = {ir::TypeKind::Int, "Int"};
            shared.originOpcode = ir::Opcode::Constant;
            mir::LocalDecl result;
            result.id = 3;
            result.name = "result";
            result.type = {ir::TypeKind::Int, "Int"};
            result.originOpcode = ir::Opcode::Binary;
            function.locals = {condition, shared, result};
            function.arguments = {1};
            function.nextLocal = 4;

            mir::BasicBlock entry;
            entry.id = 1;
            entry.name = "entry";
            entry.terminator.kind = mir::TerminatorKind::Switch;
            entry.terminator.condition = 1;
            entry.terminator.target = 2;
            entry.terminator.otherwise = 3;

            mir::BasicBlock left;
            left.id = 2;
            left.name = "left";
            mir::Statement leftConstant;
            leftConstant.kind = mir::StatementKind::Assign;
            leftConstant.destination = 2;
            leftConstant.sourceOpcode = ir::Opcode::Constant;
            leftConstant.type = {ir::TypeKind::Int, "Int"};
            leftConstant.operation = "20";
            left.statements.push_back(leftConstant);
            left.terminator.kind = mir::TerminatorKind::Goto;
            left.terminator.target = 4;

            mir::BasicBlock right = left;
            right.id = 3;
            right.name = "right";
            right.terminator.target = 4;

            mir::BasicBlock join;
            join.id = 4;
            join.name = "join";
            mir::Statement sum;
            sum.kind = mir::StatementKind::Assign;
            sum.destination = 3;
            sum.sourceOpcode = ir::Opcode::Binary;
            sum.type = {ir::TypeKind::Int, "Int"};
            sum.operation = "+";
            sum.operands = {2, 2};
            join.statements.push_back(sum);
            join.terminator.kind = mir::TerminatorKind::Return;
            join.terminator.returnValue = 3;

            function.blocks = {entry, left, right, join};
            module.functions.push_back(function);
            return module;
        };

        auto equalDiamond = makeDiamond();
        assert(mir::Verifier::verify(equalDiamond).empty());
        auto equalResult = mir::Optimizer::run(equalDiamond);
        assert(equalResult.ok());
        assert(equalResult.statistics.crossBlockConstantsFolded == 1);
        const auto* folded = equalDiamond.functions.front().block(4);
        assert(folded && folded->statements.size() == 1);
        assert(folded->statements.front().sourceOpcode == ir::Opcode::Constant);
        assert(folded->statements.front().operation == "40");

        auto conflictingDiamond = makeDiamond();
        conflictingDiamond.functions.front().block(3)->statements.front().operation = "21";
        assert(mir::Verifier::verify(conflictingDiamond).empty());
        auto conflictingResult = mir::Optimizer::run(conflictingDiamond);
        assert(conflictingResult.ok());
        const auto* unoptimized = conflictingDiamond.functions.front().block(4);
        assert(unoptimized && unoptimized->statements.size() == 1);
        assert(unoptimized->statements.front().sourceOpcode == ir::Opcode::Binary);
        assert(conflictingResult.statistics.crossBlockConstantsFolded == 0);
    }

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

    mir::Module constantsModule;
    mir::Function choose;
    choose.name = "choose";
    choose.returnType = {ir::TypeKind::Int, "int"};
    choose.locals = {
        {1, "condition", {ir::TypeKind::Bool, "bool"}, false, false, ir::InvalidSymbol},
        {2, "left", {ir::TypeKind::Int, "int"}, false, false, ir::InvalidSymbol},
        {3, "right", {ir::TypeKind::Int, "int"}, false, false, ir::InvalidSymbol},
        {4, "sum", {ir::TypeKind::Int, "int"}, false, false, ir::InvalidSymbol}
    };
    choose.nextLocal = 5;

    mir::BasicBlock chooseEntry;
    chooseEntry.id = 1;
    chooseEntry.name = "entry";
    auto constantStatement = [](mir::LocalId destination, ir::TypeKind kind,
                                const std::string& type, const std::string& literal) {
        mir::Statement statement;
        statement.kind = mir::StatementKind::Assign;
        statement.destination = destination;
        statement.sourceOpcode = ir::Opcode::Constant;
        statement.type = {kind, type};
        statement.operation = literal;
        return statement;
    };
    chooseEntry.statements.push_back(
        constantStatement(1, ir::TypeKind::Bool, "bool", "true"));
    chooseEntry.statements.push_back(
        constantStatement(2, ir::TypeKind::Int, "int", "20"));
    chooseEntry.statements.push_back(
        constantStatement(3, ir::TypeKind::Int, "int", "22"));
    mir::Statement addition;
    addition.kind = mir::StatementKind::Assign;
    addition.destination = 4;
    addition.sourceOpcode = ir::Opcode::Binary;
    addition.operands = {2, 3};
    addition.type = {ir::TypeKind::Int, "int"};
    addition.operation = "+";
    chooseEntry.statements.push_back(addition);
    chooseEntry.terminator.kind = mir::TerminatorKind::Switch;
    chooseEntry.terminator.condition = 1;
    chooseEntry.terminator.target = 2;
    chooseEntry.terminator.otherwise = 3;

    mir::BasicBlock chooseTrue;
    chooseTrue.id = 2;
    chooseTrue.name = "true";
    chooseTrue.terminator.kind = mir::TerminatorKind::Return;
    chooseTrue.terminator.returnValue = 4;

    mir::BasicBlock chooseFalse;
    chooseFalse.id = 3;
    chooseFalse.name = "false";
    chooseFalse.terminator.kind = mir::TerminatorKind::Return;
    chooseFalse.terminator.returnValue = 2;

    choose.blocks = {chooseEntry, chooseTrue, chooseFalse};
    constantsModule.functions.push_back(choose);
    assert(mir::Verifier::verify(constantsModule).empty());
    auto folded = mir::Optimizer::run(constantsModule);
    assert(folded.ok());
    assert(folded.statistics.constantsFolded == 1);
    assert(folded.statistics.branchesFolded == 1);
    assert(folded.statistics.blocksRemoved == 1);
    assert(constantsModule.functions.front().blocks.size() == 2);
    assert(constantsModule.functions.front().blocks.front().statements.size() == 1);
    assert(constantsModule.functions.front().blocks.front().statements.front().sourceOpcode ==
           ir::Opcode::Constant);
    assert(constantsModule.functions.front().blocks.front().statements.front().operation == "42");

    // Array values loaded from local storage and used only as indexing
    // receivers are borrowed. They must not emit a retain/release pair for
    // every read/write in a hot loop.
    mir::Module borrowedArrayModule;
    mir::Function borrowedArrayFunction;
    borrowedArrayFunction.name = "borrow_array_for_indexing";
    borrowedArrayFunction.returnType = {ir::TypeKind::Int, "Int"};
    borrowedArrayFunction.locals = {
        {1, "owner", {ir::TypeKind::Array, "Array<Int>"}, false, true,
         ir::InvalidSymbol, true, ir::Opcode::Allocate},
        {2, "view", {ir::TypeKind::Array, "Array<Int>"}, false, true,
         ir::InvalidSymbol, false, ir::Opcode::Load},
        {3, "index", {ir::TypeKind::Int, "Int"}, false, true,
         ir::InvalidSymbol, false, ir::Opcode::Constant},
        {4, "element", {ir::TypeKind::Int, "Int"}, false, true,
         ir::InvalidSymbol, false, ir::Opcode::GetIndex}
    };
    borrowedArrayFunction.nextLocal = 5;
    mir::BasicBlock borrowedArrayBlock;
    borrowedArrayBlock.id = 1;
    borrowedArrayBlock.name = "entry";
    mir::Statement arrayLoad;
    arrayLoad.kind = mir::StatementKind::Assign;
    arrayLoad.destination = 2;
    arrayLoad.sourceOpcode = ir::Opcode::Load;
    arrayLoad.operands = {1};
    arrayLoad.type = {ir::TypeKind::Array, "Array<Int>"};
    borrowedArrayBlock.statements.push_back(arrayLoad);
    mir::Statement arrayIndex;
    arrayIndex.kind = mir::StatementKind::Assign;
    arrayIndex.destination = 4;
    arrayIndex.sourceOpcode = ir::Opcode::GetIndex;
    arrayIndex.operands = {2, 3};
    arrayIndex.type = {ir::TypeKind::Int, "Int"};
    borrowedArrayBlock.statements.push_back(arrayIndex);
    borrowedArrayBlock.terminator.kind = mir::TerminatorKind::Return;
    borrowedArrayBlock.terminator.returnValue = 4;
    borrowedArrayFunction.blocks.push_back(borrowedArrayBlock);
    borrowedArrayModule.functions.push_back(borrowedArrayFunction);
    cmm::AnalysisResult borrowedArrayFacts;
    cmm::OwnershipAnalysis::run(borrowedArrayModule, borrowedArrayFacts);
    assert(borrowedArrayFacts.ok());
    assert(borrowedArrayFacts.functions.front().locals[1].ownership ==
           cmm::OwnershipKind::Borrowed);

    // Array parameters are borrowed across direct self-recursion. Loads of the
    // same parameter keep the borrow and must not produce retain/release ops.
    mir::Module recursiveArrayModule;
    mir::Function recursiveArrayFunction;
    recursiveArrayFunction.symbol = 77;
    recursiveArrayFunction.name = "recursive_array";
    recursiveArrayFunction.returnType = {ir::TypeKind::Void, "Void"};
    mir::LocalDecl recursiveArrayArgument;
    recursiveArrayArgument.id = 1;
    recursiveArrayArgument.name = "values";
    recursiveArrayArgument.type = {ir::TypeKind::Array, "Array<Int>"};
    recursiveArrayArgument.argument = true;
    recursiveArrayArgument.symbol = 770;
    recursiveArrayFunction.locals.push_back(recursiveArrayArgument);
    mir::LocalDecl recursiveArrayLoad;
    recursiveArrayLoad.id = 2;
    recursiveArrayLoad.name = "values_view";
    recursiveArrayLoad.type = {ir::TypeKind::Array, "Array<Int>"};
    recursiveArrayLoad.symbol = 770;
    recursiveArrayLoad.originOpcode = ir::Opcode::Load;
    recursiveArrayFunction.locals.push_back(recursiveArrayLoad);
    recursiveArrayFunction.arguments = {1};
    recursiveArrayFunction.nextLocal = 3;
    mir::BasicBlock recursiveArrayBlock;
    recursiveArrayBlock.id = 1;
    recursiveArrayBlock.name = "entry";
    mir::Statement recursiveArrayLoadStatement;
    recursiveArrayLoadStatement.kind = mir::StatementKind::Assign;
    recursiveArrayLoadStatement.destination = 2;
    recursiveArrayLoadStatement.sourceOpcode = ir::Opcode::Load;
    recursiveArrayLoadStatement.operands = {1};
    recursiveArrayLoadStatement.type = {ir::TypeKind::Array, "Array<Int>"};
    recursiveArrayBlock.statements.push_back(recursiveArrayLoadStatement);
    mir::Statement recursiveArrayCall;
    recursiveArrayCall.kind = mir::StatementKind::Evaluate;
    recursiveArrayCall.sourceOpcode = ir::Opcode::Call;
    recursiveArrayCall.operation = "recursive_array";
    recursiveArrayCall.operands = {2};
    recursiveArrayCall.sideEffect = true;
    recursiveArrayBlock.statements.push_back(recursiveArrayCall);
    recursiveArrayBlock.terminator.kind = mir::TerminatorKind::Return;
    recursiveArrayFunction.blocks.push_back(recursiveArrayBlock);
    recursiveArrayModule.functions.push_back(recursiveArrayFunction);
    auto recursiveArrayPlan = cmm::Pipeline::run(recursiveArrayModule);
    assert(recursiveArrayPlan.ok());
    assert(recursiveArrayPlan.analysis.functions.front().locals[0].ownership ==
           cmm::OwnershipKind::Borrowed);
    assert(recursiveArrayPlan.analysis.functions.front().locals[1].ownership ==
           cmm::OwnershipKind::Borrowed);
    for (const auto& operation : recursiveArrayPlan.operations) {
        assert(operation.kind != cmm::InternalOperationKind::Retain);
        assert(operation.kind != cmm::InternalOperationKind::Release);
    }

    // Assigning an owned value into an array element retains the value
    // before the container takes its reference.
    mir::Module indexedStoreModule;
    mir::Function indexedStoreFunction;
    indexedStoreFunction.name = "store_owned_array_element";
    indexedStoreFunction.returnType = {ir::TypeKind::Void, "void"};
    mir::LocalDecl indexedStoreArray;
    indexedStoreArray.id = 1;
    indexedStoreArray.name = "items";
    indexedStoreArray.type = {ir::TypeKind::Array, "Array<String>"};
    indexedStoreArray.originOpcode = ir::Opcode::ArrayConstruct;
    indexedStoreFunction.locals.push_back(indexedStoreArray);
    mir::LocalDecl indexedStoreIndex;
    indexedStoreIndex.id = 2;
    indexedStoreIndex.name = "index";
    indexedStoreIndex.type = {ir::TypeKind::Int, "Int"};
    indexedStoreIndex.originOpcode = ir::Opcode::Constant;
    indexedStoreFunction.locals.push_back(indexedStoreIndex);
    mir::LocalDecl indexedStoreValue;
    indexedStoreValue.id = 3;
    indexedStoreValue.name = "value";
    indexedStoreValue.type = {ir::TypeKind::String, "String"};
    indexedStoreValue.originOpcode = ir::Opcode::GetMember;
    indexedStoreFunction.locals.push_back(indexedStoreValue);
    indexedStoreFunction.nextLocal = 4;
    mir::BasicBlock indexedStoreBlock;
    indexedStoreBlock.id = 1;
    indexedStoreBlock.name = "entry";
    mir::Statement indexedArrayInit;
    indexedArrayInit.kind = mir::StatementKind::Assign;
    indexedArrayInit.destination = 1;
    indexedArrayInit.sourceOpcode = ir::Opcode::ArrayConstruct;
    indexedArrayInit.type = {ir::TypeKind::Array, "Array<String>"};
    indexedStoreBlock.statements.push_back(indexedArrayInit);
    mir::Statement indexedValueInit;
    indexedValueInit.kind = mir::StatementKind::Assign;
    indexedValueInit.destination = 2;
    indexedValueInit.sourceOpcode = ir::Opcode::Constant;
    indexedValueInit.type = {ir::TypeKind::Int, "Int"};
    indexedValueInit.operation = "0";
    indexedStoreBlock.statements.push_back(indexedValueInit);
    mir::Statement indexedStringInit;
    indexedStringInit.kind = mir::StatementKind::Assign;
    indexedStringInit.destination = 3;
    indexedStringInit.sourceOpcode = ir::Opcode::GetMember;
    indexedStringInit.operands = {1};
    indexedStringInit.type = {ir::TypeKind::String, "String"};
    indexedStoreBlock.statements.push_back(indexedStringInit);
    mir::Statement indexedStore;
    indexedStore.kind = mir::StatementKind::Evaluate;
    indexedStore.sourceOpcode = ir::Opcode::SetIndex;
    indexedStore.operands = {1, 2, 3};
    indexedStore.sideEffect = true;
    indexedStoreBlock.statements.push_back(indexedStore);
    indexedStoreBlock.terminator.kind = mir::TerminatorKind::Return;
    indexedStoreFunction.blocks.push_back(indexedStoreBlock);
    indexedStoreModule.functions.push_back(indexedStoreFunction);
    const auto indexedStorePlan = cmm::Pipeline::run(indexedStoreModule);
    assert(indexedStorePlan.ok());
    assert(std::any_of(indexedStorePlan.operations.begin(),
        indexedStorePlan.operations.end(), [](const cmm::InternalOperation& operation) {
            return operation.kind == cmm::InternalOperationKind::Retain &&
                   operation.local == 3;
        }));

    // Replacing an initialized owned storage slot retains the incoming value
    // and releases the previous slot ownership. The first release at the
    // replacement boundary is distinct from ending the source local's lifetime.
    mir::Module storageReplacementModule;
    mir::Function storageReplacementFunction;
    storageReplacementFunction.name = "replace_owned_storage";
    storageReplacementFunction.returnType = {ir::TypeKind::Void, "void"};
    mir::LocalDecl storageSlot;
    storageSlot.id = 1;
    storageSlot.name = "slot";
    storageSlot.type = {ir::TypeKind::String, "String"};
    storageSlot.symbol = 781;
    storageSlot.storageAddress = true;
    storageReplacementFunction.locals.push_back(storageSlot);
    mir::LocalDecl firstOwnedString;
    firstOwnedString.id = 2;
    firstOwnedString.name = "first";
    firstOwnedString.type = {ir::TypeKind::String, "String"};
    firstOwnedString.originOpcode = ir::Opcode::GetMember;
    storageReplacementFunction.locals.push_back(firstOwnedString);
    mir::LocalDecl secondOwnedString;
    secondOwnedString.id = 3;
    secondOwnedString.name = "second";
    secondOwnedString.type = {ir::TypeKind::String, "String"};
    secondOwnedString.originOpcode = ir::Opcode::GetMember;
    storageReplacementFunction.locals.push_back(secondOwnedString);
    storageReplacementFunction.nextLocal = 4;
    mir::BasicBlock storageReplacementBlock;
    storageReplacementBlock.id = 1;
    storageReplacementBlock.name = "entry";
    mir::Statement firstStorageWrite;
    firstStorageWrite.kind = mir::StatementKind::Evaluate;
    firstStorageWrite.sourceOpcode = ir::Opcode::Store;
    firstStorageWrite.operands = {1, 2};
    firstStorageWrite.sourceIndex = 0;
    firstStorageWrite.sideEffect = true;
    storageReplacementBlock.statements.push_back(firstStorageWrite);
    mir::Statement secondStorageWrite = firstStorageWrite;
    secondStorageWrite.operands = {1, 3};
    secondStorageWrite.sourceIndex = 1;
    storageReplacementBlock.statements.push_back(secondStorageWrite);
    storageReplacementBlock.terminator.kind = mir::TerminatorKind::Return;
    storageReplacementFunction.blocks.push_back(storageReplacementBlock);
    storageReplacementModule.functions.push_back(storageReplacementFunction);
    cmm::Plan storageReplacementPlan;
    cmm::FunctionFacts storageReplacementFacts;
    storageReplacementFacts.name = storageReplacementFunction.name;
    for (mir::LocalId local = 1; local <= 3; ++local) {
        cmm::LocalFacts facts;
        facts.local = local;
        facts.ownership = cmm::OwnershipKind::Owned;
        storageReplacementFacts.locals.push_back(facts);
    }
    storageReplacementPlan.analysis.functions.push_back(storageReplacementFacts);
    cmm::InitializationPlanner::run(storageReplacementModule, storageReplacementPlan);
    assert(std::any_of(storageReplacementPlan.operations.begin(),
        storageReplacementPlan.operations.end(), [](const cmm::InternalOperation& operation) {
            return operation.kind == cmm::InternalOperationKind::ReleaseReplacedValue &&
                   operation.local == 2 && operation.sourceInstructionIndex == 1;
        }));
    // A distinct source-lifetime release at the same IR boundary must not be
    // deduplicated with the release of the previous storage-slot ownership.
    storageReplacementPlan.operations.push_back({
        storageReplacementFunction.name, 1, 1, 2,
        cmm::InternalOperationKind::Release, 1
    });
    cmm::StorageReleasePlanner::run(storageReplacementModule, storageReplacementPlan);
    assert(std::any_of(storageReplacementPlan.operations.begin(),
        storageReplacementPlan.operations.end(), [](const cmm::InternalOperation& operation) {
            return operation.kind == cmm::InternalOperationKind::Release &&
                   operation.local == 2 && operation.sourceInstructionIndex == 1;
        }));
    assert(std::any_of(storageReplacementPlan.operations.begin(),
        storageReplacementPlan.operations.end(), [](const cmm::InternalOperation& operation) {
            return operation.kind == cmm::InternalOperationKind::ReleaseReplacedValue &&
                   operation.local == 2 && operation.sourceInstructionIndex == 1;
        }));

    // A value stored on every incoming path is a definite prior storage
    // owner at a join. Conflicting or missing path values must stay unknown.
    const auto buildStorageJoinPlan = [](int rightPathMode) {
        mir::Module module;
        mir::Function function;
        function.name = "storage_join";
        function.returnType = {ir::TypeKind::Void, "void"};
        mir::LocalDecl slot;
        slot.id = 1; slot.name = "slot";
        slot.type = {ir::TypeKind::String, "String"};
        slot.storageAddress = true;
        function.locals.push_back(slot);
        for (mir::LocalId id = 2; id <= 4; ++id) {
            mir::LocalDecl value;
            value.id = id;
            value.name = "owned" + std::to_string(id);
            value.type = {ir::TypeKind::String, "String"};
            value.originOpcode = ir::Opcode::GetMember;
            function.locals.push_back(value);
        }
        mir::LocalDecl condition;
        condition.id = 5; condition.name = "condition";
        condition.type = {ir::TypeKind::Bool, "bool"};
        function.locals.push_back(condition);
        function.nextLocal = 6;

        mir::BasicBlock entry;
        entry.id = 1;
        entry.terminator.kind = mir::TerminatorKind::Switch;
        entry.terminator.condition = 5;
        entry.terminator.target = 2;
        entry.terminator.otherwise = 3;

        mir::BasicBlock left;
        left.id = 2;
        mir::Statement leftStore;
        leftStore.kind = mir::StatementKind::Evaluate;
        leftStore.sourceOpcode = ir::Opcode::Store;
        leftStore.operands = {1, 2};
        leftStore.sourceIndex = 0;
        leftStore.sideEffect = true;
        left.statements.push_back(leftStore);
        left.terminator.kind = mir::TerminatorKind::Goto;
        left.terminator.target = 4;

        mir::BasicBlock right;
        right.id = 3;
        if (rightPathMode != 0) {
            mir::Statement rightStore = leftStore;
            rightStore.operands = {1, rightPathMode == 1 ? 2u : 4u};
            rightStore.sourceIndex = 1;
            right.statements.push_back(rightStore);
        }
        right.terminator.kind = mir::TerminatorKind::Goto;
        right.terminator.target = 4;

        mir::BasicBlock join;
        join.id = 4;
        mir::Statement replacementStore = leftStore;
        replacementStore.operands = {1, 3};
        replacementStore.sourceIndex = 2;
        join.statements.push_back(replacementStore);
        join.terminator.kind = mir::TerminatorKind::Return;

        function.blocks = {entry, left, right, join};
        module.functions.push_back(function);
        cmm::Plan plan;
        cmm::FunctionFacts facts;
        facts.name = function.name;
        for (mir::LocalId id = 1; id <= 4; ++id) {
            cmm::LocalFacts local;
            local.local = id;
            local.ownership = cmm::OwnershipKind::Owned;
            facts.locals.push_back(local);
        }
        plan.analysis.functions.push_back(facts);
        cmm::InitializationPlanner::run(module, plan);
        return plan;
    };
    const auto samePathStorage = buildStorageJoinPlan(1);
    assert(std::any_of(samePathStorage.operations.begin(), samePathStorage.operations.end(),
        [](const cmm::InternalOperation& operation) {
            return operation.kind == cmm::InternalOperationKind::ReleaseReplacedValue &&
                   operation.block == 4 && operation.local == 2 &&
                   operation.sourceInstructionIndex == 2;
        }));
    for (int mode : {0, 2}) {
        const auto uncertainPathStorage = buildStorageJoinPlan(mode);
        assert(std::none_of(uncertainPathStorage.operations.begin(),
            uncertainPathStorage.operations.end(),
            [](const cmm::InternalOperation& operation) {
                return operation.kind == cmm::InternalOperationKind::ReleaseReplacedValue &&
                       operation.block == 4 && operation.local == 2 &&
                       operation.sourceInstructionIndex == 2;
            }));
    }

    // An unknown call may mutate escaped storage. A prior stored owner
    // cannot be released as the current slot value after that call.
    mir::Module callInvalidationModule;
    mir::Function callInvalidationFunction;
    callInvalidationFunction.name = "storage_call_invalidation";
    callInvalidationFunction.returnType = {ir::TypeKind::Void, "void"};
    mir::LocalDecl callStorageSlot;
    callStorageSlot.id = 1;
    callStorageSlot.name = "slot";
    callStorageSlot.type = {ir::TypeKind::String, "String"};
    callStorageSlot.storageAddress = true;
    callInvalidationFunction.locals.push_back(callStorageSlot);
    for (mir::LocalId id = 2; id <= 3; ++id) {
        mir::LocalDecl value;
        value.id = id;
        value.name = "value" + std::to_string(id);
        value.type = {ir::TypeKind::String, "String"};
        value.originOpcode = ir::Opcode::GetMember;
        callInvalidationFunction.locals.push_back(value);
    }
    callInvalidationFunction.nextLocal = 4;
    mir::BasicBlock callInvalidationBlock;
    callInvalidationBlock.id = 1;
    mir::Statement beforeCallStore;
    beforeCallStore.kind = mir::StatementKind::Evaluate;
    beforeCallStore.sourceOpcode = ir::Opcode::Store;
    beforeCallStore.operands = {1, 2};
    beforeCallStore.sourceIndex = 0;
    beforeCallStore.sideEffect = true;
    callInvalidationBlock.statements.push_back(beforeCallStore);
    mir::Statement storageFactInvalidatingCall;
    storageFactInvalidatingCall.kind = mir::StatementKind::Evaluate;
    storageFactInvalidatingCall.sourceOpcode = ir::Opcode::Call;
    storageFactInvalidatingCall.sourceIndex = 1;
    storageFactInvalidatingCall.sideEffect = true;
    callInvalidationBlock.statements.push_back(storageFactInvalidatingCall);
    mir::Statement afterCallStore = beforeCallStore;
    afterCallStore.operands = {1, 3};
    afterCallStore.sourceIndex = 2;
    callInvalidationBlock.statements.push_back(afterCallStore);
    callInvalidationBlock.terminator.kind = mir::TerminatorKind::Return;
    callInvalidationFunction.blocks.push_back(callInvalidationBlock);
    callInvalidationModule.functions.push_back(callInvalidationFunction);
    cmm::Plan callInvalidationPlan;
    cmm::FunctionFacts callInvalidationFacts;
    callInvalidationFacts.name = callInvalidationFunction.name;
    for (mir::LocalId id = 1; id <= 3; ++id) {
        cmm::LocalFacts local;
        local.local = id;
        local.ownership = cmm::OwnershipKind::Owned;
        callInvalidationFacts.locals.push_back(local);
    }
    callInvalidationPlan.analysis.functions.push_back(callInvalidationFacts);
    cmm::InitializationPlanner::run(callInvalidationModule, callInvalidationPlan);
    assert(std::none_of(callInvalidationPlan.operations.begin(),
        callInvalidationPlan.operations.end(),
        [](const cmm::InternalOperation& operation) {
            return operation.kind == cmm::InternalOperationKind::ReleaseReplacedValue &&
                   operation.local == 2;
        }));

    // Call terminators also invalidate storage facts before entering
    // their continuation block.
    mir::Module callTerminatorInvalidationModule = callInvalidationModule;
    auto& callTerminatorFunction =
        callTerminatorInvalidationModule.functions.front();
    callTerminatorFunction.name = "storage_call_terminator_invalidation";
    mir::BasicBlock callContinuation;
    callContinuation.id = 2;
    mir::Statement continuationStore = afterCallStore;
    continuationStore.sourceIndex = 0;
    callContinuation.statements.push_back(continuationStore);
    callContinuation.terminator.kind = mir::TerminatorKind::Return;
    callTerminatorFunction.blocks.front().statements = {beforeCallStore};
    callTerminatorFunction.blocks.front().terminator.kind = mir::TerminatorKind::Call;
    callTerminatorFunction.blocks.front().terminator.target = 2;
    callTerminatorFunction.blocks.push_back(callContinuation);
    cmm::Plan callTerminatorInvalidationPlan;
    cmm::FunctionFacts callTerminatorInvalidationFacts = callInvalidationFacts;
    callTerminatorInvalidationFacts.name = callTerminatorFunction.name;
    callTerminatorInvalidationPlan.analysis.functions.push_back(
        callTerminatorInvalidationFacts);
    cmm::InitializationPlanner::run(callTerminatorInvalidationModule,
                                     callTerminatorInvalidationPlan);
    assert(std::none_of(callTerminatorInvalidationPlan.operations.begin(),
        callTerminatorInvalidationPlan.operations.end(),
        [](const cmm::InternalOperation& operation) {
            return operation.kind == cmm::InternalOperationKind::ReleaseReplacedValue &&
                   operation.local == 2;
        }));

    // A Store through a pointer whose provenance is not a known
    // allocation slot invalidates every prior storage-place fact.
    mir::Module unknownPointerStoreModule = callInvalidationModule;
    auto& unknownPointerStoreFunction = unknownPointerStoreModule.functions.front();
    unknownPointerStoreFunction.name = "storage_unknown_pointer_store";
    mir::LocalDecl unknownPointer;
    unknownPointer.id = 4;
    unknownPointer.name = "unknown_pointer";
    unknownPointer.type = {ir::TypeKind::Pointer, "String*"};
    unknownPointerStoreFunction.locals.push_back(unknownPointer);
    unknownPointerStoreFunction.nextLocal = 5;
    auto& unknownPointerStoreBlock = unknownPointerStoreFunction.blocks.front();
    unknownPointerStoreBlock.statements[1].sourceOpcode = ir::Opcode::Store;
    unknownPointerStoreBlock.statements[1].operands = {4, 3};
    cmm::Plan unknownPointerStorePlan;
    cmm::FunctionFacts unknownPointerStoreFacts = callInvalidationFacts;
    unknownPointerStoreFacts.name = unknownPointerStoreFunction.name;
    unknownPointerStorePlan.analysis.functions.push_back(unknownPointerStoreFacts);
    cmm::InitializationPlanner::run(unknownPointerStoreModule, unknownPointerStorePlan);
    assert(std::none_of(unknownPointerStorePlan.operations.begin(),
        unknownPointerStorePlan.operations.end(),
        [](const cmm::InternalOperation& operation) {
            return operation.kind == cmm::InternalOperationKind::ReleaseReplacedValue &&
                   operation.local == 2;
        }));

    for (const ir::Opcode invalidatingOpcode : {
             ir::Opcode::IndirectCall, ir::Opcode::TaskGet,
             ir::Opcode::IteratorBegin, ir::Opcode::IteratorHasNext,
             ir::Opcode::IteratorNext}) {
        mir::Module invalidatingModule = callInvalidationModule;
        auto& invalidatingFunction = invalidatingModule.functions.front();
        invalidatingFunction.name = "storage_protocol_invalidation_" +
            std::to_string(static_cast<int>(invalidatingOpcode));
        invalidatingFunction.blocks.front().statements[1].sourceOpcode =
            invalidatingOpcode;
        cmm::Plan invalidatingPlan;
        cmm::FunctionFacts invalidatingFacts = callInvalidationFacts;
        invalidatingFacts.name = invalidatingFunction.name;
        invalidatingPlan.analysis.functions.push_back(invalidatingFacts);
        cmm::InitializationPlanner::run(invalidatingModule, invalidatingPlan);
        assert(std::none_of(invalidatingPlan.operations.begin(),
            invalidatingPlan.operations.end(),
            [](const cmm::InternalOperation& operation) {
                return operation.kind == cmm::InternalOperationKind::ReleaseReplacedValue &&
                       operation.local == 2;
            }));
    }

    // Repeated writes to the same aggregate member or provably identical
    // indexed place release the previous owned element after retaining the new one.
    mir::Module projectedReplacementModule;
    mir::Function projectedReplacementFunction;
    projectedReplacementFunction.name = "replace_owned_projections";
    projectedReplacementFunction.returnType = {ir::TypeKind::Void, "void"};
    projectedReplacementFunction.locals = {
        {1, "record", {ir::TypeKind::Aggregate, "Record"}, false, true, ir::InvalidSymbol},
        {2, "index", {ir::TypeKind::Int, "Int"}, false, false, ir::InvalidSymbol},
        {3, "old_member", {ir::TypeKind::String, "String"}, false, false, ir::InvalidSymbol},
        {4, "new_member", {ir::TypeKind::String, "String"}, false, false, ir::InvalidSymbol},
        {5, "old_element", {ir::TypeKind::String, "String"}, false, false, ir::InvalidSymbol},
        {6, "new_element", {ir::TypeKind::String, "String"}, false, false, ir::InvalidSymbol}
    };
    projectedReplacementFunction.nextLocal = 7;
    mir::BasicBlock projectedReplacementBlock;
    projectedReplacementBlock.id = 1;
    projectedReplacementBlock.name = "entry";
    mir::Statement memberWrite;
    memberWrite.kind = mir::StatementKind::Evaluate;
    memberWrite.sourceOpcode = ir::Opcode::SetMember;
    memberWrite.operands = {1, 3};
    memberWrite.operation = "name";
    memberWrite.sourceIndex = 0;
    memberWrite.sideEffect = true;
    projectedReplacementBlock.statements.push_back(memberWrite);
    memberWrite.operands = {1, 4};
    memberWrite.sourceIndex = 1;
    projectedReplacementBlock.statements.push_back(memberWrite);
    mir::Statement indexWrite;
    indexWrite.kind = mir::StatementKind::Evaluate;
    indexWrite.sourceOpcode = ir::Opcode::SetIndex;
    indexWrite.operands = {1, 2, 5};
    indexWrite.sourceIndex = 2;
    indexWrite.sideEffect = true;
    projectedReplacementBlock.statements.push_back(indexWrite);
    indexWrite.operands = {1, 2, 6};
    indexWrite.sourceIndex = 3;
    projectedReplacementBlock.statements.push_back(indexWrite);
    projectedReplacementBlock.terminator.kind = mir::TerminatorKind::Return;
    projectedReplacementFunction.blocks.push_back(projectedReplacementBlock);
    projectedReplacementModule.functions.push_back(projectedReplacementFunction);
    cmm::Plan projectedReplacementPlan;
    cmm::FunctionFacts projectedReplacementFacts;
    projectedReplacementFacts.name = projectedReplacementFunction.name;
    for (mir::LocalId local = 1; local <= 6; ++local) {
        cmm::LocalFacts facts;
        facts.local = local;
        facts.ownership = local == 2 ? cmm::OwnershipKind::Trivial
                                     : cmm::OwnershipKind::Owned;
        projectedReplacementFacts.locals.push_back(facts);
    }
    projectedReplacementPlan.analysis.functions.push_back(projectedReplacementFacts);
    cmm::InitializationPlanner::run(projectedReplacementModule, projectedReplacementPlan);
    assert(std::any_of(projectedReplacementPlan.operations.begin(),
        projectedReplacementPlan.operations.end(), [](const cmm::InternalOperation& operation) {
            return operation.kind == cmm::InternalOperationKind::ReleaseReplacedValue &&
                   operation.local == 3 && operation.sourceInstructionIndex == 1;
        }));
    assert(std::any_of(projectedReplacementPlan.operations.begin(),
        projectedReplacementPlan.operations.end(), [](const cmm::InternalOperation& operation) {
            return operation.kind == cmm::InternalOperationKind::ReleaseReplacedValue &&
                   operation.local == 5 && operation.sourceInstructionIndex == 3;
        }));

    // CMM planners must ignore unreachable MIR blocks. Emitting ownership
    // operations there can create cleanup calls for values that never exist.
    mir::Module unreachableOwnershipModule;
    mir::Function unreachableOwnershipFunction;
    unreachableOwnershipFunction.name = "unreachable_ownership";
    unreachableOwnershipFunction.returnType = {ir::TypeKind::Void, "void"};
    unreachableOwnershipFunction.locals = {
        {1, "reachable_value", {ir::TypeKind::String, "String"}, false, false, ir::InvalidSymbol},
        {2, "dead_value", {ir::TypeKind::String, "String"}, false, false, ir::InvalidSymbol}
    };
    unreachableOwnershipFunction.nextLocal = 3;
    mir::BasicBlock reachableOwnershipBlock;
    reachableOwnershipBlock.id = 1;
    reachableOwnershipBlock.name = "entry";
    reachableOwnershipBlock.terminator.kind = mir::TerminatorKind::Return;
    mir::BasicBlock unreachableOwnershipBlock;
    unreachableOwnershipBlock.id = 2;
    unreachableOwnershipBlock.name = "dead";
    mir::Statement deadAssignment;
    deadAssignment.kind = mir::StatementKind::Assign;
    deadAssignment.destination = 2;
    deadAssignment.sourceOpcode = ir::Opcode::Constant;
    deadAssignment.type = {ir::TypeKind::String, "String"};
    deadAssignment.sourceIndex = 4;
    unreachableOwnershipBlock.statements.push_back(deadAssignment);
    unreachableOwnershipBlock.terminator.kind = mir::TerminatorKind::Unreachable;
    unreachableOwnershipFunction.blocks = {reachableOwnershipBlock, unreachableOwnershipBlock};
    unreachableOwnershipModule.functions.push_back(unreachableOwnershipFunction);
    cmm::Plan unreachableOwnershipPlan;
    cmm::FunctionFacts unreachableOwnershipFacts;
    unreachableOwnershipFacts.name = unreachableOwnershipFunction.name;
    for (mir::LocalId local = 1; local <= 2; ++local) {
        cmm::LocalFacts facts;
        facts.local = local;
        facts.ownership = cmm::OwnershipKind::Owned;
        unreachableOwnershipFacts.locals.push_back(facts);
    }
    unreachableOwnershipPlan.analysis.functions.push_back(unreachableOwnershipFacts);
    cmm::InitializationPlanner::run(unreachableOwnershipModule, unreachableOwnershipPlan);
    cmm::DestructionPlanner::run(unreachableOwnershipModule, unreachableOwnershipPlan);
    assert(std::none_of(unreachableOwnershipPlan.operations.begin(),
        unreachableOwnershipPlan.operations.end(), [](const cmm::InternalOperation& operation) {
            return operation.block == 2;
        }));

    // A value live on one branch must be cleaned up on the sibling branch
    // where it is dead. Block-level liveOut is a union, so cleanup belongs at
    // the dead successor entry rather than after the branch's shared prefix.
    mir::Module branchCleanupModule;
    mir::Function branchCleanupFunction;
    branchCleanupFunction.name = "branch_sensitive_cleanup";
    branchCleanupFunction.returnType = {ir::TypeKind::Void, "void"};
    branchCleanupFunction.locals = {
        {1, "branch_value", {ir::TypeKind::String, "String"}, false, false, ir::InvalidSymbol},
        {2, "condition", {ir::TypeKind::Bool, "Bool"}, false, false, ir::InvalidSymbol}
    };
    branchCleanupFunction.nextLocal = 3;
    mir::BasicBlock branchEntry;
    branchEntry.id = 1;
    branchEntry.name = "entry";
    mir::Statement branchValueDefinition;
    branchValueDefinition.kind = mir::StatementKind::Assign;
    branchValueDefinition.destination = 1;
    branchValueDefinition.sourceOpcode = ir::Opcode::Constant;
    branchValueDefinition.type = {ir::TypeKind::String, "String"};
    branchEntry.statements.push_back(branchValueDefinition);
    mir::Statement conditionDefinition;
    conditionDefinition.kind = mir::StatementKind::Assign;
    conditionDefinition.destination = 2;
    conditionDefinition.sourceOpcode = ir::Opcode::Constant;
    conditionDefinition.type = {ir::TypeKind::Bool, "Bool"};
    branchEntry.statements.push_back(conditionDefinition);
    branchEntry.terminator.kind = mir::TerminatorKind::Switch;
    branchEntry.terminator.condition = 2;
    branchEntry.terminator.target = 2;
    branchEntry.terminator.otherwise = 3;
    mir::BasicBlock deadBranch;
    deadBranch.id = 2;
    deadBranch.name = "dead_branch";
    deadBranch.terminator.kind = mir::TerminatorKind::Return;
    mir::BasicBlock liveBranch;
    liveBranch.id = 3;
    liveBranch.name = "live_branch";
    mir::Statement branchValueUse;
    branchValueUse.kind = mir::StatementKind::Evaluate;
    branchValueUse.sourceOpcode = ir::Opcode::Unary;
    branchValueUse.operands = {1};
    liveBranch.statements.push_back(branchValueUse);
    liveBranch.terminator.kind = mir::TerminatorKind::Return;
    branchCleanupFunction.blocks = {branchEntry, deadBranch, liveBranch};
    mir::Module branchCleanupPlanModule;
    branchCleanupPlanModule.functions.push_back(branchCleanupFunction);
    cmm::Plan branchCleanupPlan;
    cmm::FunctionFacts branchCleanupFacts;
    branchCleanupFacts.name = branchCleanupFunction.name;
    cmm::LocalFacts branchValueFacts;
    branchValueFacts.local = 1;
    branchValueFacts.ownership = cmm::OwnershipKind::Owned;
    branchCleanupFacts.locals.push_back(branchValueFacts);
    cmm::LocalFacts conditionFacts;
    conditionFacts.local = 2;
    conditionFacts.ownership = cmm::OwnershipKind::Borrowed;
    branchCleanupFacts.locals.push_back(conditionFacts);
    branchCleanupPlan.analysis.functions.push_back(branchCleanupFacts);
    cmm::DestructionPlanner::run(branchCleanupPlanModule, branchCleanupPlan);
    assert(std::any_of(branchCleanupPlan.operations.begin(), branchCleanupPlan.operations.end(),
        [](const cmm::InternalOperation& operation) {
            return operation.block == 2 && operation.local == 1 &&
                   operation.kind == cmm::InternalOperationKind::Release &&
                   operation.statementIndex == 0;
        }));

    // Canonicalization must preserve cleanup for distinct outgoing edges
    // from the same predecessor, while removing exact duplicate operations.
    mir::Module edgeDedupModule;
    mir::Function edgeDedupFunction;
    edgeDedupFunction.name = "edge_cleanup_dedup";
    for (mir::BlockId id : {1u, 2u, 4u, 6u}) {
        mir::BasicBlock block;
        block.id = id;
        edgeDedupFunction.blocks.push_back(block);
    }
    edgeDedupModule.functions.push_back(edgeDedupFunction);
    cmm::Plan edgeDedupPlan;
    edgeDedupPlan.operations = {
        {"edge_cleanup_dedup", 2, 0, 1, cmm::InternalOperationKind::Release, 7, 4},
        {"edge_cleanup_dedup", 2, 0, 1, cmm::InternalOperationKind::Release, 7, 6},
        {"edge_cleanup_dedup", 2, 0, 1, cmm::InternalOperationKind::Release, 7, 4}
    };
    cmm::StorageReleasePlanner::run(edgeDedupModule, edgeDedupPlan);
    assert(edgeDedupPlan.operations.size() == 2);
    assert(edgeDedupPlan.operations[0].edgeTarget == 4);
    assert(edgeDedupPlan.operations[1].edgeTarget == 6);

    // When a dead successor is a multi-predecessor join, cleanup must be
    // split onto the exact incoming edge rather than inserted in the join.
    ir::Module joinCleanupIR;
    ir::Function joinCleanupFunction;
    joinCleanupFunction.name = "join_edge_cleanup";
    joinCleanupFunction.returnType = {ir::TypeKind::Void, "void"};
    ir::BasicBlock joinEntry;
    joinEntry.id = 1;
    joinEntry.name = "entry";
    ir::Instruction leftString;
    leftString.opcode = ir::Opcode::Constant;
    leftString.result = 4;
    leftString.type = {ir::TypeKind::String, "String"};
    leftString.text = "own";
    joinEntry.instructions.push_back(leftString);
    ir::Instruction rightString;
    rightString.opcode = ir::Opcode::Constant;
    rightString.result = 5;
    rightString.type = {ir::TypeKind::String, "String"};
    rightString.text = "ed";
    joinEntry.instructions.push_back(rightString);
    ir::Instruction ownedString;
    ownedString.opcode = ir::Opcode::Binary;
    ownedString.result = 1;
    ownedString.type = {ir::TypeKind::String, "String"};
    ownedString.operands = {4, 5};
    ownedString.text = "+";
    joinEntry.instructions.push_back(ownedString);
    ir::Instruction branchCondition;
    branchCondition.opcode = ir::Opcode::Constant;
    branchCondition.result = 2;
    branchCondition.type = {ir::TypeKind::Bool, "Bool"};
    branchCondition.text = "true";
    joinEntry.instructions.push_back(branchCondition);
    ir::Instruction nestedCondition;
    nestedCondition.opcode = ir::Opcode::Constant;
    nestedCondition.result = 3;
    nestedCondition.type = {ir::TypeKind::Bool, "Bool"};
    nestedCondition.text = "false";
    joinEntry.instructions.push_back(nestedCondition);
    joinEntry.terminator.kind = ir::Terminator::Kind::ConditionalBranch;
    joinEntry.terminator.condition = 2;
    joinEntry.terminator.first = 2;
    joinEntry.terminator.second = 3;

    ir::BasicBlock joinPredecessor;
    joinPredecessor.id = 2;
    joinPredecessor.name = "conditional_predecessor";
    joinPredecessor.terminator.kind = ir::Terminator::Kind::ConditionalBranch;
    joinPredecessor.terminator.condition = 3;
    joinPredecessor.terminator.first = 4;
    joinPredecessor.terminator.second = 5;

    ir::BasicBlock otherJoinPredecessor;
    otherJoinPredecessor.id = 3;
    otherJoinPredecessor.name = "other_predecessor";
    otherJoinPredecessor.terminator.kind = ir::Terminator::Kind::Branch;
    otherJoinPredecessor.terminator.first = 4;

    ir::BasicBlock joinBlock;
    joinBlock.id = 4;
    joinBlock.name = "join";
    joinBlock.terminator.kind = ir::Terminator::Kind::Return;

    ir::BasicBlock valueUse;
    valueUse.id = 5;
    valueUse.name = "value_use";
    ir::Instruction consumeOwnedString;
    consumeOwnedString.opcode = ir::Opcode::Unary;
    consumeOwnedString.result = 6;
    consumeOwnedString.type = {ir::TypeKind::Int, "Int"};
    consumeOwnedString.operands = {1};
    consumeOwnedString.text = "consume";
    valueUse.instructions.push_back(consumeOwnedString);
    valueUse.terminator.kind = ir::Terminator::Kind::Return;
    joinCleanupFunction.blocks = {
        joinEntry, joinPredecessor, otherJoinPredecessor, joinBlock, valueUse
    };
    joinCleanupIR.functions.push_back(joinCleanupFunction);
    assert(ir::Verifier{}.verify(joinCleanupIR).empty());
    const auto joinCleanupMIR = mir::Construction::run(joinCleanupIR);
    assert(joinCleanupMIR.ok());
    const auto joinCleanupPlan = cmm::Pipeline::run(joinCleanupMIR.module);
    assert(joinCleanupPlan.ok());
    const auto edgeCleanup = std::find_if(joinCleanupPlan.operations.begin(),
        joinCleanupPlan.operations.end(), [](const cmm::InternalOperation& operation) {
            return operation.function == "join_edge_cleanup" &&
                   operation.block == 2 && operation.local == 3 &&
                   operation.kind == cmm::InternalOperationKind::Release &&
                   operation.edgeTarget == 4;
        });
    assert(edgeCleanup != joinCleanupPlan.operations.end());
    ir::Module loweredJoinCleanupIR = joinCleanupIR;
    const auto joinCleanupLowering =
        cmm::Lowering::apply(joinCleanupMIR.module, joinCleanupPlan, loweredJoinCleanupIR);
    assert(joinCleanupLowering.ok());
    const auto loweredJoinFunction = std::find_if(loweredJoinCleanupIR.functions.begin(),
        loweredJoinCleanupIR.functions.end(), [](const ir::Function& function) {
            return function.name == "join_edge_cleanup";
        });
    assert(loweredJoinFunction != loweredJoinCleanupIR.functions.end());
    const auto cleanupEdgeBlock = std::find_if(loweredJoinFunction->blocks.begin(),
        loweredJoinFunction->blocks.end(), [](const ir::BasicBlock& block) {
            return block.name == "cmm_cleanup_2_4";
        });
    assert(cleanupEdgeBlock != loweredJoinFunction->blocks.end());
    assert(cleanupEdgeBlock->instructions.size() == 1);
    assert(cleanupEdgeBlock->instructions.front().opcode == ir::Opcode::Call);
    assert(cleanupEdgeBlock->instructions.front().text == "__argon_release");
    assert(cleanupEdgeBlock->instructions.front().operands == std::vector<ir::ValueId>{1});
    assert(cleanupEdgeBlock->terminator.kind == ir::Terminator::Kind::Branch);
    assert(cleanupEdgeBlock->terminator.first == 4);
    const auto loweredPredecessor = std::find_if(loweredJoinFunction->blocks.begin(),
        loweredJoinFunction->blocks.end(), [](const ir::BasicBlock& block) {
            return block.id == 2;
        });
    assert(loweredPredecessor != loweredJoinFunction->blocks.end());
    assert(loweredPredecessor->terminator.first == cleanupEdgeBlock->id);
    assert(loweredPredecessor->terminator.second == 5);
    assert(ir::Verifier{}.verify(loweredJoinCleanupIR).empty());

    // A fresh owned result whose only use is a direct local Store transfers
    // its reference into the slot: no retain and no source-local release.
    mir::Module transferModule;
    mir::Function transferFunction;
    transferFunction.name = "fresh_value_transfer";
    transferFunction.returnType = {ir::TypeKind::Void, "void"};
    transferFunction.nextLocal = 5;
    mir::LocalDecl transferSlot;
    transferSlot.id = 1;
    transferSlot.name = "slot";
    transferSlot.type = {ir::TypeKind::Pointer, "String*"};
    transferSlot.storageAddress = true;
    transferSlot.originOpcode = ir::Opcode::Allocate;
    transferSlot.sourceValue = 1;
    mir::LocalDecl transferValue;
    transferValue.id = 2;
    transferValue.name = "fresh";
    transferValue.type = {ir::TypeKind::String, "String"};
    transferValue.originOpcode = ir::Opcode::Binary;
    transferValue.sourceValue = 2;
    mir::LocalDecl transferLeft;
    transferLeft.id = 3;
    transferLeft.name = "left";
    transferLeft.type = {ir::TypeKind::String, "String"};
    transferLeft.originOpcode = ir::Opcode::Constant;
    transferLeft.sourceValue = 3;
    mir::LocalDecl transferRight = transferLeft;
    transferRight.id = 4;
    transferRight.name = "right";
    transferRight.sourceValue = 4;
    transferFunction.locals = {transferSlot, transferValue, transferLeft, transferRight};
    mir::BasicBlock transferEntry;
    transferEntry.id = 1;
    transferEntry.name = "entry";
    mir::Statement allocateSlot;
    allocateSlot.kind = mir::StatementKind::Assign;
    allocateSlot.destination = 1;
    allocateSlot.sourceOpcode = ir::Opcode::Allocate;
    allocateSlot.type = transferSlot.type;
    allocateSlot.sourceIndex = 0;
    transferEntry.statements.push_back(allocateSlot);
    mir::Statement leftConstant;
    leftConstant.kind = mir::StatementKind::Assign;
    leftConstant.destination = 3;
    leftConstant.sourceOpcode = ir::Opcode::Constant;
    leftConstant.type = transferLeft.type;
    leftConstant.sourceIndex = 1;
    transferEntry.statements.push_back(leftConstant);
    mir::Statement rightConstant = leftConstant;
    rightConstant.destination = 4;
    rightConstant.sourceIndex = 2;
    transferEntry.statements.push_back(rightConstant);
    mir::Statement concatenate;
    concatenate.kind = mir::StatementKind::Assign;
    concatenate.destination = 2;
    concatenate.sourceOpcode = ir::Opcode::Binary;
    concatenate.operands = {3, 4};
    concatenate.type = transferValue.type;
    concatenate.operation = "+";
    concatenate.sourceIndex = 3;
    transferEntry.statements.push_back(concatenate);
    mir::Statement storeFresh;
    storeFresh.kind = mir::StatementKind::Evaluate;
    storeFresh.sourceOpcode = ir::Opcode::Store;
    storeFresh.operands = {1, 2};
    storeFresh.sourceIndex = 4;
    transferEntry.statements.push_back(storeFresh);
    transferEntry.terminator.kind = mir::TerminatorKind::Return;
    transferFunction.blocks.push_back(transferEntry);
    transferModule.functions.push_back(transferFunction);
    const auto transferPlan = cmm::Pipeline::run(transferModule);
    assert(transferPlan.ok());
    assert(std::any_of(transferPlan.operations.begin(), transferPlan.operations.end(),
        [](const cmm::InternalOperation& operation) {
            return operation.function == "fresh_value_transfer" &&
                   operation.local == 2 &&
                   operation.kind == cmm::InternalOperationKind::Transfer;
        }));
    assert(std::none_of(transferPlan.operations.begin(), transferPlan.operations.end(),
        [](const cmm::InternalOperation& operation) {
            return operation.function == "fresh_value_transfer" &&
                   operation.local == 2 &&
                   (operation.kind == cmm::InternalOperationKind::Retain ||
                    operation.kind == cmm::InternalOperationKind::Release);
        }));

    auto aliasedTransferModule = transferModule;
    mir::Statement extraFreshUse;
    extraFreshUse.kind = mir::StatementKind::Evaluate;
    extraFreshUse.sourceOpcode = ir::Opcode::Unary;
    extraFreshUse.operands = {2};
    extraFreshUse.sourceIndex = 5;
    aliasedTransferModule.functions.front().blocks.front().statements.push_back(
        extraFreshUse);
    assert(!cmm::Verifier::verify(aliasedTransferModule, transferPlan).empty());

    // Returning a borrowed array parameter is rejected rather than silently
    // transferring a caller-owned reference.
    mir::Module escapingArrayModule;
    mir::Function escapingArrayFunction;
    escapingArrayFunction.name = "escape_array";
    escapingArrayFunction.returnType = {ir::TypeKind::Array, "Array<Int>"};
    recursiveArrayArgument.symbol = 771;
    escapingArrayFunction.locals = {recursiveArrayArgument};
    escapingArrayFunction.arguments = {1};
    escapingArrayFunction.nextLocal = 2;
    mir::BasicBlock escapingArrayBlock;
    escapingArrayBlock.id = 1;
    escapingArrayBlock.name = "entry";
    escapingArrayBlock.terminator.kind = mir::TerminatorKind::Return;
    escapingArrayBlock.terminator.returnValue = 1;
    escapingArrayFunction.blocks.push_back(escapingArrayBlock);
    escapingArrayModule.functions.push_back(escapingArrayFunction);
    auto escapingArrayPlan = cmm::Pipeline::run(escapingArrayModule);
    assert(escapingArrayPlan.ok());
    assert(escapingArrayPlan.analysis.functions.front().locals.front().ownership ==
           cmm::OwnershipKind::Owned);

    auto integerMemoryPlan = cmm::Pipeline::run(built.module);
    assert(integerMemoryPlan.ok());

    // The CMM verifier rejects aliased frame bytes when either lifetime is
    // unknown, even if a malformed planner output tries to reuse the slot.
    auto invalidFrameColoring = integerMemoryPlan;
    auto& invalidFrameFacts = invalidFrameColoring.analysis.functions.front();
    assert(invalidFrameFacts.locals.size() >= 2);
    invalidFrameFacts.stackSize = 8;
    for (std::size_t index = 0; index < 2; ++index) {
        invalidFrameFacts.locals[index].storage = cmm::StorageKind::Stack;
        invalidFrameFacts.locals[index].offset = 0;
        invalidFrameFacts.locals[index].size = 8;
        invalidFrameFacts.locals[index].alignment = 8;
        invalidFrameFacts.locals[index].liveBlocks.clear();
    }
    const auto invalidFrameDiagnostics =
        cmm::Verifier::verify(built.module, invalidFrameColoring);
    assert(std::any_of(invalidFrameDiagnostics.begin(), invalidFrameDiagnostics.end(),
        [](const cmm::Diagnostic& diagnostic) {
            return diagnostic.message.find("overlapping frame slots") != std::string::npos;
        }));

    auto misalignedFrame = integerMemoryPlan;
    auto& misalignedFacts = misalignedFrame.analysis.functions.front();
    misalignedFacts.stackSize = 16;
    misalignedFacts.locals.front().storage = cmm::StorageKind::Stack;
    misalignedFacts.locals.front().offset = 1;
    misalignedFacts.locals.front().size = 8;
    misalignedFacts.locals.front().alignment = 8;
    const auto misalignedDiagnostics = cmm::Verifier::verify(built.module, misalignedFrame);
    assert(std::any_of(misalignedDiagnostics.begin(), misalignedDiagnostics.end(),
        [](const cmm::Diagnostic& diagnostic) {
            return diagnostic.message.find("does not satisfy its required alignment") !=
                   std::string::npos;
        }));

    mir::Module uninitializedModule;
    mir::Function uninitializedFunction;
    uninitializedFunction.name = "uninitialized";
    uninitializedFunction.returnType = {ir::TypeKind::Int, "int"};
    uninitializedFunction.locals.push_back(
        {1, "missing", {ir::TypeKind::Int, "int"}, false, true, ir::InvalidSymbol});
    uninitializedFunction.nextLocal = 2;
    mir::BasicBlock uninitializedEntry;
    uninitializedEntry.id = 1;
    uninitializedEntry.name = "entry";
    uninitializedEntry.terminator.kind = mir::TerminatorKind::Return;
    uninitializedEntry.terminator.returnValue = 1;
    uninitializedFunction.blocks.push_back(uninitializedEntry);
    uninitializedModule.functions.push_back(uninitializedFunction);
    assert(mir::Verifier::verify(uninitializedModule).empty());
    auto rejectedMemoryPlan = cmm::Pipeline::run(uninitializedModule);
    assert(!rejectedMemoryPlan.ok());
    assert(!rejectedMemoryPlan.analysis.diagnostics.empty());

    mir::Module uninitializedStorageModule;
    mir::Function uninitializedStorageFunction;
    uninitializedStorageFunction.name = "uninitialized_storage";
    uninitializedStorageFunction.returnType = {ir::TypeKind::Int, "int"};
    uninitializedStorageFunction.locals = {
        {1, "slot", {ir::TypeKind::Pointer, "ptr"}, false, true,
         ir::InvalidSymbol, true, ir::Opcode::Allocate},
        {2, "loaded", {ir::TypeKind::Int, "int"}, false, true,
         ir::InvalidSymbol, false, ir::Opcode::Load}
    };
    uninitializedStorageFunction.nextLocal = 3;
    mir::BasicBlock uninitializedStorageEntry;
    uninitializedStorageEntry.id = 1;
    uninitializedStorageEntry.name = "entry";
    mir::Statement allocate;
    allocate.kind = mir::StatementKind::Assign;
    allocate.destination = 1;
    allocate.sourceOpcode = ir::Opcode::Allocate;
    allocate.type = {ir::TypeKind::Pointer, "ptr"};
    uninitializedStorageEntry.statements.push_back(allocate);
    mir::Statement load;
    load.kind = mir::StatementKind::Assign;
    load.destination = 2;
    load.sourceOpcode = ir::Opcode::Load;
    load.operands = {1};
    load.type = {ir::TypeKind::Int, "int"};
    uninitializedStorageEntry.statements.push_back(load);
    uninitializedStorageEntry.terminator.kind = mir::TerminatorKind::Return;
    uninitializedStorageEntry.terminator.returnValue = 2;
    uninitializedStorageFunction.blocks.push_back(uninitializedStorageEntry);
    uninitializedStorageModule.functions.push_back(uninitializedStorageFunction);
    assert(mir::Verifier::verify(uninitializedStorageModule).empty());
    auto rejectedStoragePlan = cmm::Pipeline::run(uninitializedStorageModule);
    assert(!rejectedStoragePlan.ok());
    assert(std::any_of(rejectedStoragePlan.analysis.diagnostics.begin(),
                       rejectedStoragePlan.analysis.diagnostics.end(),
                       [](const cmm::Diagnostic& diagnostic) {
                           return diagnostic.message.find("before initialization") != std::string::npos;
                       }));

    mir::Module ownedModule;
    mir::Function ownedFunction;
    ownedFunction.name = "owned_lifetime";
    ownedFunction.returnType = {ir::TypeKind::Void, "void"};
    ownedFunction.locals.push_back(
        {1, "items", {ir::TypeKind::Array, "Array<Int>"}, false, true, ir::InvalidSymbol});
    ownedFunction.nextLocal = 2;
    mir::BasicBlock ownedEntry;
    ownedEntry.id = 1;
    ownedEntry.name = "entry";
    mir::Statement stringValue;
    stringValue.kind = mir::StatementKind::Assign;
    stringValue.destination = 1;
    stringValue.sourceOpcode = ir::Opcode::ArrayConstruct;
    stringValue.type = {ir::TypeKind::Array, "Array<Int>"};
    stringValue.operation = "array";
    ownedEntry.statements.push_back(stringValue);
    mir::Statement consume;
    consume.kind = mir::StatementKind::Evaluate;
    consume.sourceOpcode = ir::Opcode::Call;
    consume.operands = {1};
    consume.sideEffect = true;
    consume.mayTrap = true;
    ownedEntry.statements.push_back(consume);
    ownedEntry.terminator.kind = mir::TerminatorKind::Return;
    ownedFunction.blocks.push_back(ownedEntry);
    ownedModule.functions.push_back(ownedFunction);
    auto ownedPlan = cmm::Pipeline::run(ownedModule);
    assert(ownedPlan.ok());
    assert(ownedPlan.operations.size() == 2);
    assert(ownedPlan.operations[0].kind == cmm::InternalOperationKind::Initialize);
    assert(ownedPlan.operations[1].kind == cmm::InternalOperationKind::Release);

    ir::Module runtimeLoweringIR;
    ir::Function runtimeLoweringFunction;
    runtimeLoweringFunction.name = "owned_runtime_lowering";
    runtimeLoweringFunction.returnType = {ir::TypeKind::Void, "void"};
    ir::BasicBlock runtimeLoweringEntry;
    runtimeLoweringEntry.id = 1;
    runtimeLoweringEntry.name = "entry";
    ir::Instruction runtimeArray;
    runtimeArray.opcode = ir::Opcode::ArrayConstruct;
    runtimeArray.result = 1;
    runtimeArray.type = {ir::TypeKind::Array, "Array<Int>"};
    runtimeLoweringEntry.instructions.push_back(runtimeArray);
    runtimeLoweringEntry.terminator.kind = ir::Terminator::Kind::Return;
    runtimeLoweringFunction.blocks.push_back(runtimeLoweringEntry);
    runtimeLoweringIR.functions.push_back(runtimeLoweringFunction);

    auto runtimeMIR = mir::Construction::run(runtimeLoweringIR);
    assert(runtimeMIR.ok());
    auto runtimePlan = cmm::Pipeline::run(runtimeMIR.module);
    assert(runtimePlan.ok());
    auto runtimeLowered = cmm::Lowering::apply(runtimeMIR.module, runtimePlan,
                                                runtimeLoweringIR);
    assert(runtimeLowered.ok());
    auto runtimeDeclaration = std::find_if(
        runtimeLoweringIR.functions.begin(), runtimeLoweringIR.functions.end(),
        [](const ir::Function& item) { return item.name == "__argon_release"; });
    assert(runtimeDeclaration != runtimeLoweringIR.functions.end());
    assert(runtimeDeclaration->external);
    assert(runtimeDeclaration->symbol != ir::InvalidSymbol);
    const auto& loweredInstructions = runtimeLoweringIR.functions.front().blocks.front().instructions;
    auto runtimeCall = std::find_if(loweredInstructions.begin(), loweredInstructions.end(),
        [](const ir::Instruction& item) {
            return item.opcode == ir::Opcode::Call && item.text == "__argon_release";
        });
    assert(runtimeCall != loweredInstructions.end());
    assert(runtimeCall->symbol == runtimeDeclaration->symbol);
    assert(std::none_of(loweredInstructions.begin(), loweredInstructions.end(),
        [](const ir::Instruction& item) { return item.opcode == ir::Opcode::Load; }));

    ir::Module escapingStorageIR;
    semantic::SymbolInfo escapingStorageSymbol;
    escapingStorageSymbol.id = 10;
    escapingStorageSymbol.kind = semantic::SymbolKind::Variable;
    escapingStorageSymbol.name = "escaped";
    escapingStorageSymbol.declaredType = "String";
    escapingStorageIR.symbols.push_back(escapingStorageSymbol);
    ir::Function escapingStorageFunction;
    escapingStorageFunction.name = "return_storage";
    escapingStorageFunction.returnType = {ir::TypeKind::Pointer, "ptr"};
    ir::BasicBlock escapingStorageEntry;
    escapingStorageEntry.id = 1;
    escapingStorageEntry.name = "entry";
    ir::Instruction escapingAllocation;
    escapingAllocation.opcode = ir::Opcode::Allocate;
    escapingAllocation.result = 1;
    escapingAllocation.type = {ir::TypeKind::Pointer, "ptr"};
    escapingAllocation.text = "escaped";
    escapingAllocation.symbol = 10;
    escapingStorageEntry.instructions.push_back(escapingAllocation);
    escapingStorageEntry.terminator.kind = ir::Terminator::Kind::Return;
    escapingStorageEntry.terminator.value = 1;
    escapingStorageFunction.blocks.push_back(escapingStorageEntry);
    escapingStorageIR.functions.push_back(escapingStorageFunction);

    auto escapingMIR = mir::Construction::run(escapingStorageIR);
    assert(escapingMIR.ok());
    auto escapingPlan = cmm::Pipeline::run(escapingMIR.module);
    assert(escapingPlan.ok());
    assert(escapingPlan.analysis.functions.front().locals.front().storage ==
           cmm::StorageKind::Heap);
    auto escapingLowered = cmm::Lowering::apply(escapingMIR.module, escapingPlan,
                                                 escapingStorageIR);
    assert(escapingLowered.ok());
    const auto& escapingInstructions =
        escapingStorageIR.functions.front().blocks.front().instructions;
    assert(escapingInstructions.size() == 3);
    assert(escapingInstructions[0].opcode == ir::Opcode::Constant);
    assert(escapingInstructions[1].opcode == ir::Opcode::FunctionReference);
    assert(escapingInstructions[2].opcode == ir::Opcode::Call);
    assert(escapingInstructions[2].text == "__argon_allocate");
    assert(escapingInstructions[2].result == 1);
    assert(escapingInstructions[2].operands.size() == 2);
    {
    ir::Module runtimeIR;
    runtimeIR.name = "runtime.lowering.test";
    ir::Function runtimeFunction;
    runtimeFunction.name = "runtime_user";
    runtimeFunction.returnType = {ir::TypeKind::Void, "void"};
    ir::BasicBlock runtimeEntry;
    runtimeEntry.id = 1;
    runtimeEntry.name = "entry";
    ir::Instruction arrayConstruction;
    arrayConstruction.opcode = ir::Opcode::ArrayConstruct;
    arrayConstruction.result = 1;
    arrayConstruction.type = {ir::TypeKind::Array, "Array<Int>"};
    runtimeEntry.instructions.push_back(arrayConstruction);
    ir::Instruction consumeCall;
    consumeCall.opcode = ir::Opcode::Call;
    consumeCall.type = {ir::TypeKind::Void, "void"};
    consumeCall.operands = {1};
    consumeCall.text = "consume";
    runtimeEntry.instructions.push_back(consumeCall);
    runtimeEntry.terminator.kind = ir::Terminator::Kind::Return;
    runtimeFunction.blocks.push_back(runtimeEntry);
    runtimeIR.functions.push_back(runtimeFunction);

    ir::Function consumeFunction;
    consumeFunction.name = "consume";
    consumeFunction.returnType = {ir::TypeKind::Void, "void"};
    consumeFunction.external = true;
    consumeFunction.parameters.push_back(
        {1, ir::InvalidSymbol, "value", {ir::TypeKind::Pointer, "ptr"}});
    runtimeIR.functions.push_back(consumeFunction);

    auto runtimeMIR = mir::Construction::run(runtimeIR);
    assert(runtimeMIR.ok());
    auto runtimePlan = cmm::Pipeline::run(runtimeMIR.module);
    assert(runtimePlan.ok());
    auto runtimeLowering = cmm::Lowering::apply(runtimeMIR.module, runtimePlan, runtimeIR);
    assert(runtimeLowering.ok());
    const auto runtimeDeclaration = std::find_if(runtimeIR.functions.begin(),
        runtimeIR.functions.end(), [](const ir::Function& item) {
            return item.name == "__argon_release" && item.external;
        });
    assert(runtimeDeclaration != runtimeIR.functions.end());
    const auto loweredRuntimeFunction = std::find_if(runtimeIR.functions.begin(),
        runtimeIR.functions.end(), [](const ir::Function& item) {
            return item.name == "runtime_user";
        });
    assert(loweredRuntimeFunction != runtimeIR.functions.end());
    assert(loweredRuntimeFunction->blocks.front().instructions.size() == 3);
    assert(loweredRuntimeFunction->blocks.front().instructions.back().text == "__argon_release");
    }
    ir::Module heapIR;
    ir::Function heapFunction;
    heapFunction.name = "return_allocated_slot";
    heapFunction.returnType = {ir::TypeKind::Pointer, "ptr"};
    ir::BasicBlock heapEntry;
    heapEntry.id = 1;
    heapEntry.name = "entry";
    ir::Instruction heapAllocate;
    heapAllocate.opcode = ir::Opcode::Allocate;
    heapAllocate.result = 1;
    heapAllocate.type = {ir::TypeKind::Pointer, "ptr"};
    heapEntry.instructions.push_back(heapAllocate);
    heapEntry.terminator.kind = ir::Terminator::Kind::Return;
    heapEntry.terminator.value = 1;
    heapFunction.blocks.push_back(heapEntry);
    heapIR.functions.push_back(heapFunction);

    auto heapMIR = mir::Construction::run(heapIR);
    assert(heapMIR.ok());
    auto heapPlan = cmm::Pipeline::run(heapMIR.module);
    assert(heapPlan.ok());
    assert(heapPlan.analysis.functions.front().locals.front().storage == cmm::StorageKind::Heap);
    auto heapLowering = cmm::Lowering::apply(heapMIR.module, heapPlan, heapIR);
    assert(heapLowering.ok());
    const auto heapFunctionIR = std::find_if(heapIR.functions.begin(), heapIR.functions.end(),
        [](const ir::Function& item) { return item.name == "return_allocated_slot"; });
    assert(heapFunctionIR != heapIR.functions.end());
    assert(heapFunctionIR->blocks.front().instructions.size() == 3);
    assert(heapFunctionIR->blocks.front().instructions.back().text == "__argon_allocate");
    ir::Module aggregateHeapIR;
    semantic::SymbolInfo boxSymbol;
    boxSymbol.id = 1;
    boxSymbol.kind = semantic::SymbolKind::Variable;
    boxSymbol.name = "box";
    boxSymbol.declaredType = "Box";
    aggregateHeapIR.symbols.push_back(boxSymbol);
    semantic::SymbolInfo boxTypeSymbol;
    boxTypeSymbol.id = 2;
    boxTypeSymbol.kind = semantic::SymbolKind::Type;
    boxTypeSymbol.name = "Box";
    boxTypeSymbol.declaredType = "Box";
    aggregateHeapIR.symbols.push_back(boxTypeSymbol);
    ir::TypeDeclaration boxType;
    boxType.symbol = 2;
    boxType.name = "Box";
    boxType.kind = "struct";
    ir::TypeMember boxName;
    boxName.name = "name";
    boxName.type = {ir::TypeKind::String, "String"};
    boxType.members.push_back(boxName);
    aggregateHeapIR.types.push_back(boxType);

    ir::Function aggregateHeapFunction;
    aggregateHeapFunction.name = "return_box";
    aggregateHeapFunction.returnType = {ir::TypeKind::Pointer, "ptr"};
    ir::BasicBlock aggregateHeapEntry;
    aggregateHeapEntry.id = 1;
    aggregateHeapEntry.name = "entry";
    ir::Instruction aggregateAllocate;
    aggregateAllocate.opcode = ir::Opcode::Allocate;
    aggregateAllocate.result = 1;
    aggregateAllocate.type = {ir::TypeKind::Pointer, "ptr"};
    aggregateAllocate.symbol = 1;
    aggregateHeapEntry.instructions.push_back(aggregateAllocate);
    aggregateHeapEntry.terminator.kind = ir::Terminator::Kind::Return;
    aggregateHeapEntry.terminator.value = 1;
    aggregateHeapFunction.blocks.push_back(aggregateHeapEntry);
    aggregateHeapIR.functions.push_back(aggregateHeapFunction);

    auto aggregateHeapMIR = mir::Construction::run(aggregateHeapIR);
    assert(aggregateHeapMIR.ok());
    auto aggregateHeapPlan = cmm::Pipeline::run(aggregateHeapMIR.module);
    assert(aggregateHeapPlan.ok());
    assert(aggregateHeapPlan.analysis.functions.front().locals.front().needsDrop);
    auto aggregateHeapLowering =
        cmm::Lowering::apply(aggregateHeapMIR.module, aggregateHeapPlan, aggregateHeapIR);
    assert(aggregateHeapLowering.ok());
    const auto generatedDrop = std::find_if(aggregateHeapIR.functions.begin(),
        aggregateHeapIR.functions.end(), [](const ir::Function& item) {
            return item.name == "__argon_drop_Box";
        });
    assert(generatedDrop != aggregateHeapIR.functions.end());
    assert(generatedDrop->blocks.front().instructions.size() == 2);
    assert(generatedDrop->blocks.front().instructions[0].opcode == ir::Opcode::Load);
    assert(generatedDrop->blocks.front().instructions[1].text == "__argon_release");
    mir::Module borrowedEscapeModule;
    mir::Function borrowedEscapeFunction;
    borrowedEscapeFunction.name = "return_borrowed_pointer";
    borrowedEscapeFunction.returnType = {ir::TypeKind::Pointer, "ptr"};
    mir::LocalDecl borrowedParameter;
    borrowedParameter.id = 1;
    borrowedParameter.name = "borrowed";
    borrowedParameter.type = {ir::TypeKind::Pointer, "ptr"};
    borrowedParameter.argument = true;
    borrowedEscapeFunction.locals.push_back(borrowedParameter);
    borrowedEscapeFunction.nextLocal = 2;
    borrowedEscapeFunction.arguments.push_back(1);
    mir::BasicBlock borrowedEntry;
    borrowedEntry.id = 1;
    borrowedEntry.name = "entry";
    borrowedEntry.terminator.kind = mir::TerminatorKind::Return;
    borrowedEntry.terminator.returnValue = 1;
    borrowedEscapeFunction.blocks.push_back(borrowedEntry);
    borrowedEscapeModule.functions.push_back(borrowedEscapeFunction);
    auto borrowedEscapePlan = cmm::Pipeline::run(borrowedEscapeModule);
    assert(!borrowedEscapePlan.ok());
    assert(std::any_of(borrowedEscapePlan.diagnostics.begin(),
        borrowedEscapePlan.diagnostics.end(), [](const cmm::Diagnostic& diagnostic) {
            return diagnostic.message.find("borrowed value escapes") != std::string::npos;
        }));

    // Borrowed pointer arguments must also be rejected when stored into
    // escaping object storage, not only when directly returned.
    auto storedBorrowModule = borrowedEscapeModule;
    auto& storedBorrowFunction = storedBorrowModule.functions.front();
    storedBorrowFunction.name = "store_borrowed_pointer";
    mir::LocalDecl objectLocal;
    objectLocal.id = 2;
    objectLocal.name = "object";
    objectLocal.type = {ir::TypeKind::Pointer, "ptr"};
    objectLocal.originOpcode = ir::Opcode::Constant;
    storedBorrowFunction.locals.push_back(objectLocal);
    storedBorrowFunction.nextLocal = 3;
    auto& storedBorrowBlock = storedBorrowFunction.blocks.front();
    storedBorrowBlock.terminator.kind = mir::TerminatorKind::Unreachable;
    storedBorrowBlock.terminator.returnValue = mir::InvalidLocal;
    mir::Statement storeBorrow;
    storeBorrow.kind = mir::StatementKind::Evaluate;
    storeBorrow.sourceOpcode = ir::Opcode::Store;
    storeBorrow.operands = {2, 1};
    storeBorrow.sideEffect = true;
    storedBorrowBlock.statements.push_back(storeBorrow);
    const auto storedBorrowPlan = cmm::Pipeline::run(storedBorrowModule);
    assert(!storedBorrowPlan.ok());
    assert(std::any_of(storedBorrowPlan.diagnostics.begin(),
        storedBorrowPlan.diagnostics.end(), [](const cmm::Diagnostic& diagnostic) {
            return diagnostic.message.find("borrowed value escapes") != std::string::npos;
        }));

    // Every aggregate payload position is an escape boundary; checking
    // only the final operand would miss pointers in earlier tuple/array slots.
    auto aggregateBorrowModule = borrowedEscapeModule;
    auto& aggregateBorrowFunction = aggregateBorrowModule.functions.front();
    aggregateBorrowFunction.name = "aggregate_borrowed_pointer";
    mir::LocalDecl aggregateIndex;
    aggregateIndex.id = 2;
    aggregateIndex.name = "other";
    aggregateIndex.type = {ir::TypeKind::Int, "Int"};
    aggregateIndex.originOpcode = ir::Opcode::Constant;
    aggregateBorrowFunction.locals.push_back(aggregateIndex);
    aggregateBorrowFunction.nextLocal = 3;
    auto& aggregateBorrowBlock = aggregateBorrowFunction.blocks.front();
    aggregateBorrowBlock.terminator.kind = mir::TerminatorKind::Unreachable;
    aggregateBorrowBlock.terminator.returnValue = mir::InvalidLocal;
    mir::Statement aggregateConstruction;
    aggregateConstruction.kind = mir::StatementKind::Evaluate;
    aggregateConstruction.sourceOpcode = ir::Opcode::ArrayConstruct;
    aggregateConstruction.operands = {1, 2};
    aggregateConstruction.sideEffect = true;
    aggregateBorrowBlock.statements.push_back(aggregateConstruction);
    const auto aggregateBorrowPlan = cmm::Pipeline::run(aggregateBorrowModule);
    assert(!aggregateBorrowPlan.ok());
    assert(std::any_of(aggregateBorrowPlan.diagnostics.begin(),
        aggregateBorrowPlan.diagnostics.end(), [](const cmm::Diagnostic& diagnostic) {
            return diagnostic.message.find("borrowed value escapes") != std::string::npos;
        }));

    // A known synchronous callee may borrow a pointer, but if its
    // parameter escapes by return the caller's parameter must be promoted
    // through the interprocedural escape fixed point as well.
    auto propagatedBorrowModule = borrowedEscapeModule;
    mir::Function forwardingCaller;
    forwardingCaller.name = "forward_borrowed_pointer";
    forwardingCaller.returnType = {ir::TypeKind::Void, "void"};
    mir::LocalDecl forwardedParameter;
    forwardedParameter.id = 1;
    forwardedParameter.name = "borrowed";
    forwardedParameter.type = {ir::TypeKind::Pointer, "ptr"};
    forwardedParameter.argument = true;
    forwardingCaller.locals.push_back(forwardedParameter);
    forwardingCaller.nextLocal = 2;
    forwardingCaller.arguments.push_back(1);
    mir::BasicBlock forwardingEntry;
    forwardingEntry.id = 1;
    forwardingEntry.name = "entry";
    mir::Statement forwardingCall;
    forwardingCall.kind = mir::StatementKind::Evaluate;
    forwardingCall.sourceOpcode = ir::Opcode::Call;
    forwardingCall.operation = "return_borrowed_pointer";
    forwardingCall.operands = {1};
    forwardingCall.sideEffect = true;
    forwardingEntry.statements.push_back(forwardingCall);
    forwardingEntry.terminator.kind = mir::TerminatorKind::Unreachable;
    forwardingCaller.blocks.push_back(forwardingEntry);
    propagatedBorrowModule.functions.insert(
        propagatedBorrowModule.functions.begin(), forwardingCaller);
    const auto propagatedBorrowPlan = cmm::Pipeline::run(propagatedBorrowModule);
    assert(!propagatedBorrowPlan.ok());
    assert(propagatedBorrowPlan.analysis.functions.size() == 2);
    assert(propagatedBorrowPlan.analysis.functions.front().locals.front().borrowedEscape);
    assert(propagatedBorrowPlan.analysis.functions.front().locals.front().escape ==
           cmm::EscapeKind::Return);

    // Passing a borrowed pointer to an unresolved/unknown callee is also an
    // escape boundary and must fail conservatively.
    auto calledBorrowModule = borrowedEscapeModule;
    auto& calledBorrowFunction = calledBorrowModule.functions.front();
    calledBorrowFunction.name = "call_with_borrowed_pointer";
    auto& calledBorrowBlock = calledBorrowFunction.blocks.front();
    calledBorrowBlock.terminator.kind = mir::TerminatorKind::Unreachable;
    calledBorrowBlock.terminator.returnValue = mir::InvalidLocal;
    mir::Statement storageInvalidatingCall;
    storageInvalidatingCall.kind = mir::StatementKind::Evaluate;
    storageInvalidatingCall.sourceOpcode = ir::Opcode::Call;
    storageInvalidatingCall.operation = "external_unknown";
    storageInvalidatingCall.operands = {1};
    storageInvalidatingCall.sideEffect = true;
    calledBorrowBlock.statements.push_back(storageInvalidatingCall);
    const auto calledBorrowPlan = cmm::Pipeline::run(calledBorrowModule);
    assert(!calledBorrowPlan.ok());
    assert(std::any_of(calledBorrowPlan.diagnostics.begin(),
        calledBorrowPlan.diagnostics.end(), [](const cmm::Diagnostic& diagnostic) {
            return diagnostic.message.find("borrowed value escapes") != std::string::npos;
        }));

    // Unreachable return paths must not turn an otherwise local owner into
    // an escaping value (and must not force heap storage or a false borrow error).
    mir::Module unreachableEscapeModule;
    mir::Function unreachableEscapeFunction;
    unreachableEscapeFunction.name = "unreachable_escape";
    unreachableEscapeFunction.returnType = {ir::TypeKind::Void, "void"};
    mir::LocalDecl unreachableOwned;
    unreachableOwned.id = 1;
    unreachableOwned.name = "local_string";
    unreachableOwned.type = {ir::TypeKind::String, "String"};
    unreachableOwned.originOpcode = ir::Opcode::Constant;
    unreachableEscapeFunction.locals.push_back(unreachableOwned);
    unreachableEscapeFunction.nextLocal = 2;
    mir::BasicBlock reachableExit;
    reachableExit.id = 1;
    reachableExit.name = "entry";
    reachableExit.terminator.kind = mir::TerminatorKind::Unreachable;
    mir::BasicBlock deadReturn;
    deadReturn.id = 2;
    deadReturn.name = "dead_return";
    deadReturn.terminator.kind = mir::TerminatorKind::Return;
    deadReturn.terminator.returnValue = 1;
    unreachableEscapeFunction.blocks = {reachableExit, deadReturn};
    unreachableEscapeModule.functions.push_back(unreachableEscapeFunction);
    cmm::AnalysisResult unreachableEscapeFacts;
    cmm::OwnershipAnalysis::run(unreachableEscapeModule, unreachableEscapeFacts);
    cmm::LifetimeAnalysis::run(unreachableEscapeModule, unreachableEscapeFacts);
    cmm::EscapeAnalysis::run(unreachableEscapeModule, unreachableEscapeFacts);
    cmm::BorrowAnalysis::run(unreachableEscapeModule, unreachableEscapeFacts);
    assert(unreachableEscapeFacts.functions.size() == 1);
    assert(unreachableEscapeFacts.functions.front().locals.front().escape ==
           cmm::EscapeKind::None);
    assert(!unreachableEscapeFacts.functions.front().locals.front().borrowedEscape);
    assert(unreachableEscapeFacts.functions.front().locals.front().liveBlocks.empty());

    // The verifier must agree with escape analysis: a borrowed pointer
    // returned only from an unreachable block is not an escaping path.
    mir::Module unreachableBorrowReturnModule;
    mir::Function unreachableBorrowReturnFunction;
    unreachableBorrowReturnFunction.name = "unreachable_borrow_return";
    unreachableBorrowReturnFunction.returnType = {ir::TypeKind::Pointer, "ptr"};
    mir::LocalDecl unreachablePointer;
    unreachablePointer.id = 1;
    unreachablePointer.name = "borrowed_pointer";
    unreachablePointer.type = {ir::TypeKind::Pointer, "ptr"};
    unreachablePointer.argument = true;
    unreachableBorrowReturnFunction.locals.push_back(unreachablePointer);
    unreachableBorrowReturnFunction.arguments.push_back(1);
    unreachableBorrowReturnFunction.nextLocal = 2;
    mir::BasicBlock pointerEntry;
    pointerEntry.id = 1;
    pointerEntry.name = "entry";
    pointerEntry.terminator.kind = mir::TerminatorKind::Unreachable;
    mir::BasicBlock deadPointerReturn;
    deadPointerReturn.id = 2;
    deadPointerReturn.name = "dead_pointer_return";
    deadPointerReturn.terminator.kind = mir::TerminatorKind::Return;
    deadPointerReturn.terminator.returnValue = 1;
    unreachableBorrowReturnFunction.blocks = {pointerEntry, deadPointerReturn};
    unreachableBorrowReturnModule.functions.push_back(unreachableBorrowReturnFunction);
    const auto unreachableBorrowReturnPlan =
        cmm::Pipeline::run(unreachableBorrowReturnModule);
    assert(unreachableBorrowReturnPlan.ok());

    auto malformed = built.module;
    malformed.functions.front().blocks.front().terminator.target = 999;
    malformed.functions.front().blocks.front().terminator.kind = mir::TerminatorKind::Goto;
    assert(!mir::Verifier::verify(malformed).empty());

    malformed = built.module;
    malformed.functions.front().arguments.push_back(malformed.functions.front().arguments.front());
    assert(!mir::Verifier::verify(malformed).empty());

    malformed = built.module;
    malformed.functions.front().nextLocal += 1;
    assert(!mir::Verifier::verify(malformed).empty());

    ir::Module unterminatedSource;
    ir::Function unterminatedFunction;
    unterminatedFunction.name = "unterminated";
    ir::BasicBlock unterminatedBlock;
    unterminatedBlock.id = 1;
    unterminatedBlock.name = "entry";
    unterminatedFunction.blocks.push_back(unterminatedBlock);
    unterminatedSource.functions.push_back(unterminatedFunction);
    assert(!mir::Construction::run(unterminatedSource).ok());
}
