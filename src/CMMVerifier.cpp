#include "argonc/cmm/CMM.hpp"

#include <algorithm>
#include <unordered_set>

namespace argonc::cmm {

std::vector<Diagnostic> Verifier::verify(const mir::Module& module, const Plan& plan) {
    std::vector<Diagnostic> diagnostics;
    auto report = [&](const std::string& message, const std::string& function,
                      mir::BlockId block = mir::InvalidBlock,
                      mir::LocalId local = mir::InvalidLocal) {
        diagnostics.push_back({message, function, block, local});
    };

    for (const auto& error : mir::Verifier::verify(module))
        report("invalid MIR input: " + error.message, error.function, error.block, error.local);

    if (plan.analysis.functions.size() != module.functions.size()) {
        report("CMM analysis does not cover every MIR function", {});
        return diagnostics;
    }

    for (std::size_t f = 0; f < module.functions.size(); ++f) {
        const auto& function = module.functions[f];
        const auto& facts = plan.analysis.functions[f];
        if (facts.name != function.name || facts.locals.size() != function.locals.size()) {
            report("CMM local facts do not match the MIR function", function.name);
            continue;
        }

        // Raw pointer parameters have borrowed semantics in the current MIR
        // ABI. Reject direct returns independently of dataflow annotations,
        // but only on reachable paths: dead blocks cannot create an escape.
        const auto controlFlow = mir::DataflowAnalysis::run(function);
        const std::unordered_set<mir::BlockId> reachable(
            controlFlow.reachableBlocks.begin(), controlFlow.reachableBlocks.end());
        for (const auto& local : function.locals) {
            if (!local.argument || local.type.kind != ir::TypeKind::Pointer) continue;
            for (const auto& block : function.blocks) {
                if (!reachable.count(block.id)) continue;
                if (block.terminator.kind == mir::TerminatorKind::Return &&
                    block.terminator.returnValue == local.id) {
                    report("borrowed value escapes its proven lifetime",
                           function.name, block.id, local.id);
                    break;
                }
            }
        }

        for (const auto& local : function.locals) {
            if (!local.id || static_cast<std::size_t>(local.id) > facts.locals.size()) {
                report("CMM plan references an invalid local declaration", function.name,
                       mir::InvalidBlock, local.id);
                continue;
            }
            const auto& item = facts.locals[static_cast<std::size_t>(local.id - 1)];
            if (item.local != local.id) {
                report("CMM local fact ID does not match its MIR declaration", function.name,
                       mir::InvalidBlock, local.id);
                continue;
            }
            if (!item.alignment || (item.alignment & (item.alignment - 1)) != 0)
                report("CMM local alignment must be a nonzero power of two", function.name,
                       mir::InvalidBlock, local.id);
            if (!item.size)
                report("CMM local has a zero-sized storage layout", function.name,
                       mir::InvalidBlock, local.id);
            if (item.borrowedEscape && item.escape != EscapeKind::None)
                report("borrowed value escapes its proven lifetime", function.name,
                       mir::InvalidBlock, local.id);

            if (item.storage == StorageKind::Stack) {
                if (item.offset == static_cast<std::size_t>(-1) ||
                    item.offset > facts.stackSize ||
                    item.size > facts.stackSize - item.offset)
                    report("stack local lies outside its planned frame", function.name,
                           mir::InvalidBlock, local.id);
            } else if (item.storage == StorageKind::AsyncFrame) {
                if (item.offset == static_cast<std::size_t>(-1) ||
                    item.offset > facts.asyncFrameSize ||
                    item.size > facts.asyncFrameSize - item.offset)
                    report("async local lies outside its planned frame", function.name,
                           mir::InvalidBlock, local.id);
            } else if (item.offset != static_cast<std::size_t>(-1)) {
                report("register or heap local unexpectedly has a frame offset", function.name,
                       mir::InvalidBlock, local.id);
            }
            if ((item.storage == StorageKind::Stack ||
                 item.storage == StorageKind::AsyncFrame) &&
                item.offset != static_cast<std::size_t>(-1) && item.alignment &&
                item.offset % item.alignment != 0)
                report("frame local offset does not satisfy its required alignment",
                       function.name, mir::InvalidBlock, local.id);
            if (item.storage == StorageKind::AsyncFrame && !function.isAsync)
                report("non-async function local is assigned to an async frame", function.name,
                       mir::InvalidBlock, local.id);
            if (item.storage == StorageKind::Stack && item.escape != EscapeKind::None &&
                local.storageAddress)
                report("escaping address remains in stack storage", function.name,
                       mir::InvalidBlock, local.id);
        }

        // Independently validate frame-slot coloring. Byte ranges may overlap
        // only when both locals have known, disjoint live-block sets.
        for (std::size_t leftIndex = 0; leftIndex < function.locals.size(); ++leftIndex) {
            const auto& leftLocal = function.locals[leftIndex];
            if (!leftLocal.id || static_cast<std::size_t>(leftLocal.id) > facts.locals.size())
                continue;
            const auto& left = facts.locals[static_cast<std::size_t>(leftLocal.id - 1)];
            if (left.offset == static_cast<std::size_t>(-1) ||
                (left.storage != StorageKind::Stack &&
                 left.storage != StorageKind::AsyncFrame)) continue;
            for (std::size_t rightIndex = leftIndex + 1;
                 rightIndex < function.locals.size(); ++rightIndex) {
                const auto& rightLocal = function.locals[rightIndex];
                if (!rightLocal.id ||
                    static_cast<std::size_t>(rightLocal.id) > facts.locals.size()) continue;
                const auto& right = facts.locals[static_cast<std::size_t>(rightLocal.id - 1)];
                if (left.storage != right.storage ||
                    right.offset == static_cast<std::size_t>(-1)) continue;
                const bool overlapsBytes = left.offset <= right.offset
                    ? right.offset - left.offset < left.size
                    : left.offset - right.offset < right.size;
                if (!overlapsBytes) continue;
                bool overlapsLifetime = left.liveBlocks.empty() || right.liveBlocks.empty();
                if (!overlapsLifetime) {
                    for (const auto block : left.liveBlocks) {
                        if (std::find(right.liveBlocks.begin(), right.liveBlocks.end(), block) !=
                            right.liveBlocks.end()) {
                            overlapsLifetime = true;
                            break;
                        }
                    }
                }
                if (overlapsLifetime)
                    report("overlapping frame slots have overlapping or unknown local lifetimes",
                           function.name, mir::InvalidBlock, rightLocal.id);
            }
        }
    }

    std::unordered_set<std::string> operationKeys;
    for (const auto& operation : plan.operations) {
        auto function = std::find_if(module.functions.begin(), module.functions.end(),
            [&](const mir::Function& item) { return item.name == operation.function; });
        if (function == module.functions.end()) {
            report("internal operation references an unknown function", operation.function,
                   operation.block, operation.local);
            continue;
        }
        const auto* block = function->block(operation.block);
        if (!block || operation.statementIndex > block->statements.size()) {
            report("internal operation references an invalid MIR position", operation.function,
                   operation.block, operation.local);
            continue;
        }
        if (operation.edgeTarget != mir::InvalidBlock) {
            const bool validEdgeTarget =
                (block->terminator.kind == mir::TerminatorKind::Goto ||
                 block->terminator.kind == mir::TerminatorKind::Call)
                    ? block->terminator.target == operation.edgeTarget
                    : block->terminator.kind == mir::TerminatorKind::Switch &&
                      (block->terminator.target == operation.edgeTarget ||
                       block->terminator.otherwise == operation.edgeTarget ||
                       std::any_of(block->terminator.targets.begin(),
                           block->terminator.targets.end(), [&](const mir::SwitchTarget& target) {
                               return target.target == operation.edgeTarget;
                           }));
            if (operation.kind != InternalOperationKind::Release || !validEdgeTarget)
                report("internal operation references an invalid cleanup edge",
                       operation.function, operation.block, operation.local);
        }
        const auto* operationLocal = function->local(operation.local);
        if (!operationLocal) {
            report("internal operation references an unknown local", operation.function,
                   operation.block, operation.local);
            continue;
        }
        if (operation.kind == InternalOperationKind::Transfer) {
            bool validTransfer = false;
            if (operation.statementIndex < block->statements.size()) {
                const auto& statement = block->statements[operation.statementIndex];
                const auto* destination = statement.operands.empty()
                    ? nullptr : function->local(statement.operands.front());
                const bool freshValue =
                    (operationLocal->originOpcode == ir::Opcode::Binary &&
                     operationLocal->type.kind == ir::TypeKind::String) ||
                    operationLocal->originOpcode == ir::Opcode::ArrayConstruct ||
                    operationLocal->originOpcode == ir::Opcode::EnumConstruct ||
                    operationLocal->originOpcode == ir::Opcode::TaskConstruct;
                const auto flow = mir::DataflowAnalysis::run(*function);
                const std::unordered_set<mir::BlockId> reachable(
                    flow.reachableBlocks.begin(), flow.reachableBlocks.end());
                std::size_t reachableUses = 0;
                for (const auto& candidate : function->blocks) {
                    if (!reachable.count(candidate.id)) continue;
                    for (const auto& use : candidate.statements)
                        reachableUses += static_cast<std::size_t>(std::count(
                            use.operands.begin(), use.operands.end(), operation.local));
                    reachableUses += candidate.terminator.condition == operation.local;
                    reachableUses += candidate.terminator.returnValue == operation.local;
                    reachableUses += static_cast<std::size_t>(std::count(
                        candidate.terminator.callArguments.begin(),
                        candidate.terminator.callArguments.end(), operation.local));
                }
                validTransfer = flow.ok() &&
                    statement.sourceOpcode == ir::Opcode::Store &&
                    statement.sourceIndex == operation.sourceInstructionIndex &&
                    statement.operands.size() == 2 &&
                    statement.operands.back() == operation.local &&
                    destination && destination->storageAddress &&
                    !operationLocal->argument && !operationLocal->storageAddress &&
                    freshValue && reachableUses == 1;
            }
            if (!validTransfer)
                report("ownership transfer is not a unique-use fresh value stored into local storage",
                       operation.function, operation.block, operation.local);
        }
        const auto facts = std::find_if(plan.analysis.functions.begin(),
                                        plan.analysis.functions.end(),
            [&](const FunctionFacts& item) { return item.name == operation.function; });
        if (facts != plan.analysis.functions.end()) {
            const auto& localFacts = facts->locals[static_cast<std::size_t>(operation.local - 1)];
            const bool ownershipOperation =
                operation.kind == InternalOperationKind::Initialize ||
                operation.kind == InternalOperationKind::Destroy ||
                operation.kind == InternalOperationKind::Retain ||
                operation.kind == InternalOperationKind::Release ||
                operation.kind == InternalOperationKind::ReleaseReplacedValue ||
                operation.kind == InternalOperationKind::Transfer;
            if (ownershipOperation && localFacts.ownership != OwnershipKind::Owned)
                report("ownership operation targets a non-owned local", operation.function,
                       operation.block, operation.local);
            const bool storageOperation =
                operation.kind == InternalOperationKind::StorageLive ||
                operation.kind == InternalOperationKind::StorageDead;
            if (storageOperation && localFacts.storage != StorageKind::Stack &&
                localFacts.storage != StorageKind::AsyncFrame)
                report("storage boundary targets a local without frame storage",
                       operation.function, operation.block, operation.local);
        }
        const std::string key = operation.function + ":" + std::to_string(operation.block) + ":" +
            std::to_string(operation.statementIndex) + ":" + std::to_string(operation.local) + ":" +
            std::to_string(static_cast<int>(operation.kind)) + ":" +
            std::to_string(operation.edgeTarget);
        if (!operationKeys.insert(key).second)
            report("duplicate compiler-managed internal operation", operation.function,
                   operation.block, operation.local);
    }

    if (!plan.analysis.diagnostics.empty()) {
        for (const auto& error : plan.analysis.diagnostics)
            report(error.message, error.function, error.block, error.local);
    }
    if (!plan.diagnostics.empty()) {
        for (const auto& error : plan.diagnostics)
            report(error.message, error.function, error.block, error.local);
    }
    return diagnostics;
}

Plan Pipeline::run(const mir::Module& module) {
    Plan plan;
    const auto mirErrors = mir::Verifier::verify(module);
    if (!mirErrors.empty()) {
        for (const auto& error : mirErrors)
            plan.diagnostics.push_back({"invalid MIR input: " + error.message,
                                        error.function, error.block, error.local});
        return plan;
    }

    StoragePlanner::run(module, plan);
    RegisterPlanner::run(module, plan);
    StaticStoragePlanner::run(module, plan);
    AsyncStoragePlanner::run(module, plan);
    ABIStoragePlanner::run(module, plan);
    InternalOperationGenerator::run(module, plan);
    InitializationPlanner::run(module, plan);
    DestructionPlanner::run(module, plan);
    LifetimeBoundaryPlanner::run(module, plan);
    StorageReleasePlanner::run(module, plan);

    const auto errors = Verifier::verify(module, plan);
    plan.diagnostics = errors;
    return plan;
}

} // namespace argonc::cmm
