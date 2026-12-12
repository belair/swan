#include "argonc/cmm/CMM.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace argonc::cmm {
namespace {

LocalFacts* localFacts(FunctionFacts& facts, mir::LocalId local) {
    if (!local || static_cast<std::size_t>(local) > facts.locals.size()) return nullptr;
    return &facts.locals[static_cast<std::size_t>(local - 1)];
}

const LocalFacts* localFacts(const FunctionFacts& facts, mir::LocalId local) {
    if (!local || static_cast<std::size_t>(local) > facts.locals.size()) return nullptr;
    return &facts.locals[static_cast<std::size_t>(local - 1)];
}

void addOperation(Plan& plan, const mir::Function& function, mir::BlockId block,
                  std::size_t index, mir::LocalId local, InternalOperationKind kind,
                  std::size_t sourceIndex = static_cast<std::size_t>(-1),
                  mir::BlockId edgeTarget = mir::InvalidBlock) {
    if (!local) return;
    plan.operations.push_back(
        {function.name, block, index, local, kind, sourceIndex, edgeTarget});
}

std::unordered_map<mir::LocalId, std::size_t> countReachableUses(
    const mir::Function& function,
    const std::unordered_set<mir::BlockId>& reachable) {
    std::unordered_map<mir::LocalId, std::size_t> uses;
    auto count = [&](mir::LocalId local) {
        if (local) ++uses[local];
    };
    for (const auto& block : function.blocks) {
        if (!reachable.count(block.id)) continue;
        for (const auto& statement : block.statements)
            for (const auto operand : statement.operands) count(operand);
        count(block.terminator.condition);
        count(block.terminator.returnValue);
        for (const auto argument : block.terminator.callArguments) count(argument);
    }
    return uses;
}

bool isFreshOwnedValue(const mir::LocalDecl& local) {
    if (local.originOpcode == ir::Opcode::Binary)
        return local.type.kind == ir::TypeKind::String;
    return local.originOpcode == ir::Opcode::ArrayConstruct ||
           local.originOpcode == ir::Opcode::EnumConstruct ||
           local.originOpcode == ir::Opcode::TaskConstruct;
}

bool isTransferStore(const mir::Function& function,
                     const mir::Statement& statement,
                     const std::unordered_map<mir::LocalId, std::size_t>& uses,
                     const FunctionFacts& facts) {
    if (statement.sourceOpcode != ir::Opcode::Store ||
        statement.operands.size() < 2) return false;
    const auto* destination = function.local(statement.operands.front());
    const auto* source = function.local(statement.operands.back());
    const auto* sourceFacts = localFacts(facts, statement.operands.back());
    const auto use = uses.find(statement.operands.back());
    return destination && destination->storageAddress && source &&
           !source->storageAddress && !source->argument &&
           isFreshOwnedValue(*source) && sourceFacts &&
           sourceFacts->ownership == OwnershipKind::Owned &&
           use != uses.end() && use->second == 1;
}

bool mayInvalidateStorageFacts(ir::Opcode opcode) {
    switch (opcode) {
    case ir::Opcode::Call:
    case ir::Opcode::IndirectCall:
    case ir::Opcode::TaskGet:
    case ir::Opcode::IteratorBegin:
    case ir::Opcode::IteratorHasNext:
    case ir::Opcode::IteratorNext:
        return true;
    default:
        return false;
    }
}

std::string storagePlaceForStatement(const mir::Function& function,
                                    const mir::Statement& statement) {
    if (statement.sourceOpcode == ir::Opcode::Store &&
        statement.operands.size() >= 2) {
        const auto* destination = function.local(statement.operands.front());
        if (destination && destination->storageAddress)
            return "storage:" + std::to_string(destination->id);
    } else if (statement.sourceOpcode == ir::Opcode::SetMember &&
               statement.operands.size() == 2) {
        return "member:" + std::to_string(statement.operands[0]) +
               ":" + statement.operation;
    } else if (statement.sourceOpcode == ir::Opcode::SetIndex &&
               statement.operands.size() == 3) {
        // SSA identity is the alias proof; equal runtime index values with
        // different SSA IDs remain conservatively distinct.
        return "index:" + std::to_string(statement.operands[0]) +
               ":" + std::to_string(statement.operands[1]);
    }
    return {};
}

ir::Type typeByName(const mir::Module& module, const std::string& name) {
    auto declaration = std::find_if(module.types.begin(), module.types.end(),
        [&](const ir::TypeDeclaration& item) { return item.name == name; });
    if (declaration != module.types.end())
        return {declaration->kind == "enum" ? ir::TypeKind::Enum
                                            : ir::TypeKind::Aggregate, name};
    if (name == "String" || name == "string" || name == "str" || name == "Str")
        return {ir::TypeKind::String, name};
    if (name.rfind("Array<", 0) == 0) return {ir::TypeKind::Array, name};
    if (name.rfind("Task<", 0) == 0) return {ir::TypeKind::Task, name};
    if (name.rfind("Iterator<", 0) == 0) return {ir::TypeKind::Iterator, name};
    return {ir::TypeKind::Unknown, name};
}

ir::Type storageType(const mir::Module& module, const mir::LocalDecl& local) {
    if (local.originOpcode == ir::Opcode::TaskConstruct)
        return {ir::TypeKind::Task, "Task<" + local.type.name + ">"};
    if (local.storageAddress && local.symbol != ir::InvalidSymbol) {
        auto symbol = std::find_if(module.symbols.begin(), module.symbols.end(),
            [&](const semantic::SymbolInfo& item) { return item.id == local.symbol; });
        if (symbol != module.symbols.end() && !symbol->declaredType.empty())
            return typeByName(module, symbol->declaredType);
    }
    return {local.type.kind, local.type.name};
}

std::size_t sourceBlockEnd(const mir::BasicBlock& block) {
    std::size_t end = 0;
    for (const auto& statement : block.statements)
        if (statement.sourceIndex != static_cast<std::size_t>(-1))
            end = std::max(end, statement.sourceIndex + 1);
    return end;
}

} // namespace

void InternalOperationGenerator::run(const mir::Module& module, Plan& plan) {
    // Initialization, destruction, and lifetime planners have already emitted
    // concrete operations. This stage is intentionally non-destructive: it
    // validates the function association without discarding the plan.
    for (const auto& operation : plan.operations) {
        const auto function = std::find_if(module.functions.begin(), module.functions.end(),
            [&](const mir::Function& candidate) { return candidate.name == operation.function; });
        if (function == module.functions.end()) {
            plan.diagnostics.push_back({
                "CMM operation references an unknown MIR function",
                operation.function, operation.block, operation.local
            });
        }
    }
}

