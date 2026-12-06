#include "basicc/cmm/CMM.hpp"

#include <algorithm>
#include <unordered_set>

namespace basicc::cmm {
namespace {

LocalFacts* localFacts(FunctionFacts& facts, mir::LocalId local) {
    if (!local || static_cast<std::size_t>(local) > facts.locals.size()) return nullptr;
    return &facts.locals[static_cast<std::size_t>(local - 1)];
}

void addOperation(Plan& plan, const mir::Function& function, mir::BlockId block,
                  std::size_t index, mir::LocalId local, InternalOperationKind kind) {
    if (!local) return;
    plan.operations.push_back({function.name, block, index, local, kind});
}

} // namespace

void InternalOperationGenerator::run(const mir::Module& module, Plan& plan) {
    (void)module;
    plan.operations.clear();
}

void InitializationPlanner::run(const mir::Module& module, Plan& plan) {
    for (std::size_t f = 0; f < module.functions.size(); ++f) {
        const auto& function = module.functions[f];
        if (function.external || function.blocks.empty() ||
            f >= plan.analysis.functions.size()) continue;
        auto& facts = plan.analysis.functions[f];
        const mir::BlockId entry = function.blocks.empty()
            ? mir::InvalidBlock : function.blocks.front().id;

        for (auto argument : function.arguments) {
            auto* item = localFacts(facts, argument);
            if (item && item->ownership == OwnershipKind::Owned)
                addOperation(plan, function, entry, 0, argument, InternalOperationKind::Initialize);
        }

        std::unordered_set<mir::LocalId> initializedStorage;
        for (const auto& block : function.blocks) {
            for (std::size_t i = 0; i < block.statements.size(); ++i) {
                const auto& statement = block.statements[i];
                if (statement.kind == mir::StatementKind::Assign && statement.destination) {
                    const auto* declaration = function.local(statement.destination);
                    auto* item = localFacts(facts, statement.destination);
                    if (!declaration || !item || item->ownership != OwnershipKind::Owned) continue;
                    if (declaration->storageAddress) continue;
                    const auto kind = statement.sourceOpcode == ir::Opcode::Load
                        ? InternalOperationKind::Retain : InternalOperationKind::Initialize;
                    addOperation(plan, function, block.id, i + 1, statement.destination, kind);
                }
                if (statement.sourceOpcode == ir::Opcode::Store &&
                    statement.operands.size() >= 2) {
                    const auto* destination = function.local(statement.operands[0]);
                    if (!destination || !destination->storageAddress ||
                        !initializedStorage.insert(destination->id).second) continue;
                    auto* item = localFacts(facts, destination->id);
                    if (item && item->ownership == OwnershipKind::Owned) {
                        item->storageInitialized = true;
                        addOperation(plan, function, block.id, i + 1, destination->id,
                                     InternalOperationKind::Initialize);
                    }
                }
            }
        }
    }
}

void DestructionPlanner::run(const mir::Module& module, Plan& plan) {
    for (std::size_t f = 0; f < module.functions.size(); ++f) {
        const auto& function = module.functions[f];
        if (f >= plan.analysis.functions.size() || function.external || function.blocks.empty()) continue;
        auto& facts = plan.analysis.functions[f];
        auto flow = mir::DataflowAnalysis::run(function);
        if (!flow.ok()) continue;
        std::unordered_map<mir::BlockId, std::unordered_set<mir::LocalId>> liveOut;
        for (const auto& blockFacts : flow.blocks)
            liveOut[blockFacts.block] = std::unordered_set<mir::LocalId>(
                blockFacts.liveOut.begin(), blockFacts.liveOut.end());

        for (const auto& block : function.blocks) {
            auto live = liveOut[block.id];
            if (block.terminator.condition) live.insert(block.terminator.condition);
            if (block.terminator.returnValue) live.insert(block.terminator.returnValue);
            for (auto argument : block.terminator.callArguments) live.insert(argument);
            const mir::LocalId transferred = block.terminator.kind == mir::TerminatorKind::Return
                ? block.terminator.returnValue : mir::InvalidLocal;

            for (std::size_t reverse = block.statements.size(); reverse > 0; --reverse) {
                const std::size_t index = reverse - 1;
                const auto& statement = block.statements[index];
                const auto liveAfter = live;

                if (statement.kind == mir::StatementKind::Assign && statement.destination) {
                    live.erase(statement.destination);
                    auto* item = localFacts(facts, statement.destination);
                    const auto* declaration = function.local(statement.destination);
                    if (item && declaration && item->ownership == OwnershipKind::Owned &&
                        !declaration->storageAddress && !liveAfter.count(statement.destination) &&
                        statement.destination != transferred &&
                        std::find(function.arguments.begin(), function.arguments.end(),
                                  statement.destination) == function.arguments.end()) {
                        addOperation(plan, function, block.id, index + 1,
                                     statement.destination, InternalOperationKind::Release);
                    }
                }

                for (auto operand : statement.operands) {
                    const bool wasLive = liveAfter.count(operand) != 0;
                    if (auto* item = localFacts(facts, operand)) {
                        const auto* declaration = function.local(operand);
                        if (item->ownership == OwnershipKind::Owned && declaration &&
                            !declaration->storageAddress && !wasLive &&
                            operand != transferred &&
                            std::find(function.arguments.begin(), function.arguments.end(),
                                      operand) == function.arguments.end()) {
                            const bool movedIntoStorage =
                                (statement.sourceOpcode == ir::Opcode::Store &&
                                 statement.operands.size() >= 2 &&
                                 statement.operands[1] == operand) ||
                                statement.sourceOpcode == ir::Opcode::ArrayConstruct ||
                                statement.sourceOpcode == ir::Opcode::EnumConstruct ||
                                statement.sourceOpcode == ir::Opcode::TaskConstruct ||
                                statement.sourceOpcode == ir::Opcode::SetMember ||
                                statement.sourceOpcode == ir::Opcode::SetIndex;
                            if (!movedIntoStorage)
                                addOperation(plan, function, block.id, index + 1,
                                             operand, InternalOperationKind::Release);
                        }
                    }
                    live.insert(operand);
                }
            }

            if (block.terminator.kind == mir::TerminatorKind::Return) {
                for (auto argument : function.arguments) {
                    auto* item = localFacts(facts, argument);
                    if (item && item->ownership == OwnershipKind::Owned &&
                        argument != block.terminator.returnValue)
                        addOperation(plan, function, block.id, block.statements.size(),
                                     argument, InternalOperationKind::Release);
                }
                for (const auto& declaration : function.locals) {
                    auto* item = localFacts(facts, declaration.id);
                    if (item && declaration.storageAddress &&
                        item->ownership == OwnershipKind::Owned &&
                        item->storageInitialized && item->escape == EscapeKind::None)
                        addOperation(plan, function, block.id, block.statements.size(),
                                     declaration.id, InternalOperationKind::Destroy);
                }
            }
        }
    }
}

void LifetimeBoundaryPlanner::run(const mir::Module& module, Plan& plan) {
    for (std::size_t f = 0; f < module.functions.size(); ++f) {
        const auto& function = module.functions[f];
        if (function.external || function.blocks.empty() ||
            f >= plan.analysis.functions.size()) continue;
        auto& facts = plan.analysis.functions[f];
        auto flow = mir::DataflowAnalysis::run(function);
        if (!flow.ok()) continue;
        std::unordered_map<mir::BlockId, std::unordered_set<mir::LocalId>> liveOut;
        for (const auto& blockFacts : flow.blocks)
            liveOut[blockFacts.block] = std::unordered_set<mir::LocalId>(
                blockFacts.liveOut.begin(), blockFacts.liveOut.end());

        for (auto argument : function.arguments) {
            auto* item = localFacts(facts, argument);
            if (item && (item->storage == StorageKind::Stack ||
                         item->storage == StorageKind::AsyncFrame))
                addOperation(plan, function, function.blocks.front().id, 0, argument,
                             InternalOperationKind::StorageLive);
        }

        for (const auto& block : function.blocks) {
            std::unordered_set<mir::LocalId> seenDefinitions;
            for (std::size_t i = 0; i < block.statements.size(); ++i) {
                const auto& statement = block.statements[i];
                if (statement.kind != mir::StatementKind::Assign || !statement.destination ||
                    !seenDefinitions.insert(statement.destination).second) continue;
                auto* item = localFacts(facts, statement.destination);
                if (!item || (item->storage != StorageKind::Stack &&
                              item->storage != StorageKind::AsyncFrame)) continue;
                addOperation(plan, function, block.id, i, statement.destination,
                             InternalOperationKind::StorageLive);
            }

            auto live = liveOut[block.id];
            if (block.terminator.condition) live.insert(block.terminator.condition);
            if (block.terminator.returnValue) live.insert(block.terminator.returnValue);
            for (auto argument : block.terminator.callArguments) live.insert(argument);
            for (std::size_t reverse = block.statements.size(); reverse > 0; --reverse) {
                const std::size_t index = reverse - 1;
                const auto& statement = block.statements[index];
                const auto liveAfter = live;
                if (statement.kind == mir::StatementKind::Assign && statement.destination) {
                    if (!liveAfter.count(statement.destination)) {
                        auto* item = localFacts(facts, statement.destination);
                        if (item && (item->storage == StorageKind::Stack ||
                                     item->storage == StorageKind::AsyncFrame))
                            addOperation(plan, function, block.id, index + 1,
                                         statement.destination, InternalOperationKind::StorageDead);
                    }
                    live.erase(statement.destination);
                }
                for (auto operand : statement.operands) {
                    if (!liveAfter.count(operand)) {
                        auto* item = localFacts(facts, operand);
                        if (item && (item->storage == StorageKind::Stack ||
                                     item->storage == StorageKind::AsyncFrame))
                            addOperation(plan, function, block.id, index + 1, operand,
                                         InternalOperationKind::StorageDead);
                    }
                    live.insert(operand);
                }
            }
            if (block.terminator.kind == mir::TerminatorKind::Return) {
                for (auto argument : function.arguments) {
                    if (argument == block.terminator.returnValue) continue;
                    auto* item = localFacts(facts, argument);
                    if (item && (item->storage == StorageKind::Stack ||
                                 item->storage == StorageKind::AsyncFrame))
                        addOperation(plan, function, block.id, block.statements.size(),
                                     argument, InternalOperationKind::StorageDead);
                }
            }
        }
    }
}

void StorageReleasePlanner::run(const mir::Module& module, Plan& plan) {
    std::unordered_map<std::string, std::unordered_map<mir::BlockId, std::size_t>> order;
    for (const auto& function : module.functions) {
        for (std::size_t i = 0; i < function.blocks.size(); ++i)
            order[function.name][function.blocks[i].id] = i;
    }
    auto priority = [](InternalOperationKind kind) {
        switch (kind) {
        case InternalOperationKind::StorageLive: return 0;
        case InternalOperationKind::Initialize: return 1;
        case InternalOperationKind::Retain: return 2;
        case InternalOperationKind::Release: return 3;
        case InternalOperationKind::Destroy: return 4;
        case InternalOperationKind::StorageDead: return 5;
        }
        return 6;
    };
    std::sort(plan.operations.begin(), plan.operations.end(),
        [&](const InternalOperation& left, const InternalOperation& right) {
            if (left.function != right.function) return left.function < right.function;
            const auto leftBlock = order[left.function][left.block];
            const auto rightBlock = order[right.function][right.block];
            if (leftBlock != rightBlock) return leftBlock < rightBlock;
            if (left.statementIndex != right.statementIndex)
                return left.statementIndex < right.statementIndex;
            if (priority(left.kind) != priority(right.kind))
                return priority(left.kind) < priority(right.kind);
            return left.local < right.local;
        });
    plan.operations.erase(std::unique(plan.operations.begin(), plan.operations.end(),
        [](const InternalOperation& left, const InternalOperation& right) {
            return left.function == right.function && left.block == right.block &&
                   left.statementIndex == right.statementIndex && left.local == right.local &&
                   left.kind == right.kind;
        }), plan.operations.end());
}

} // namespace basicc::cmm