void InitializationPlanner::run(const mir::Module& module, Plan& plan) {
    for (std::size_t f = 0; f < module.functions.size(); ++f) {
        const auto& function = module.functions[f];
        if (function.external || function.blocks.empty() ||
            f >= plan.analysis.functions.size()) continue;
        auto& facts = plan.analysis.functions[f];
        const mir::BlockId entry = function.blocks.front().id;
        const auto controlFlow = mir::DataflowAnalysis::run(function);
        if (!controlFlow.ok()) continue;
        const std::unordered_set<mir::BlockId> reachableBlocks(
            controlFlow.reachableBlocks.begin(), controlFlow.reachableBlocks.end());
        const auto reachableUses = countReachableUses(function, reachableBlocks);

        // Track definitely stored values across CFG joins. A value is eligible
        // for replacement cleanup only when every reachable incoming path has
        // stored the same SSA value into the exact same proven storage place.
        using StorageState = std::unordered_map<std::string, mir::LocalId>;
        std::unordered_set<std::string> storageKeys;
        std::unordered_map<mir::BlockId, std::vector<mir::BlockId>> predecessors;
        auto appendSuccessors = [](const mir::BasicBlock& block,
                                   std::vector<mir::BlockId>& output) {
            auto append = [&](mir::BlockId target) {
                if (target && std::find(output.begin(), output.end(), target) == output.end())
                    output.push_back(target);
            };
            switch (block.terminator.kind) {
            case mir::TerminatorKind::Goto:
            case mir::TerminatorKind::Call:
                append(block.terminator.target);
                break;
            case mir::TerminatorKind::Switch:
                append(block.terminator.target);
                append(block.terminator.otherwise);
                for (const auto& target : block.terminator.targets) append(target.target);
                break;
            default:
                break;
            }
        };
        for (const auto& block : function.blocks) {
            if (!reachableBlocks.count(block.id)) continue;
            for (const auto& statement : block.statements) {
                const auto key = storagePlaceForStatement(function, statement);
                if (!key.empty()) storageKeys.insert(key);
            }
            std::vector<mir::BlockId> targets;
            appendSuccessors(block, targets);
            for (mir::BlockId target : targets)
                if (reachableBlocks.count(target))
                    predecessors[target].push_back(block.id);
        }

        StorageState unknownStorage;
        for (const auto& key : storageKeys)
            unknownStorage.emplace(key, mir::InvalidLocal);
        std::unordered_map<mir::BlockId, StorageState> incomingStorage;
        std::unordered_map<mir::BlockId, StorageState> outgoingStorage;
        const mir::BlockId entryBlock = function.blocks.front().id;
        for (mir::BlockId block : reachableBlocks) {
            incomingStorage[block] = unknownStorage;
            outgoingStorage[block] = unknownStorage;
        }
        incomingStorage[entryBlock].clear();
        outgoingStorage[entryBlock].clear();

        bool storageFactsChanged = true;
        while (storageFactsChanged) {
            storageFactsChanged = false;
            for (const auto& block : function.blocks) {
                if (!reachableBlocks.count(block.id)) continue;
                StorageState nextIn;
                if (block.id != entryBlock) {
                    const auto predIt = predecessors.find(block.id);
                    if (predIt != predecessors.end() && !predIt->second.empty()) {
                        for (const auto& key : storageKeys) {
                            bool missingOnPath = false;
                            bool hasUnknownValue = false;
                            bool hasKnownValue = false;
                            mir::LocalId knownValue = mir::InvalidLocal;
                            for (mir::BlockId predecessor : predIt->second) {
                                const auto state = outgoingStorage.find(predecessor);
                                if (state == outgoingStorage.end()) {
                                    missingOnPath = true;
                                    break;
                                }
                                const auto value = state->second.find(key);
                                if (value == state->second.end()) {
                                    missingOnPath = true;
                                    break;
                                }
                                if (value->second == mir::InvalidLocal) {
                                    hasUnknownValue = true;
                                    continue;
                                }
                                if (!hasKnownValue) {
                                    knownValue = value->second;
                                    hasKnownValue = true;
                                } else if (knownValue != value->second) {
                                    missingOnPath = true;
                                    break;
                                }
                            }
                            if (!missingOnPath) {
                                nextIn.emplace(key,
                                    hasKnownValue && !hasUnknownValue
                                        ? knownValue : mir::InvalidLocal);
                            }
                        }
                    }
                }

                StorageState nextOut = nextIn;
                for (const auto& statement : block.statements) {
                    const bool mayMutateStorage =
                        mayInvalidateStorageFacts(statement.sourceOpcode);
                    const bool projectedWrite =
                        statement.sourceOpcode == ir::Opcode::SetMember ||
                        statement.sourceOpcode == ir::Opcode::SetIndex;
                    const auto key = storagePlaceForStatement(function, statement);
                    if (mayMutateStorage || (statement.sourceOpcode == ir::Opcode::Store &&
                                        key.empty()))
                        nextOut.clear();
                    else if (projectedWrite) {
                        for (auto stored = nextOut.begin(); stored != nextOut.end();) {
                            if (stored->first.compare(0, 8, "storage:") != 0 &&
                                stored->first != key)
                                stored = nextOut.erase(stored);
                            else
                                ++stored;
                        }
                    }
                    if (!key.empty() && !statement.operands.empty())
                        nextOut[key] = statement.operands.back();
                }
                if (block.terminator.kind == mir::TerminatorKind::Call)
                    nextOut.clear();
                if (nextIn != incomingStorage[block.id] ||
                    nextOut != outgoingStorage[block.id]) {
                    incomingStorage[block.id] = std::move(nextIn);
                    outgoingStorage[block.id] = std::move(nextOut);
                    storageFactsChanged = true;
                }
            }
        }

        for (auto argument : function.arguments) {
            auto* item = localFacts(facts, argument);
            if (item && item->ownership == OwnershipKind::Owned)
                addOperation(plan, function, entry, 0, argument, InternalOperationKind::Initialize, 0);
        }

        std::unordered_set<mir::LocalId> initializedStorage;
        for (const auto& block : function.blocks) {
            if (!reachableBlocks.count(block.id)) continue;
            // Seed from the CFG dataflow fact only when every reachable
            // predecessor proves the same prior value. Writes in this block
            // then refine that fact in statement order.
            StorageState previousStoredPlaces = incomingStorage[block.id];
            for (std::size_t i = 0; i < block.statements.size(); ++i) {
                const auto& statement = block.statements[i];
                const bool mayMutateStorage =
                    mayInvalidateStorageFacts(statement.sourceOpcode);
                const bool projectedWrite =
                    statement.sourceOpcode == ir::Opcode::SetMember ||
                    statement.sourceOpcode == ir::Opcode::SetIndex;
                const std::string storagePlace =
                    storagePlaceForStatement(function, statement);
                if (mayMutateStorage || (statement.sourceOpcode == ir::Opcode::Store &&
                                    storagePlace.empty())) {
                    previousStoredPlaces.clear();
                } else if (projectedWrite) {
                    for (auto stored = previousStoredPlaces.begin();
                         stored != previousStoredPlaces.end();) {
                        if (stored->first.compare(0, 8, "storage:") != 0 &&
                            stored->first != storagePlace)
                            stored = previousStoredPlaces.erase(stored);
                        else
                            ++stored;
                    }
                }
                if (statement.kind == mir::StatementKind::Assign && statement.destination) {
                    const auto* declaration = function.local(statement.destination);
                    auto* item = localFacts(facts, statement.destination);
                    if (!declaration || !item || item->ownership != OwnershipKind::Owned) continue;
                    if (declaration->storageAddress) continue;
                    const bool copiesOwnedValue =
                        statement.sourceOpcode == ir::Opcode::Load ||
                        statement.sourceOpcode == ir::Opcode::GetMember;
                    const auto kind = copiesOwnedValue
                        ? InternalOperationKind::Retain : InternalOperationKind::Initialize;
                    addOperation(plan, function, block.id, i + 1, statement.destination, kind, statement.sourceIndex + 1);
                }
                if ((statement.sourceOpcode == ir::Opcode::Store &&
                     statement.operands.size() >= 2) ||
                    ((statement.sourceOpcode == ir::Opcode::SetMember ||
                      statement.sourceOpcode == ir::Opcode::SetIndex) &&
                     !statement.operands.empty())) {
                    const mir::LocalId storedValue = statement.operands.back();
                    auto* valueFacts = localFacts(facts, storedValue);
                    const bool transfer = isTransferStore(
                        function, statement, reachableUses, facts);
                    if (valueFacts && valueFacts->ownership == OwnershipKind::Owned) {
                        if (transfer) {
                            addOperation(plan, function, block.id, i, storedValue,
                                         InternalOperationKind::Transfer, statement.sourceIndex);
                        } else {
                            addOperation(plan, function, block.id, i, storedValue,
                                         InternalOperationKind::Retain, statement.sourceIndex);
                        }
                    }
                }

                // A Store replaces the value in a symbol-backed storage slot.
                // Retain the incoming value first (above), then release the
                // previous owned value before the raw store. The retain-first
                // order also makes self-assignment safe. Cross-block facts are
                // accepted only when every reachable predecessor agrees.
                const bool writesStorage =
                    (statement.sourceOpcode == ir::Opcode::Store &&
                     statement.operands.size() >= 2) ||
                    ((statement.sourceOpcode == ir::Opcode::SetMember ||
                      statement.sourceOpcode == ir::Opcode::SetIndex) &&
                     !statement.operands.empty());
                if (!storagePlace.empty()) {
                    const auto previous = previousStoredPlaces.find(storagePlace);
                    if (previous != previousStoredPlaces.end()) {
                        auto* previousFacts = localFacts(facts, previous->second);
                        if (previousFacts &&
                            previousFacts->ownership == OwnershipKind::Owned) {
                            addOperation(plan, function, block.id, i,
                                         previous->second,
                                         InternalOperationKind::ReleaseReplacedValue,
                                         statement.sourceIndex);
                        }
                    }
                    previousStoredPlaces[storagePlace] = statement.operands.back();
                }

                if (writesStorage) {
                    const auto* destination = function.local(statement.operands[0]);
                    if (!destination || !destination->storageAddress ||
                        !initializedStorage.insert(destination->id).second) continue;
                    auto* item = localFacts(facts, destination->id);
                    if (item && item->ownership == OwnershipKind::Owned) {
                        addOperation(plan, function, block.id, i + 1, destination->id,
                                     InternalOperationKind::Initialize, statement.sourceIndex + 1);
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
        const std::unordered_set<mir::BlockId> reachableBlocks(
            flow.reachableBlocks.begin(), flow.reachableBlocks.end());
        const auto reachableUses = countReachableUses(function, reachableBlocks);
        using LiveSet = std::unordered_set<mir::LocalId>;
        struct ReplacementUse {
            mir::LocalId local{mir::InvalidLocal};
            std::size_t sourceIndex{static_cast<std::size_t>(-1)};
        };
        std::unordered_map<mir::BlockId,
            std::unordered_map<std::size_t, std::vector<ReplacementUse>>> replacementUses;
        std::unordered_set<mir::LocalId> transferredLocals;
        for (const auto& operation : plan.operations) {
            if (operation.function != function.name) continue;
            if (operation.kind == InternalOperationKind::Transfer)
                transferredLocals.insert(operation.local);
            if (operation.kind == InternalOperationKind::ReleaseReplacedValue)
                replacementUses[operation.block][operation.statementIndex].push_back(
                    {operation.local, operation.sourceInstructionIndex});
        }

        // CMM operations are real uses of their MIR locals. Recompute liveness
        // with replacement-release uses included so their source values cannot
        // be destroyed or have their frame slots reused before the release.
        std::unordered_map<mir::BlockId, LiveSet> blockUse, blockDef, liveIn, liveOut;
        for (const auto& block : function.blocks) {
            if (!reachableBlocks.count(block.id)) continue;
            LiveSet defined;
            for (std::size_t index = 0; index <= block.statements.size(); ++index) {
                const auto usesAtPosition = replacementUses.find(block.id);
                if (usesAtPosition != replacementUses.end()) {
                    const auto position = usesAtPosition->second.find(index);
                    if (position != usesAtPosition->second.end()) {
                        for (const auto& use : position->second)
                            if (use.local && !defined.count(use.local))
                                blockUse[block.id].insert(use.local);
                    }
                }
                if (index == block.statements.size()) break;
                const auto& statement = block.statements[index];
                for (mir::LocalId operand : statement.operands)
                    if (operand && !defined.count(operand))
                        blockUse[block.id].insert(operand);
                if (statement.kind == mir::StatementKind::Assign &&
                    statement.destination) {
                    defined.insert(statement.destination);
                    blockDef[block.id].insert(statement.destination);
                }
            }
            if (block.terminator.condition &&
                !defined.count(block.terminator.condition))
                blockUse[block.id].insert(block.terminator.condition);
            if (block.terminator.returnValue &&
                !defined.count(block.terminator.returnValue))
                blockUse[block.id].insert(block.terminator.returnValue);
            if (block.terminator.callDestination)
                blockDef[block.id].insert(block.terminator.callDestination);
            for (mir::LocalId argument : block.terminator.callArguments)
                if (argument && !defined.count(argument))
                    blockUse[block.id].insert(argument);
        }

        auto appendLiveSuccessors = [](const mir::BasicBlock& block,
                                       std::vector<mir::BlockId>& output) {
            auto append = [&](mir::BlockId target) {
                if (target && std::find(output.begin(), output.end(), target) == output.end())
                    output.push_back(target);
            };
            switch (block.terminator.kind) {
            case mir::TerminatorKind::Goto:
            case mir::TerminatorKind::Call:
                append(block.terminator.target);
                break;
            case mir::TerminatorKind::Switch:
                append(block.terminator.target);
                append(block.terminator.otherwise);
                for (const auto& target : block.terminator.targets) append(target.target);
                break;
            default:
                break;
            }
        };
        bool livenessChanged = true;
        while (livenessChanged) {
            livenessChanged = false;
            for (auto blockIt = function.blocks.rbegin();
                 blockIt != function.blocks.rend(); ++blockIt) {
                const auto& block = *blockIt;
                if (!reachableBlocks.count(block.id)) continue;
                LiveSet nextOut;
                std::vector<mir::BlockId> targets;
                appendLiveSuccessors(block, targets);
                for (mir::BlockId target : targets) {
                    const auto found = liveIn.find(target);
                    if (found != liveIn.end())
                        nextOut.insert(found->second.begin(), found->second.end());
                }
                LiveSet nextIn = blockUse[block.id];
                for (mir::LocalId local : nextOut)
                    if (!blockDef[block.id].count(local)) nextIn.insert(local);
                if (nextOut != liveOut[block.id] || nextIn != liveIn[block.id]) {
                    liveOut[block.id] = std::move(nextOut);
                    liveIn[block.id] = std::move(nextIn);
                    livenessChanged = true;
                }
            }
        }

        // Block-level liveOut is the union of all successors. A value needed
        // on one branch but dead on another must be released on the dead
        // successor, not retained until the value's final use on the other
        // branch. Insert only where successor liveIn proves it is dead.
        std::unordered_map<mir::BlockId, std::size_t> reachablePredecessorCounts;
        for (const auto& predecessor : function.blocks) {
            if (!reachableBlocks.count(predecessor.id)) continue;
            std::unordered_set<mir::BlockId> uniqueSuccessors;
            auto countPredecessor = [&](mir::BlockId target) {
                if (target && reachableBlocks.count(target) &&
                    uniqueSuccessors.insert(target).second)
                    ++reachablePredecessorCounts[target];
            };
            switch (predecessor.terminator.kind) {
            case mir::TerminatorKind::Goto:
            case mir::TerminatorKind::Call:
                countPredecessor(predecessor.terminator.target);
                break;
            case mir::TerminatorKind::Switch:
                countPredecessor(predecessor.terminator.target);
                countPredecessor(predecessor.terminator.otherwise);
                for (const auto& target : predecessor.terminator.targets)
                    countPredecessor(target.target);
                break;
            default:
                break;
            }
        }

        std::unordered_map<mir::BlockId, std::unordered_set<mir::LocalId>>
            scheduledBranchReleases;
        for (const auto& predecessor : function.blocks) {
            if (!reachableBlocks.count(predecessor.id)) continue;
            std::vector<mir::BlockId> successors;
            auto appendSuccessor = [&](mir::BlockId target) {
                if (target && std::find(successors.begin(), successors.end(), target) ==
                                  successors.end())
                    successors.push_back(target);
            };
            switch (predecessor.terminator.kind) {
            case mir::TerminatorKind::Goto:
            case mir::TerminatorKind::Call:
                appendSuccessor(predecessor.terminator.target);
                break;
            case mir::TerminatorKind::Switch:
                appendSuccessor(predecessor.terminator.target);
                appendSuccessor(predecessor.terminator.otherwise);
                for (const auto& target : predecessor.terminator.targets)
                    appendSuccessor(target.target);
                break;
            default:
                break;
            }
            for (const auto successor : successors) {
                if (!reachableBlocks.count(successor)) continue;
                const auto* successorBlock = function.block(successor);
                if (!successorBlock) continue;
                for (const auto local : liveOut[predecessor.id]) {
                    const auto* declaration = function.local(local);
                    auto* item = localFacts(facts, local);
                    if (!declaration || declaration->storageAddress ||
                        std::find(function.arguments.begin(), function.arguments.end(), local) !=
                            function.arguments.end() ||
                        !item || item->ownership != OwnershipKind::Owned ||
                        liveIn[successor].count(local))
                        continue;

                    if (reachablePredecessorCounts[successor] == 1) {
                        if (!scheduledBranchReleases[successor].insert(local).second)
                            continue;
                        addOperation(plan, function, successor, 0, local,
                                     InternalOperationKind::Release, 0);
                    } else {
                        // A join cannot host unconditional cleanup: another
                        // incoming path may still need this value. Attach the
                        // release to this exact predecessor edge instead.
                        addOperation(plan, function, predecessor.id,
                                     sourceBlockEnd(predecessor), local,
                                     InternalOperationKind::Release,
                                     sourceBlockEnd(predecessor), successor);
                    }
                }
            }
        }

        for (const auto& block : function.blocks) {
            if (!reachableBlocks.count(block.id)) continue;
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
                                     statement.destination, InternalOperationKind::Release,
                                     statement.sourceIndex + 1);
                    }
                }

                for (auto operand : statement.operands) {
                    const bool wasLive = liveAfter.count(operand) != 0;
                    if (auto* item = localFacts(facts, operand)) {
                        const auto* declaration = function.local(operand);
                        if (item->ownership == OwnershipKind::Owned && declaration &&
                            !wasLive && operand != transferred) {
                            if (declaration->storageAddress) {
                                if (item->storage == StorageKind::Heap &&
                                    item->escape == EscapeKind::UnknownCall)
                                    addOperation(plan, function, block.id, index + 1,
                                                 operand, InternalOperationKind::Release,
                                                 statement.sourceIndex + 1);
                            } else if (std::find(function.arguments.begin(),
                                                function.arguments.end(), operand) ==
                                       function.arguments.end()) {
                                const bool movedIntoStorage =
                                    statement.sourceOpcode == ir::Opcode::EnumConstruct ||
                                    statement.sourceOpcode == ir::Opcode::TaskConstruct ||
                                    (statement.sourceOpcode == ir::Opcode::Store &&
                                     !statement.operands.empty() &&
                                     statement.operands.back() == operand &&
                                     isTransferStore(function, statement, reachableUses, facts));
                                if (!movedIntoStorage)
                                    addOperation(plan, function, block.id, index + 1,
                                                 operand, InternalOperationKind::Release,
                                                 statement.sourceIndex + 1);
                            }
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
                                     argument, InternalOperationKind::Release,
                                     sourceBlockEnd(block));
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
        const std::unordered_set<mir::BlockId> reachableBlocks(
            flow.reachableBlocks.begin(), flow.reachableBlocks.end());
        std::unordered_map<mir::BlockId, std::unordered_set<mir::LocalId>> liveOut;
        for (const auto& blockFacts : flow.blocks)
            liveOut[blockFacts.block] = std::unordered_set<mir::LocalId>(
                blockFacts.liveOut.begin(), blockFacts.liveOut.end());

        for (auto argument : function.arguments) {
            const auto* declaration = function.local(argument);
            auto* item = localFacts(facts, argument);
            if (declaration && declaration->storageAddress && item &&
                (item->storage == StorageKind::Stack ||
                 item->storage == StorageKind::AsyncFrame))
                addOperation(plan, function, function.blocks.front().id, 0, argument,
                             InternalOperationKind::StorageLive, 0);
        }

        for (const auto& block : function.blocks) {
            if (!reachableBlocks.count(block.id)) continue;
            std::unordered_set<mir::LocalId> seenDefinitions;
            for (std::size_t i = 0; i < block.statements.size(); ++i) {
                const auto& statement = block.statements[i];
                if (statement.kind != mir::StatementKind::Assign || !statement.destination ||
                    !seenDefinitions.insert(statement.destination).second) continue;
                const auto* declaration = function.local(statement.destination);
                if (!declaration || !declaration->storageAddress) continue;
                auto* item = localFacts(facts, statement.destination);
                if (!item || (item->storage != StorageKind::Stack &&
                              item->storage != StorageKind::AsyncFrame)) continue;
                addOperation(plan, function, block.id, i, statement.destination,
                             InternalOperationKind::StorageLive, statement.sourceIndex);
            }

            auto live = liveOut[block.id];
            if (block.terminator.condition) live.insert(block.terminator.condition);
            if (block.terminator.returnValue) live.insert(block.terminator.returnValue);
            for (auto argument : block.terminator.callArguments) live.insert(argument);
            for (std::size_t reverse = block.statements.size(); reverse > 0; --reverse) {
                const std::size_t index = reverse - 1;
                const auto& statement = block.statements[index];
                const auto liveAfter = live;
                auto endStorage = [&](mir::LocalId local) {
                    auto* item = localFacts(facts, local);
                    if (!item || (item->storage != StorageKind::Stack &&
                                  item->storage != StorageKind::AsyncFrame)) return;
                    const auto* declaration = function.local(local);
                    if (!declaration || !declaration->storageAddress) return;
                    if (item->needsDrop && item->storageInitialized &&
                        item->escape == EscapeKind::None)
                        addOperation(plan, function, block.id, index + 1, local,
                                     InternalOperationKind::Destroy, statement.sourceIndex + 1);
                    addOperation(plan, function, block.id, index + 1, local,
                                 InternalOperationKind::StorageDead, statement.sourceIndex + 1);
                };
                if (statement.kind == mir::StatementKind::Assign && statement.destination) {
                    if (!liveAfter.count(statement.destination))
                        endStorage(statement.destination);
                    live.erase(statement.destination);
                }
                for (auto operand : statement.operands) {
                    if (!liveAfter.count(operand)) endStorage(operand);
                    live.insert(operand);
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
        case InternalOperationKind::Transfer: return 1;
        case InternalOperationKind::Retain: return 2;
        case InternalOperationKind::Release: return 3;
        case InternalOperationKind::ReleaseReplacedValue: return 3;
        case InternalOperationKind::Destroy: return 4;
        case InternalOperationKind::StorageDead: return 5;
        }
        return 6;
    };
    std::sort(plan.operations.begin(), plan.operations.end(),
        [&](const InternalOperation& left, const InternalOperation& right) {
            if (left.function != right.function) return left.function < right.function;
            const auto blockOrder = [&](const InternalOperation& operation) {
                const auto functionOrder = order.find(operation.function);
                if (functionOrder == order.end()) return std::numeric_limits<std::size_t>::max();
                const auto block = functionOrder->second.find(operation.block);
                return block == functionOrder->second.end()
                    ? std::numeric_limits<std::size_t>::max() : block->second;
            };
            const auto leftBlock = blockOrder(left);
            const auto rightBlock = blockOrder(right);
            if (leftBlock != rightBlock) return leftBlock < rightBlock;
            if (left.statementIndex != right.statementIndex)
                return left.statementIndex < right.statementIndex;
            if (priority(left.kind) != priority(right.kind))
                return priority(left.kind) < priority(right.kind);
            if (left.local != right.local) return left.local < right.local;
            return left.edgeTarget < right.edgeTarget;
        });
    // Edge-specific cleanups are distinct operations even when they release
    // the same local at the same predecessor position. Collapsing them by
    // block/index/local alone would silently omit cleanup on one CFG edge.
    plan.operations.erase(std::unique(plan.operations.begin(), plan.operations.end(),
        [](const InternalOperation& left, const InternalOperation& right) {
            return left.function == right.function && left.block == right.block &&
                   left.statementIndex == right.statementIndex && left.local == right.local &&
                   left.kind == right.kind && left.edgeTarget == right.edgeTarget;
        }), plan.operations.end());
}


LoweringResult Lowering::apply(const mir::Module& mirModule, const Plan& plan,
                               ir::Module& irModule) {
    ir::Module output = irModule;
    LoweringResult result;
    if (!plan.ok()) {
        result.diagnostics.push_back({"cannot lower an invalid CMM plan", {}});
        return result;
    }

    struct Insertion {
        std::size_t index;
        std::string runtimeName;
        ir::Instruction instruction;
    };
    struct HeapAllocation {
        std::string function;
        mir::BlockId block{mir::InvalidBlock};
        std::size_t sourceIndex{0};
        ir::ValueId result{ir::InvalidValue};
        std::size_t size{0};
        bool needsDrop{false};
        ir::Type type;
        ir::SymbolId storageSymbol{ir::InvalidSymbol};
    };
    struct EdgeRelease {
        std::string function;
        mir::BlockId predecessor{mir::InvalidBlock};
        mir::BlockId successor{mir::InvalidBlock};
        ir::ValueId value{ir::InvalidValue};
    };
    std::unordered_map<std::string,
        std::unordered_map<mir::BlockId, std::vector<Insertion>>> insertions;
    std::vector<HeapAllocation> heapAllocations;
    std::vector<EdgeRelease> edgeReleases;
    std::unordered_set<std::string> requiredRuntimeFunctions;

    std::uint64_t nextValue = 1;
    auto observeValue = [&](ir::ValueId value) {
        if (value != ir::InvalidValue)
            nextValue = std::max(nextValue, static_cast<std::uint64_t>(value) + 1);
    };
    for (const auto& function : output.functions) {
        for (const auto& parameter : function.parameters) observeValue(parameter.value);
        for (const auto& capture : function.captures) observeValue(capture.value);
        for (const auto& block : function.blocks)
            for (const auto& instruction : block.instructions) observeValue(instruction.result);
    }
    auto appendRuntimeCall = [&](const std::string& functionName, mir::BlockId block,
                                 std::size_t index, const std::string& runtimeName,
                                 ir::ValueId value) {
        ir::Instruction call;
        call.opcode = ir::Opcode::Call;
        call.type = {ir::TypeKind::Void, "void"};
        call.operands = {value};
        call.text = runtimeName;
        insertions[functionName][block].push_back(
            {index, runtimeName, std::move(call)});
        requiredRuntimeFunctions.insert(runtimeName);
    };

    for (std::size_t functionIndex = 0;
         functionIndex < mirModule.functions.size(); ++functionIndex) {
        const auto& function = mirModule.functions[functionIndex];
        if (function.external || functionIndex >= plan.analysis.functions.size()) continue;
        const auto& facts = plan.analysis.functions[functionIndex];
        for (const auto& local : function.locals) {
            if (!local.storageAddress || !local.sourceValue ||
                static_cast<std::size_t>(local.id) > facts.locals.size()) continue;
            const auto& localFacts = facts.locals[static_cast<std::size_t>(local.id - 1)];
            if (localFacts.storage != StorageKind::Heap) continue;
            bool foundAllocation = false;
            for (const auto& block : function.blocks) {
                for (const auto& statement : block.statements) {
                    if (statement.kind != mir::StatementKind::Assign ||
                        statement.destination != local.id ||
                        statement.sourceOpcode != ir::Opcode::Allocate) continue;
                    if (statement.sourceIndex == static_cast<std::size_t>(-1)) {
                        result.diagnostics.push_back({
                            "heap allocation is missing its source IR position",
                            function.name, block.id, local.id
                        });
                        continue;
                    }
                    heapAllocations.push_back({
                        function.name, block.id, statement.sourceIndex,
                        local.sourceValue, localFacts.size, localFacts.needsDrop,
                        storageType(mirModule, local), local.symbol
                    });
                    foundAllocation = true;
                    requiredRuntimeFunctions.insert("__argon_allocate");
                    if (localFacts.needsDrop)
                        requiredRuntimeFunctions.insert("__argon_release");
                    break;
                }
                if (foundAllocation) break;
            }
            if (!foundAllocation && result.diagnostics.empty()) {
                result.diagnostics.push_back({
                    "heap-planned storage has no corresponding allocate instruction",
                    function.name, mir::InvalidBlock, local.id
                });
            }
        }
    }

    // CMM plans can contain several operations per MIR function. Build one
    // immutable index instead of performing a linear function scan per operation.
    std::unordered_map<std::string, const mir::Function*> mirFunctionsByName;
    mirFunctionsByName.reserve(mirModule.functions.size());
    for (const auto& function : mirModule.functions)
        mirFunctionsByName.emplace(function.name, &function);

    for (const auto& operation : plan.operations) {
        if (operation.kind == InternalOperationKind::Initialize ||
            operation.kind == InternalOperationKind::Transfer ||
            operation.kind == InternalOperationKind::StorageLive ||
            operation.kind == InternalOperationKind::StorageDead) continue;

        const auto foundFunction = mirFunctionsByName.find(operation.function);
        if (foundFunction == mirFunctionsByName.end()) {
            result.diagnostics.push_back({"CMM operation references an unknown MIR function",
                                          operation.function, operation.block, operation.local});
            continue;
        }
        const auto* function = foundFunction->second;
        const auto* local = function->local(operation.local);
        if (!local || local->sourceValue == ir::InvalidValue) {
            result.diagnostics.push_back({"CMM operation has no corresponding source IR value",
                                          operation.function, operation.block, operation.local});
            continue;
        }
        if (operation.edgeTarget != mir::InvalidBlock) {
            if (operation.kind != InternalOperationKind::Release ||
                !function->block(operation.block) ||
                !function->block(operation.edgeTarget)) {
                result.diagnostics.push_back({
                    "CMM edge cleanup references an invalid MIR edge",
                    operation.function, operation.block, operation.local
                });
                continue;
            }
            edgeReleases.push_back(
                {operation.function, operation.block, operation.edgeTarget, local->sourceValue});
            requiredRuntimeFunctions.insert("__argon_release");
            continue;
        }
        if (operation.sourceInstructionIndex == static_cast<std::size_t>(-1)) {
            result.diagnostics.push_back({"CMM operation is missing its original IR position",
                                          operation.function, operation.block, operation.local});
            continue;
        }

        if (operation.kind == InternalOperationKind::Retain ||
            operation.kind == InternalOperationKind::Release ||
            operation.kind == InternalOperationKind::ReleaseReplacedValue) {
            appendRuntimeCall(operation.function, operation.block,
                              operation.sourceInstructionIndex,
                              operation.kind == InternalOperationKind::Retain
                                  ? "__argon_retain" : "__argon_release",
                              local->sourceValue);
            continue;
        }

        const ir::Type type = storageType(mirModule, *local);
        ir::ValueId objectValue = local->sourceValue;
        if (local->storageAddress) {
            if (nextValue > static_cast<std::uint64_t>(std::numeric_limits<ir::ValueId>::max())) {
                result.diagnostics.push_back({"IR value identifier space exhausted during CMM destruction",
                                              operation.function, operation.block, operation.local});
                continue;
            }
            objectValue = static_cast<ir::ValueId>(nextValue++);
            ir::Instruction load;
            load.opcode = ir::Opcode::Load;
            load.result = objectValue;
            load.type = type;
            load.operands = {local->sourceValue};
            load.text = local->name;
            load.symbol = local->symbol;
            insertions[operation.function][operation.block].push_back(
                {operation.sourceInstructionIndex, {}, std::move(load)});
        }

        switch (type.kind) {
        case ir::TypeKind::String:
        case ir::TypeKind::Array:
        case ir::TypeKind::Task:
        case ir::TypeKind::Iterator:
        case ir::TypeKind::Aggregate:
        case ir::TypeKind::Enum:
            appendRuntimeCall(operation.function, operation.block,
                              operation.sourceInstructionIndex, "__argon_release", objectValue);
            break;
        default:
            break;
        }
    }
    if (!result.diagnostics.empty()) return result;

    std::uint64_t nextSymbol = 1;
    auto observeSymbol = [&](ir::SymbolId symbol) {
        if (symbol != ir::InvalidSymbol)
            nextSymbol = std::max(nextSymbol, static_cast<std::uint64_t>(symbol) + 1);
    };
    for (const auto& symbol : output.symbols) observeSymbol(symbol.id);
    for (const auto& function : output.functions) observeSymbol(function.symbol);
    for (const auto& type : output.types) {
        observeSymbol(type.symbol);
        for (const auto& member : type.members) observeSymbol(member.symbol);
    }
    if (nextSymbol >= static_cast<std::uint64_t>(ir::InvalidSymbol)) {
        result.diagnostics.push_back({"semantic symbol identifier space exhausted while lowering CMM", {}});
        return result;
    }

    std::unordered_map<std::string, ir::SymbolId> runtimeSymbols;
    for (const auto& runtimeName : requiredRuntimeFunctions) {
        auto existing = std::find_if(output.functions.begin(), output.functions.end(),
            [&](const ir::Function& function) { return function.name == runtimeName; });
        const bool allocator = runtimeName == "__argon_allocate";
        const ir::Type expectedReturn = allocator
            ? ir::Type{ir::TypeKind::Pointer, "ptr"}
            : ir::Type{ir::TypeKind::Void, "void"};
        const ir::Type expectedParameter = allocator
            ? ir::Type{ir::TypeKind::Int, "i64"}
            : ir::Type{ir::TypeKind::Pointer, "ptr"};
        const std::size_t expectedParameterCount = allocator ? 2 : 1;
        if (existing != output.functions.end()) {
            if (!existing->external || !existing->blocks.empty() ||
                existing->returnType.kind != expectedReturn.kind ||
                existing->parameters.size() != expectedParameterCount ||
                existing->parameters.front().type.kind != expectedParameter.kind ||
                (allocator && existing->parameters[1].type.kind != ir::TypeKind::Pointer)) {
                result.diagnostics.push_back({"reserved CMM runtime symbol has an incompatible declaration: " +
                                              runtimeName, runtimeName});
                continue;
            }
            if (existing->symbol == ir::InvalidSymbol) {
                existing->symbol = static_cast<ir::SymbolId>(nextSymbol++);
            }
            runtimeSymbols.emplace(runtimeName, existing->symbol);
            continue;
        }
        if (nextSymbol >= static_cast<std::uint64_t>(ir::InvalidSymbol)) {
            result.diagnostics.push_back({"semantic symbol identifier space exhausted while declaring CMM runtime", {}});
            continue;
        }
        ir::Function runtime;
        runtime.symbol = static_cast<ir::SymbolId>(nextSymbol++);
        runtime.name = runtimeName;
        runtime.returnType = expectedReturn;
        runtime.external = true;
        runtime.parameters.push_back({
            1, ir::InvalidSymbol, allocator ? "size" : "object", expectedParameter
        });
        if (allocator) runtime.parameters.push_back(
            {2, ir::InvalidSymbol, "destroy", {ir::TypeKind::Pointer, "ptr"}}
        );
        runtimeSymbols.emplace(runtimeName, runtime.symbol);
        output.functions.push_back(std::move(runtime));
    }
    if (!result.diagnostics.empty()) return result;

    const auto allocatorSymbol = runtimeSymbols.find("__argon_allocate");
    if (!heapAllocations.empty() && allocatorSymbol == runtimeSymbols.end()) {
        result.diagnostics.push_back({"heap storage has no __argon_allocate runtime declaration", {}});
        return result;
    }
    std::unordered_map<std::string, ir::SymbolId> dropFunctionSymbols;
    auto createDropFunction = [&](const HeapAllocation& allocation) -> ir::SymbolId {
        const std::string key = allocation.type.name + ":" +
                                std::to_string(static_cast<int>(allocation.type.kind));
        auto cached = dropFunctionSymbols.find(key);
        if (cached != dropFunctionSymbols.end()) return cached->second;

        std::string suffix;
        for (unsigned char ch : allocation.type.name)
            suffix.push_back(std::isalnum(ch) ? static_cast<char>(ch) : '_');
        if (suffix.empty()) suffix = "opaque";
        const std::string name = "__argon_drop_" + suffix;
        auto existing = std::find_if(output.functions.begin(), output.functions.end(),
            [&](const ir::Function& item) { return item.name == name; });
        if (existing != output.functions.end()) {
            result.diagnostics.push_back({"reserved CMM drop symbol already exists: " + name,
                                          allocation.function, allocation.block});
            return ir::InvalidSymbol;
        }
        if (nextSymbol >= static_cast<std::uint64_t>(ir::InvalidSymbol)) {
            result.diagnostics.push_back({"semantic symbol identifier space exhausted for CMM drop function",
                                          allocation.function, allocation.block});
            return ir::InvalidSymbol;
        }

        ir::Function drop;
        drop.symbol = static_cast<ir::SymbolId>(nextSymbol++);
        drop.name = name;
        drop.returnType = {ir::TypeKind::Void, "void"};
        const ir::Type parameterType{ir::TypeKind::Pointer, "ptr"};
        drop.parameters.push_back({1, ir::InvalidSymbol, "storage", parameterType});
        ir::BasicBlock entry;
        entry.id = 1;
        entry.name = "entry";

        if (nextValue > static_cast<std::uint64_t>(std::numeric_limits<ir::ValueId>::max())) {
            result.diagnostics.push_back({"IR value identifier space exhausted in CMM drop function",
                                          allocation.function, allocation.block});
            return ir::InvalidSymbol;
        }
        const ir::ValueId storedValue = static_cast<ir::ValueId>(nextValue++);
        ir::Instruction loadStorage;
        loadStorage.opcode = ir::Opcode::Load;
        loadStorage.result = storedValue;
        loadStorage.type = allocation.type;
        loadStorage.operands = {1};
        loadStorage.text = "stored_value";
        entry.instructions.push_back(std::move(loadStorage));

        auto releaseSymbol = runtimeSymbols.find("__argon_release");
        if (releaseSymbol == runtimeSymbols.end()) {
            result.diagnostics.push_back({"CMM drop function requires __argon_release",
                                          allocation.function, allocation.block});
            return ir::InvalidSymbol;
        }
        auto addRelease = [&](ir::ValueId value) {
            ir::Instruction call;
            call.opcode = ir::Opcode::Call;
            call.type = {ir::TypeKind::Void, "void"};
            call.operands = {value};
            call.text = "__argon_release";
            call.symbol = releaseSymbol->second;
            entry.instructions.push_back(std::move(call));
        };

        if (allocation.type.kind == ir::TypeKind::String ||
            allocation.type.kind == ir::TypeKind::Array ||
            allocation.type.kind == ir::TypeKind::Task ||
            allocation.type.kind == ir::TypeKind::Iterator ||
            allocation.type.kind == ir::TypeKind::Aggregate ||
            allocation.type.kind == ir::TypeKind::Enum) {
            addRelease(storedValue);
        } else {
            result.diagnostics.push_back({"unsupported CMM heap destructor type: " +
                                          allocation.type.name,
                                          allocation.function, allocation.block});
            return ir::InvalidSymbol;
        }
        entry.terminator.kind = ir::Terminator::Kind::Return;
        drop.blocks.push_back(std::move(entry));
        const ir::SymbolId symbol = drop.symbol;
        output.functions.push_back(std::move(drop));
        dropFunctionSymbols.emplace(key, symbol);
        return symbol;
    };

    for (const auto& allocation : heapAllocations) {
        ir::SymbolId dropSymbol = ir::InvalidSymbol;
        if (allocation.needsDrop) {
            dropSymbol = createDropFunction(allocation);
            if (dropSymbol == ir::InvalidSymbol) continue;
        }
        auto function = std::find_if(output.functions.begin(), output.functions.end(),
            [&](const ir::Function& item) { return item.name == allocation.function; });
        if (function == output.functions.end()) {
            result.diagnostics.push_back({"heap allocation references an unknown IR function",
                                          allocation.function, allocation.block});
            continue;
        }
        auto block = std::find_if(function->blocks.begin(), function->blocks.end(),
            [&](const ir::BasicBlock& item) { return item.id == allocation.block; });
        if (block == function->blocks.end() ||
            allocation.sourceIndex >= block->instructions.size()) {
            result.diagnostics.push_back({"heap allocation source position is outside its IR block",
                                          allocation.function, allocation.block});
            continue;
        }
        auto& original = block->instructions[allocation.sourceIndex];
        if (original.opcode != ir::Opcode::Allocate || original.result != allocation.result) {
            result.diagnostics.push_back({"heap allocation no longer matches its source IR instruction",
                                          allocation.function, allocation.block});
            continue;
        }
        if (nextValue >= static_cast<std::uint64_t>(std::numeric_limits<ir::ValueId>::max())) {
            result.diagnostics.push_back({"IR value identifier space exhausted during heap allocation lowering",
                                          allocation.function, allocation.block});
            continue;
        }
        const ir::ValueId sizeValue = static_cast<ir::ValueId>(nextValue++);
        ir::Instruction sizeConstant;
        sizeConstant.opcode = ir::Opcode::Constant;
        sizeConstant.result = sizeValue;
        sizeConstant.type = {ir::TypeKind::Int, "i64"};
        sizeConstant.text = std::to_string(allocation.size);
        insertions[allocation.function][allocation.block].push_back(
            {allocation.sourceIndex, {}, std::move(sizeConstant)}
        );
        if (nextValue > static_cast<std::uint64_t>(std::numeric_limits<ir::ValueId>::max())) {
            result.diagnostics.push_back({"IR value identifier space exhausted for CMM drop callback",
                                          allocation.function, allocation.block});
            continue;
        }
        const ir::ValueId dropValue = static_cast<ir::ValueId>(nextValue++);
        ir::Instruction dropReference;
        dropReference.result = dropValue;
        dropReference.type = {ir::TypeKind::Pointer, "ptr"};
        if (dropSymbol != ir::InvalidSymbol) {
            dropReference.opcode = ir::Opcode::FunctionReference;
            dropReference.symbol = dropSymbol;
            auto dropFunction = std::find_if(output.functions.begin(), output.functions.end(),
                [&](const ir::Function& item) { return item.symbol == dropSymbol; });
            if (dropFunction != output.functions.end()) dropReference.text = dropFunction->name;
        } else {
            dropReference.opcode = ir::Opcode::Constant;
            dropReference.type = {ir::TypeKind::Null, "null"};
            dropReference.text = "null";
        }
        insertions[allocation.function][allocation.block].push_back(
            {allocation.sourceIndex, {}, std::move(dropReference)}
        );
        original.opcode = ir::Opcode::Call;
        original.type = {ir::TypeKind::Pointer, "ptr"};
        original.operands = {sizeValue, dropValue};
        original.text = "__argon_allocate";
        original.symbol = allocatorSymbol->second;
        original.storageSymbol = allocation.storageSymbol;
    }
    if (!result.diagnostics.empty()) return result;

    for (auto& function : output.functions) {
        auto functionInsertions = insertions.find(function.name);
        if (functionInsertions == insertions.end()) continue;
        for (auto& block : function.blocks) {
            auto blockInsertions = functionInsertions->second.find(block.id);
            if (blockInsertions == functionInsertions->second.end()) continue;
            auto& pending = blockInsertions->second;
            std::stable_sort(pending.begin(), pending.end(),
                [](const Insertion& left, const Insertion& right) {
                    return left.index < right.index;
                });
            for (auto& insertion : pending) {
                if (insertion.index > block.instructions.size()) {
                    result.diagnostics.push_back({
                        "CMM runtime operation lies outside its source IR block",
                        function.name, block.id
                    });
                    continue;
                }
                if (insertion.runtimeName.empty()) continue;
                const auto symbol = runtimeSymbols.find(insertion.runtimeName);
                if (symbol == runtimeSymbols.end()) {
                    result.diagnostics.push_back({
                        "CMM runtime operation has no declared runtime symbol: " +
                            insertion.runtimeName,
                        function.name, block.id
                    });
                    continue;
                }
                insertion.instruction.symbol = symbol->second;
            }
            if (!result.diagnostics.empty()) continue;

            std::vector<ir::Instruction> lowered;
            lowered.reserve(block.instructions.size() + pending.size());
            std::size_t next = 0;
            for (std::size_t index = 0; index <= block.instructions.size(); ++index) {
                while (next < pending.size() && pending[next].index == index) {
                    lowered.push_back(std::move(pending[next].instruction));
                    ++next;
                }
                if (index < block.instructions.size())
                    lowered.push_back(std::move(block.instructions[index]));
            }
            block.instructions = std::move(lowered);
        }
    }
    if (!result.diagnostics.empty()) return result;

    // Split every join edge that carries a path-specific cleanup. The release
    // executes only on the predecessor path that no longer needs the value;
    // the join block itself remains untouched for other incoming paths.
    std::unordered_set<std::string> processedEdges;
    for (const auto& edge : edgeReleases) {
        const std::string edgeKey = edge.function + ":" +
            std::to_string(edge.predecessor) + ":" + std::to_string(edge.successor);
        if (!processedEdges.insert(edgeKey).second) continue;

        auto function = std::find_if(output.functions.begin(), output.functions.end(),
            [&](const ir::Function& item) { return item.name == edge.function; });
        if (function == output.functions.end()) {
            result.diagnostics.push_back({"CMM edge cleanup references an unknown IR function",
                                          edge.function, edge.predecessor});
            continue;
        }
        auto predecessor = std::find_if(function->blocks.begin(), function->blocks.end(),
            [&](const ir::BasicBlock& item) { return item.id == edge.predecessor; });
        if (predecessor == function->blocks.end()) {
            result.diagnostics.push_back({"CMM edge cleanup predecessor is missing from IR",
                                          edge.function, edge.predecessor});
            continue;
        }
        const auto releaseSymbol = runtimeSymbols.find("__argon_release");
        if (releaseSymbol == runtimeSymbols.end()) {
            result.diagnostics.push_back({"CMM edge cleanup has no __argon_release declaration",
                                          edge.function, edge.predecessor});
            continue;
        }

        std::uint64_t nextBlock = 1;
        for (const auto& block : function->blocks)
            nextBlock = std::max(nextBlock, static_cast<std::uint64_t>(block.id) + 1);
        if (nextBlock >= static_cast<std::uint64_t>(std::numeric_limits<ir::BlockId>::max())) {
            result.diagnostics.push_back({"IR block identifier space exhausted while splitting CMM cleanup edge",
                                          edge.function, edge.predecessor});
            continue;
        }

        bool retargeted = false;
        auto& terminator = predecessor->terminator;
        if (terminator.kind == ir::Terminator::Kind::Branch) {
            if (terminator.first == edge.successor) {
                terminator.first = static_cast<ir::BlockId>(nextBlock);
                retargeted = true;
            }
        } else if (terminator.kind == ir::Terminator::Kind::ConditionalBranch) {
            if (terminator.first == edge.successor) {
                terminator.first = static_cast<ir::BlockId>(nextBlock);
                retargeted = true;
            }
            if (terminator.second == edge.successor) {
                terminator.second = static_cast<ir::BlockId>(nextBlock);
                retargeted = true;
            }
        }
        if (!retargeted) {
            result.diagnostics.push_back({"CMM cleanup edge does not match an IR terminator successor",
                                          edge.function, edge.predecessor});
            continue;
        }

        ir::BasicBlock cleanup;
        cleanup.id = static_cast<ir::BlockId>(nextBlock);
        cleanup.name = "cmm_cleanup_" + std::to_string(edge.predecessor) + "_" +
                       std::to_string(edge.successor);
        for (const auto& release : edgeReleases) {
            if (release.function != edge.function ||
                release.predecessor != edge.predecessor ||
                release.successor != edge.successor) continue;
            ir::Instruction call;
            call.opcode = ir::Opcode::Call;
            call.type = {ir::TypeKind::Void, "void"};
            call.operands = {release.value};
            call.text = "__argon_release";
            call.symbol = releaseSymbol->second;
            cleanup.instructions.push_back(std::move(call));
        }
        cleanup.terminator.kind = ir::Terminator::Kind::Branch;
        cleanup.terminator.first = edge.successor;
        function->blocks.push_back(std::move(cleanup));
    }
    if (!result.diagnostics.empty()) return result;

    const auto irErrors = ir::Verifier{}.verify(output);
    for (const auto& error : irErrors)
        result.diagnostics.push_back({error.message, {}, mir::InvalidBlock, mir::InvalidLocal});
    if (result.diagnostics.empty()) irModule = std::move(output);
    return result;
}

} // namespace argonc::cmm
